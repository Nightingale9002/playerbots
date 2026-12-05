#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/strategy/RaidDebuffPolicy.h"
#include "Groups/Group.h"
#include "Spells/SpellMgr.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellStacking.h"
#include "Movement/MoveSpline.h"
#include "playerbot/EscapePathSafety.h"
#include "Grids/CellImpl.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace ai { namespace zuljin {
    constexpr uint32 Boss = 23863;
    constexpr uint32 BearForm = 42594, EagleForm = 42606, LynxForm = 42607;
    constexpr uint32 Paralysis = 43095, ClawRage = 42583, LynxRush = 43153;
    constexpr uint32 Vortex = 24136, VortexAura = 43120, VortexDamage = 43121, MassDispel = 32375;

    inline Creature* ActiveBoss(Player* bot)
    {
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        auto accept = [&](Unit* enemy) -> Creature*
        {
            return enemy && enemy->GetEntry() == Boss && enemy->IsCreature()
                && enemy->IsAlive() && enemy->IsInCombat() && enemy->IsInMap(bot)
                ? static_cast<Creature*>(enemy) : nullptr;
        };
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
            if (Creature* boss = accept(member->GetVictim())) return boss;
            for (Unit* enemy : member->getAttackers())
                if (Creature* boss = accept(enemy)) return boss;
        }
        return nullptr;
    }

    inline bool Eagle(Player* bot)
    {
        Creature* boss = ActiveBoss(bot);
        return boss && boss->HasAura(EagleForm);
    }

    inline bool EagleCurseTarget(Player* bot, Unit* target)
    {
        return bot && target && target->GetEntry() == Boss && target->IsInMap(bot) && Eagle(bot);
    }

    inline std::vector<Creature*> Vortexes(Player* bot)
    {
        std::vector<Creature*> result;
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568) return result;
        auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetMap()->GetInstanceData());
        Creature* boss = instance ? instance->GetSingleCreatureFromStorage(NPC_ZULJIN) : nullptr;
        if (!boss) return result;
        CreatureList creatures;
        auto check = [boss](Creature* c)
        {
            return c && c->GetEntry() == Vortex && c->IsAlive() && c->IsInWorld()
                && c->HasAura(VortexAura) && c->GetDistance(boss, true, DIST_CALC_NONE) <= 60.0f * 60.0f;
        };
        MaNGOS::CreatureListSearcher<decltype(check)> searcher(creatures, check);
        Cell::VisitAllObjects(boss, searcher, 60.0f, true);
        return {creatures.begin(), creatures.end()};
    }

    inline bool CastFits(float distance, float radius, float speed, uint32 castMs, uint32 marginMs)
    {
        return speed > 0 && distance > radius + speed * (float(castMs) + float(marginMs)) / 1000.0f;
    }

    inline bool EagleSoakRole(bool healer, bool melee, uint8 classId)
    {
        return healer ? classId == CLASS_PALADIN || classId == CLASS_SHAMAN : !melee;
    }

    inline bool EagleSoaks(Player* bot)
    {
        PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
        return ai && !PlayerbotAI::IsTank(bot)
            && EagleSoakRole(PlayerbotAI::IsHeal(bot), ai->IsMelee(bot), bot->getClass());
    }

    inline float VortexRadius()
    {
        SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(VortexDamage);
        return spell ? GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[0])) : 0.0f;
    }

    inline bool VortexPathNear(Unit* vortex, float x, float y, float radius, uint32 horizonMs)
    {
        G3D::Vector3 from(vortex->GetPositionX(), vortex->GetPositionY(), vortex->GetPositionZ());
        auto near = [&](G3D::Vector3 const& to)
        {
            float const dx = to.x - from.x, dy = to.y - from.y;
            float const lengthSq = dx * dx + dy * dy;
            float const t = lengthSq > 0 ? std::max(0.0f, std::min(1.0f,
                ((x - from.x) * dx + (y - from.y) * dy) / lengthSq)) : 0.0f;
            return std::hypot(x - from.x - t * dx, y - from.y - t * dy) <= radius;
        };
        if (near(from)) return true;
        Movement::MoveSpline const& movement = *vortex->movespline;
        if (movement.Finalized() || !horizonMs) return false;
        int32 elapsed = 0;
        // Follow the native chase's corners and timing, rather than extending
        // the facing vector or drawing a line through arena walls.
        for (int32 i = movement._currentSplineIdx() + 1; i <= movement._Spline().last(); ++i)
        {
            G3D::Vector3 to = movement._Spline().getPoint(i);
            int32 const arrives = movement.ComputeTimeToIndex(i);
            if (arrives > int32(horizonMs))
                to = from + (to - from) * (float(int32(horizonMs) - elapsed) / float(arrives - elapsed));
            if (near(to)) return true;
            if (arrives >= int32(horizonMs)) break;
            from = to;
            elapsed = arrives;
        }
        return false;
    }

    inline bool EagleReturnSafe(Player* bot, Movement::PointsArray const& path)
    {
        if (!Eagle(bot)) return true;
        if (path.size() < 2) return false;
        auto const vortexes = Vortexes(bot);
        float const radius = VortexRadius() + bot->GetObjectBoundingRadius() + 1.0f;
        float const speed = bot->GetSpeed(MOVE_RUN);
        if (speed <= 0) return false;
        float elapsed = 0;
        uint32 const margin = 1000 + bot->GetMap()->GetCurrentUpdateDiff();
        std::vector<bool> outside;
        for (Creature* vortex : vortexes)
            outside.push_back(std::hypot(path.front().x - vortex->GetPositionX(),
                path.front().y - vortex->GetPositionY()) > radius);
        for (size_t i = 1; i < path.size(); ++i)
        {
            auto const step = path[i] - path[i - 1];
            uint32 const samples = std::max(1u, uint32(std::ceil(step.length() / 0.5f)));
            for (uint32 j = 0; j <= samples; ++j)
            {
                float const t = float(j) / float(samples);
                auto const point = path[i - 1] + step * t;
                uint32 const horizon = uint32((elapsed + step.length() * t / speed) * 1000) + margin;
                for (size_t k = 0; k < vortexes.size(); ++k)
                {
                    Creature* vortex = vortexes[k];
                    if (!VortexPathNear(vortex, point.x, point.y, radius, horizon))
                    { outside[k] = true; continue; }
                    // A knockback may leave us touching the chasing wind. Let
                    // the assigned return route leave it, never go deeper or
                    // enter/re-enter a wind from outside.
                    auto const previous = path[i - 1] + step * (j ? float(j - 1) / float(samples) : 0.0f);
                    if (outside[k] || !pathsafety::NonIntrudingSegment2D(previous.x, previous.y,
                        point.x, point.y, vortex->GetPositionX(), vortex->GetPositionY(), radius)) return false;
                }
            }
            elapsed += step.length() / speed;
        }
        return std::all_of(outside.begin(), outside.end(), [](bool clear) { return clear; });
    }

    inline bool CastWindow(Player* bot, uint32 castMs)
    {
        float const radius = VortexRadius() + bot->GetObjectBoundingRadius() + 1.0f;
        uint32 const margin = 1000 + bot->GetMap()->GetCurrentUpdateDiff();
        for (Creature* vortex : Vortexes(bot))
        {
            if (EagleSoaks(bot) && vortex->GetVictim() == bot) continue;
            if (VortexPathNear(vortex, bot->GetPositionX(), bot->GetPositionY(), radius, castMs + margin)) return false;
            float const distance = std::sqrt(bot->GetDistance(vortex, true, DIST_CALC_NONE));
            if (distance <= radius) return false;
            if (vortex->GetVictim() == bot
                && !CastFits(distance, radius, vortex->GetSpeed(MOVE_RUN), castMs, margin)) return false;
        }
        return true;
    }

    inline std::vector<Player*> ParalysisTargets(Player* bot)
    {
        std::vector<Player*> result;
        if (!bot || !bot->GetGroup()) return result;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && member->IsAlive() && member->IsInWorld()
                && member->IsInMap(bot) && member->HasAura(Paralysis)) result.push_back(member);
        return result;
    }

    // A maximum-coverage circle has a patient on its boundary or two patients
    // on the boundary. Include both circle centers for each pair, plus the mean.
    inline std::vector<G3D::Vector3> DispelCenters(std::vector<G3D::Vector3> const& points, float radius)
    {
        std::vector<G3D::Vector3> result = points;
        if (points.empty() || radius <= 0) return result;
        G3D::Vector3 mean(0, 0, 0);
        for (auto const& point : points) mean += point;
        mean /= float(points.size());
        result.push_back(mean);
        for (size_t i = 0; i < points.size(); ++i)
            for (size_t j = i + 1; j < points.size(); ++j)
            {
                float const dx = points[j].x - points[i].x, dy = points[j].y - points[i].y;
                float const d = std::hypot(dx, dy);
                if (d < 0.01f || d > 2 * radius) continue;
                float const h = std::sqrt(std::max(0.0f, radius * radius - d * d / 4));
                for (float sign : {-1.0f, 1.0f})
                    result.emplace_back((points[i].x + points[j].x) / 2 - sign * h * dy / d,
                        (points[i].y + points[j].y) / 2 + sign * h * dx / d, mean.z);
            }
        return result;
    }

    inline bool HealingSpell(SpellEntry const* spell)
    {
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (spell->Effect[i] == SPELL_EFFECT_HEAL || spell->Effect[i] == SPELL_EFFECT_HEAL_PCT
                || spell->Effect[i] == SPELL_EFFECT_HEAL_MAX_HEALTH
                || spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL) return true;
        return false;
    }

    inline bool PureHot(SpellEntry const* spell)
    {
        bool hot = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (spell->Effect[i] == SPELL_EFFECT_HEAL || spell->Effect[i] == SPELL_EFFECT_HEAL_PCT
                || spell->Effect[i] == SPELL_EFFECT_HEAL_MAX_HEALTH) return false;
            if (spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL) hot = true;
        }
        return hot;
    }

    inline bool EagleNeedsDirectHeal(float hpPct, float emergencyHp)
    {
        return hpPct < emergencyHp;
    }

    inline char const* EagleBigHealName(uint8 playerClass)
    {
        switch (playerClass)
        {
            case CLASS_PRIEST: return "greater heal";
            case CLASS_DRUID: return "healing touch";
            case CLASS_PALADIN: return "holy light";
            case CLASS_SHAMAN: return "healing wave";
            default: return nullptr;
        }
    }

    inline bool EagleBigHeal(SpellEntry const* spell)
    {
        // Native spell chains: Greater Heal, Healing Touch, Holy Light, Healing Wave.
        switch (sSpellMgr.GetFirstSpellInChain(spell->Id))
        {
            case 2060: case 5185: case 635: case 331: return true;
            default: return false;
        }
    }

    inline bool PeriodicOffense(SpellEntry const* spell)
    {
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            switch (spell->EffectApplyAuraName[i])
            {
                case SPELL_AURA_PERIODIC_DAMAGE:
                case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
                case SPELL_AURA_PERIODIC_LEECH:
                case SPELL_AURA_PERIODIC_TRIGGER_SPELL: return true;
                default: break;
            }
        return false;
    }

    inline bool AllowsEagleSpell(Player* bot, SpellEntry const* spell)
    {
        if (!spell || !Eagle(bot)) return true;
        if (HealingSpell(spell))
        {
            // One large heal amortizes Energy Storm's Zap; fast direct heals do not.
            if (!PureHot(spell) && !EagleBigHeal(spell)) return false;
            // Only the highest learned rank of the admitted big heal or HoT.
            for (uint32 next = sSpellMgr.GetNextSpellInChain(spell->Id); next;
                next = sSpellMgr.GetNextSpellInChain(next))
                if (bot->HasSpell(next)) return false;
            if (!PureHot(spell))
            {
                Spell probe(bot, spell, false);
                uint32 const castMs = IsChanneledSpell(spell) ? std::max(0, GetSpellDuration(spell))
                    : GetSpellCastTime(spell, bot, &probe);
                if (castMs && !CastWindow(bot, castMs)) return false;
            }
            return true;
        }
        // Native melee/ranged attacks do not raise Energy Storm's helpful or
        // harmful spell proc flags. This includes weapon shots and abilities.
        if (spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE || spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED)
            return true;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            // Mixed direct-hit + DoT spells still trigger Zap on the direct hit.
            if (spell->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE || spell->Effect[i] == SPELL_EFFECT_HEALTH_LEECH
                || spell->Effect[i] == SPELL_EFFECT_POWER_BURN) return false;
        }
        // Restrict direct spell damage, not the rest of the ordinary rotation.
        // Recovery, buffs and utility (Life Tap, Evocation, aspects, etc.) must
        // remain available; healing retains its separate policy above.
        return true;
    }

    inline std::vector<SpellEntry const*> EagleDamageSpells(Player* bot, Unit* target, bool missingOnly = true)
    {
        std::vector<SpellEntry const*> result;
        if (!bot || !target) return result;
        for (auto const& learned : bot->GetSpellMap())
        {
            if (learned.second.state == PLAYERSPELL_REMOVED || learned.second.disabled) continue;
            SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(learned.first);
            if (!spell || IsPassiveSpell(spell) || IsPositiveSpell(spell, bot, target)
                || !AllowsEagleSpell(bot, spell) || (!PeriodicOffense(spell)
                    && spell->DmgClass != SPELL_DAMAGE_CLASS_RANGED && spell->DmgClass != SPELL_DAMAGE_CLASS_MELEE)) continue;
            if (spell->Dispel == DISPEL_CURSE
                && !raiddebuff::AllowsAutomaticCurse(bot, target, spell->SpellName[0])) continue;
            bool skip = false;
            for (uint32 next = sSpellMgr.GetNextSpellInChain(spell->Id); next; next = sSpellMgr.GetNextSpellInChain(next))
                if (bot->HasSpell(next)) { skip = true; break; }
            if (skip) continue;
            if (missingOnly && !IsChanneledSpell(spell) && PeriodicOffense(spell))
                for (auto const& item : target->GetSpellAuraHolderMap())
                {
                    SpellAuraHolder* existing = item.second;
                    if (existing->GetCasterGuid() != bot->GetObjectGuid()) continue;
                    // Preserve an active damage DoT, including mutually
                    // exclusive damage curses. A utility curse can yield to
                    // the Eagle phase's available periodic damage instead.
                    if (existing->GetId() == spell->Id || sSpellMgr.IsSpellAnotherRankOfSpell(spell->Id, existing->GetId())
                        || (PeriodicOffense(existing->GetSpellProto())
                            && !sSpellStacker.IsSpellStackableWithSpell(spell, existing->GetSpellProto(), target)))
                    { skip = true; break; }
                }
            if (!skip) result.push_back(spell);
        }
        return result;
    }

    inline Player* ProtectionTarget(Player* bot)
    {
        Creature* boss = ActiveBoss(bot);
        if (!boss || !boss->HasAura(LynxForm)) return nullptr;
        Player* selected = nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)
                || (!member->HasAura(ClawRage) && !member->HasAura(LynxRush))
                || member->HasAura(25771) || member->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL)) continue;
            if (!selected || (member->HasAura(ClawRage) && !selected->HasAura(ClawRage))
                || (member->HasAura(ClawRage) == selected->HasAura(ClawRage)
                    && member->GetHealthPercent() < selected->GetHealthPercent())) selected = member;
        }
        return selected;
    }
} }
