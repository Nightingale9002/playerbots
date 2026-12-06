#pragma once
// Game-side SpellMgr/SpellEntry adapter for the generic hazard cost evaluator.
//
// The raw `hazard::Hazard` snapshot already carries the spell id, source GUID,
// geometry and expiry. This adapter:
//   1. copies the DB/DBC-shaped SpellEntry fields into hazardcost::spell::SpellData;
//   2. asks the pure builder for the effect/interval/duration/base damage;
//   3. follows one trigger hop when the registered spell is an aura/trigger parent;
//   4. applies the engine's own SpellDamageBonusDone/SpellDamageBonusTaken so the
//      per-hit number is the actual DB/caster/target damage, not a guess;
//   5. exposes HazardView + DamageRule + an inside predicate that still calls
//      hazard::HazardBlocks (raw geometry, not the cost layer).
//
// The adapter does not move, does not decide, and does not filter the raw hazard
// list. The caller (MoveAwayFromHazard / EscapeFromHazards / encounter strategy)
// decides whether the returned cost is acceptable.

#include "playerbot/HazardCost.h"
#include "playerbot/HazardDamageRule.h"
#include "playerbot/HazardModel.h"

#include "Spells/SpellMgr.h"
#include "Server/SQLStorages.h"
#include "Entities/Player.h"
#include "Maps/Map.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <set>
#include <vector>

namespace hazardadapter
{
    // Per-encounter policy: the encounter table decides which mechanics may be
    // crossed free, which are priced by DB damage, and which are hard-blocked.
    enum class HazardPolicy
    {
        Hard,       // never enter (script points / auras / front cone / idle mobs ...)
        CrossFree,  // no damage / telegraph only: may cross, must not stop
        CrossCost   // damaging: may cross at its expected DB damage
    };

    using PolicyFn = std::function<HazardPolicy(hazard::Hazard const&, hazardcost::DamageRule const&)>;

    inline bool HardKind(hazard::HazardKind kind)
    {
        switch (kind)
        {
            case hazard::HazardKind::GroundAoe:
            case hazard::HazardKind::SelfAuraAoe:
            case hazard::HazardKind::CastAoe:
                return false; // damage-shaped; priced when a known rule exists
            default:
                return true;  // script point / player aura / idle mob / front cone / enemy buff
        }
    }

    inline hazardcost::DamageRule FreeRule(uint32_t spell)
    {
        hazardcost::DamageRule rule;
        rule.spell = spell;
        rule.effect = hazardcost::Effect::Periodic;
        rule.perHit = 0.0f;
        rule.interval = 1.0f;
        rule.firstDelay = 0.0f;
        rule.lingering = 0.0f;
        rule.known = true;
        rule.phaseKnown = true;
        return rule;
    }

    // Generic default table. An encounter that needs finer control passes its own
    // PolicyFn to BuildSnapshot; this is only the fallback:
    //   - script/aura/front/idle/enemy-buff => Hard
    //   - damaging (DB rule known, perHit > 0) => CrossCost
    //   - no-damage telegraph / CastAoe => CrossFree
    //   - anything else (unknown damage) => Hard (never silently crossed)
    inline HazardPolicy DefaultPolicy(hazard::Hazard const& zone, hazardcost::DamageRule const& rule)
    {
        if (!HardKind(zone.kind))
        {
            if (rule.known && rule.perHit > 0.0f)
                return HazardPolicy::CrossCost;
            if (zone.warning.clock != hazard::WarningClock::None
                || zone.kind == hazard::HazardKind::CastAoe)
                return HazardPolicy::CrossFree;
        }
        return HazardPolicy::Hard;
    }


    inline hazardcost::spell::SpellData FromSpellEntry(SpellEntry const* spell)
    {
        hazardcost::spell::SpellData data;
        if (!spell)
            return data;
        data.id = spell->Id;
        data.schoolMask = spell->SchoolMask;
        data.durationMs = GetSpellDuration(spell);
        for (int i = 0; i < 3; ++i)
        {
            data.effect[i] = spell->Effect[i];
            data.auraName[i] = spell->EffectApplyAuraName[i];
            data.basePoints[i] = spell->EffectBasePoints[i];
            data.baseDice[i] = spell->EffectBaseDice[i];
            data.dieSides[i] = spell->EffectDieSides[i];
            data.realPointsPerLevel[i] = spell->EffectRealPointsPerLevel[i];
            data.amplitude[i] = spell->EffectAmplitude[i];
            data.triggerSpell[i] = spell->EffectTriggerSpell[i];
        }
        return data;
    }

    // Build one hazard's damage rule. `hazardSpell` is the spell the hazard layer
    // registered; `caster` is the hazard source (may be null) and `target` is the
    // bot being priced.
    inline hazardcost::DamageRule BuildRule(SpellEntry const* hazardSpell, Unit* caster, Unit* target)
    {
        hazardcost::DamageRule unknown;
        if (!hazardSpell)
            return unknown;

        unknown.spell = hazardSpell->Id;
        SpellEntry const* damageSpell = hazardSpell;
        hazardcost::spell::SpellData data = FromSpellEntry(damageSpell);
        hazardcost::spell::BuildResult built = hazardcost::spell::BuildRule(
            data, hazardSpell->Id, caster ? float(caster->GetLevel()) : 0.0f);

        // One trigger hop: the hazard spell may be a periodic-trigger aura.
        if (built.triggerSpell)
        {
            SpellEntry const* trigger = sSpellTemplate.LookupEntry<SpellEntry>(built.triggerSpell);
            if (trigger)
            {
                damageSpell = trigger;
                data = FromSpellEntry(damageSpell);
                built = hazardcost::spell::BuildRule(
                    data, hazardSpell->Id, caster ? float(caster->GetLevel()) : 0.0f);
            }
        }

        if (built.effectIndex < 0)
            return built.rule;

        // Actual per-hit: DB base + caster's spell-power/level bonuses + target's
        // mitigation. The engine functions are the same ones the aura tick uses.
        if (caster && target)
        {
            uint32_t damage = built.baseDamage > 0 ? uint32_t(built.baseDamage) : 0u;
            DamageEffectType type = built.periodic ? DOT : DIRECT_DAMAGE;
            SpellSchoolMask mask = static_cast<SpellSchoolMask>(damageSpell->SchoolMask);
            SpellEffectIndex effect = static_cast<SpellEffectIndex>(built.effectIndex);
            damage = caster->SpellDamageBonusDone(target, mask, damageSpell, effect, damage, type, 1);
            damage = target->SpellDamageBonusTaken(caster, mask, damageSpell, effect, damage, type, 1);
            built.rule.perHit = float(damage);
            built.rule.known = damage > 0;
        }

        return built.rule;
    }

    inline hazardcost::HazardView MakeView(hazard::Hazard const& zone, std::size_t index, float now, bool hard)
    {
        hazardcost::HazardView view;
        view.id = uint32_t(index);
        view.spell = zone.spell;
        view.source = zone.source.GetCounter();
        view.x = zone.x;
        view.y = zone.y;
        view.z = zone.z;
        view.radius = zone.radius;
        view.hard = hard;
        view.activateAt = now;
        view.expireAt = zone.expiresAt ? float(zone.expiresAt) : 1.0e9f;
        return view;
    }

    // Immutable per-query snapshot: raw hazards, views, unique spell rules and
    // the inside predicate. Build once, evaluate many candidate paths.
    struct Snapshot
    {
        Player* bot = nullptr;
        std::vector<hazard::Hazard> zones;
        std::vector<hazardcost::HazardView> views;
        std::vector<hazardcost::DamageRule> rules;

        bool Inside(hazardcost::HazardView const& view, hazardcost::Point const& point) const
        {
            if (!bot || view.id >= zones.size())
                return false;
            return hazard::HazardBlocks(bot, zones[view.id], point.x, point.y, point.z);
        }

        hazardcost::Result Evaluate(hazardcost::Path const& path, float speed,
            float startTime, hazardcost::Options const& options = hazardcost::Options{}) const
        {
            return hazardcost::EvaluatePath(path, speed, startTime, views, rules,
                [this](hazardcost::HazardView const& view, hazardcost::Point const& point)
                { return Inside(view, point); }, options);
        }

        hazardcost::Selection Choose(std::vector<hazardcost::Candidate> const& candidates,
            hazardcost::Options const& options = hazardcost::Options{}, int maxCandidates = 0) const
        {
            return hazardcost::ChooseBest(candidates, views, rules,
                [this](hazardcost::HazardView const& view, hazardcost::Point const& point)
                { return Inside(view, point); }, options, maxCandidates);
        }
    };

    inline Snapshot BuildSnapshot(Player* bot, std::vector<hazard::Hazard> const& zones, float now,
        PolicyFn policy = PolicyFn{})
    {
        Snapshot snapshot;
        snapshot.bot = bot;
        snapshot.zones = zones;
        if (!bot)
            return snapshot;

        std::set<uint32_t> seenSpells;
        for (std::size_t i = 0; i < zones.size(); ++i)
        {
            hazard::Hazard const& zone = zones[i];
            SpellEntry const* spell = zone.spell ? sSpellTemplate.LookupEntry<SpellEntry>(zone.spell) : nullptr;
            Unit* caster = zone.source.IsEmpty() ? nullptr : bot->GetMap()->GetUnit(zone.source);
            hazardcost::DamageRule rule = zone.spell ? BuildRule(spell, caster, bot) : hazardcost::DamageRule{};
            HazardPolicy const choice = policy ? policy(zone, rule) : DefaultPolicy(zone, rule);
            if (choice == HazardPolicy::CrossFree)
                rule = FreeRule(zone.spell);
            snapshot.views.push_back(MakeView(zone, i, now, choice == HazardPolicy::Hard));
            if (seenSpells.insert(zone.spell).second)
                snapshot.rules.push_back(rule);
        }
        return snapshot;
    }
}
