#pragma once

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/DebuffRecoveryPolicy.h"
#include "playerbot/strategy/paladin/PaladinAuraPolicy.h"
#include "Database/DatabaseEnv.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "Server/SQLStorages.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "Util/Timer.h"
#include <algorithm>
#include <map>
#include <mutex>
#include <tuple>
#include <vector>

// This interface selects only configured auras. Execution belongs to DpsFsm:
// cast a learned native spell, observe the named aura, cancel only own buffs.
namespace ai::debuff_recovery
{
    struct Candidate
    {
        Rule rule;
        Player* target = nullptr; // callback-scoped; re-resolve targetGuid every tick
        ObjectGuid targetGuid, bossGuid, groupGuid;
        uint32 instance = 0, spell = 0;
        Action action = Action::None;
        bool waitGcd = false;
        explicit operator bool() const { return target && spell; }
    };

    inline std::vector<Rule> Rules(uint32 map, uint32 boss)
    {
        struct Cache
        {
            std::mutex mutex;
            bool loaded = false;
            uint32 checked = 0;
            std::map<std::pair<uint32, uint32>, std::vector<Rule>> rules;
        };
        static Cache cache;
        std::lock_guard<std::mutex> lock(cache.mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (!cache.loaded || WorldTimer::getMSTimeDiff(cache.checked, now) >= 5000)
        {
            cache.loaded = true; cache.checked = now;
            auto result = WorldDatabase.Query(
                "SELECT map,entry,params->>'$.debuff_spell',params->>'$.min_stacks',params->>'$.action_mask' FROM "
                "ai_playerbot_boss_rule WHERE kind='recovery' AND enabled=1 UNION ALL SELECT 0,0,0,0,0 ORDER BY 1,2,3");
            decltype(cache.rules) next;
            bool valid = bool(result);
            if (result) do
            {
                Field* f = result->Fetch();
                Rule r{f[0].GetUInt32(), f[1].GetUInt32(), f[2].GetUInt32(),
                    f[3].GetUInt32(), f[4].GetUInt32()};
                if (!r.map && !r.boss && !r.debuff) continue; // successful empty table
                SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(r.debuff);
                if (!r.map || !r.boss || !spell || !IsSpellAppliesAura(spell)
                    || !r.minStacks || r.minStacks > std::max(1u, spell->StackAmount)
                    || !r.actionMask || (r.actionMask & ~AllActions))
                { valid = false; break; }
                next[{r.map, r.boss}].push_back(r);
            } while (result->NextRow());
            if (valid) cache.rules.swap(next);
            else sLog.outError("[DEBUFF-RECOVERY] invalid/unavailable rules; retaining previous configuration");
        }
        auto const found = cache.rules.find({map, boss});
        return found != cache.rules.end() ? found->second : std::vector<Rule>{};
    }

    inline uint32 KnownSpell(Action action, Player* bot)
    {
        if (!bot) return 0;
        uint32 ids[3] = {};
        switch (action)
        {
            case Action::Stoneform:
                if (bot->getRace() != RACE_DWARF) return 0;
                ids[0] = 20594; break;
            case Action::DivineShield:
                if (bot->getClass() != CLASS_PALADIN) return 0;
                ids[0] = 1020; ids[1] = 642; break;
            case Action::IceBlock:
                if (bot->getClass() != CLASS_MAGE) return 0;
                ids[0] = 45438; break;
            case Action::CloakOfShadows:
                if (bot->getClass() != CLASS_ROGUE) return 0;
                ids[0] = 31224; break;
            case Action::BlessingOfProtection:
                if (bot->getClass() != CLASS_PALADIN) return 0;
                ids[0] = 10278; ids[1] = 5599; ids[2] = 1022; break;
            default: return 0;
        }
        for (uint32 id : ids) if (id && bot->HasSpell(id)) return id;
        return 0;
    }

    inline bool Clears(SpellEntry const* immunity, SpellEntry const* debuff,
        SpellAuraHolder const* holder = nullptr)
    {
        if (!immunity || !debuff) return false;
        // Readiness must use the same aura polarity as a live holder.
        bool positive = holder ? holder->IsPositive() : true;
        if (!holder)
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (IsAuraApplyEffect(debuff, SpellEffectIndex(i))
                    && !IsPositiveAuraEffect(debuff, SpellEffectIndex(i))) positive = false;
        if (positive) return false;
        bool const purges = immunity->HasAttribute(SPELL_ATTR_EX_IMMUNITY_PURGES_EFFECT);
        uint32 schools = 0;
        bool dispel = false, mechanic = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (immunity->Effect[i] != SPELL_EFFECT_APPLY_AURA) continue;
            uint32 const misc = immunity->EffectMiscValue[i];
            switch (immunity->EffectApplyAuraName[i])
            {
                case SPELL_AURA_SCHOOL_IMMUNITY: schools |= misc; break;
                case SPELL_AURA_DISPEL_IMMUNITY:
                    dispel |= ((1u << debuff->Dispel) & GetDispellMask(DispelType(misc))) != 0;
                    break;
                case SPELL_AURA_MECHANIC_IMMUNITY:
                    if (holder) mechanic |= holder->HasMechanicMask(convertEnumToFlag(misc));
                    else
                    {
                        mechanic |= misc && debuff->Mechanic == misc;
                        for (uint32 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                            mechanic |= misc && IsAuraApplyEffect(debuff, SpellEffectIndex(effect))
                                && debuff->EffectMechanic[effect] == misc;
                    }
                    break;
                default: break;
            }
        }
        return NativeClear(true, purges, debuff->HasAttribute(SPELL_ATTR_NO_IMMUNITIES),
            GetSpellSchoolMask(debuff), schools, dispel, mechanic);
    }

    inline bool CanClear(Action action, uint32 spell, SpellEntry const* debuff,
        SpellAuraHolder const* holder = nullptr)
    {
        SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(spell);
        if (Clears(info, debuff, holder)) return true;
        // SpellAuraHolder::HandleSpellSpecificBoosts natively casts 20612 for
        // Stoneform 20594. Its bleed + disease immunity is absent on the parent.
        if (action == Action::Stoneform && spell == 20594)
            return Clears(sSpellTemplate.LookupEntry<SpellEntry>(20612), debuff, holder);
        // Native Cloak 31224 triggers 35729, whose school immunity purges
        // negative magic-school auras, including DISPEL_NONE Feedback.
        if (action == Action::CloakOfShadows && spell == 31224 && info)
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (info->Effect[i] == SPELL_EFFECT_TRIGGER_SPELL && info->EffectTriggerSpell[i] == 35729
                    && Clears(sSpellTemplate.LookupEntry<SpellEntry>(35729), debuff, holder)) return true;
        return false;
    }

    inline bool CanClear(Action action, uint32 spell, SpellAuraHolder const* holder)
    {
        return holder && CanClear(action, spell, holder->GetSpellProto(), holder);
    }

    inline bool Castable(PlayerbotAI* ai, Player* bot, Player* target, uint32 spell, bool& waitGcd)
    {
        waitGcd = false;
        SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(spell);
        if (!ai || !bot || !target || !info || !bot->HasSpell(spell)) return false;
        SpellCastResult result = SPELL_CAST_OK;
        if (ai->CanCastSpell(spell, target, 0, true, nullptr, false, false, false, &result)) return true;
        bool const checkNativeControl = result == SPELL_FAILED_NOT_IN_CONTROL;
        // PlayerbotAI's generic lost-control allowlist omits Ice Block. A
        // whitelisted learned recovery may proceed only if core itself accepts
        // it; no loss-of-control or immunity flags are changed.
        if (!checkNativeControl && (result != SPELL_FAILED_NOT_READY
            || !bot->HasGCD(info) || !bot->IsSpellReady(*info))) return false;
        Spell probe(bot, info, TRIGGERED_NONE);
        probe.m_targets.setUnitTarget(target);
        result = probe.CheckCast(true);
        if (checkNativeControl && result == SPELL_CAST_OK) return true;
        // A ready recovery must own the next GCD, or ordinary attacks can starve
        // it indefinitely. Ordinary player GCD lives in m_GCDCatMap; the separate
        // CooldownContainer global CD (CooldownIsGlobal categories) remains a
        // native blocker. CheckCast(false) skips strict ordinary GCD checks;
        // IsSpellReady still checks spell/category/container-global CD + lockout.
        if (result != SPELL_FAILED_NOT_READY || !bot->HasGCD(info) || !bot->IsSpellReady(*info)) return false;
        if (probe.CheckCast(false) != SPELL_CAST_OK) return false;
        waitGcd = true;
        return true;
    }

    // Assignment probes capability before an aura exists. A normal GCD may
    // delay cleansing, but does not make a ready collector unavailable.
    inline uint32 ReadyFeedbackCleanse(Player* member)
    {
        if (!member || !member->IsAlive() || !member->IsInWorld() || member->IsBeingTeleported()
            || member->GetMapId() != 585) return 0;
        PlayerbotAI* ai = member->GetPlayerbotAI();
        SpellEntry const* feedback = sSpellTemplate.LookupEntry<SpellEntry>(44335);
        if (!ai || !feedback) return 0;
        for (Rule const& rule : Rules(585, 24744))
        {
            if (rule.debuff != 44335) continue;
            for (Action action : {Action::Stoneform, Action::DivineShield, Action::IceBlock, Action::CloakOfShadows})
            {
                if (!(rule.actionMask & uint32(action))) continue;
                uint32 const spell = KnownSpell(action, member);
                bool waitGcd = false;
                if (spell && CanClear(action, spell, feedback) && Castable(ai, member, member, spell, waitGcd))
                    return spell;
            }
        }
        return 0;
    }

    inline SpellAuraHolder* Affected(Player* target, Rule const& rule)
    {
        if (!target) return nullptr;
        SpellAuraHolder* holder = target->GetSpellAuraHolder(rule.debuff);
        return holder && !holder->IsPositive() && Threshold(rule, holder->GetStackAmount()) ? holder : nullptr;
    }

    inline bool Member(Player* bot, Player* member)
    {
        return bot && member && member->IsAlive() && member->IsInWorld()
            && !member->IsBeingTeleported() && member->IsInMap(bot)
            && (member == bot || (bot->GetGroup() && member->GetGroup() == bot->GetGroup()));
    }

    using TargetKey = std::tuple<uint32, uint32, ObjectGuid, ObjectGuid, ObjectGuid>;
    using RetryKey = std::tuple<TargetKey, ObjectGuid, uint32>;
    struct Lease { ObjectGuid owner; uint32 at = 0, duration = 0; };
    struct Coordinator
    {
        std::mutex mutex;
        std::map<TargetKey, Lease> targets;
        std::map<RetryKey, uint32> failures;
    };
    inline Coordinator& Shared() { static Coordinator state; return state; }
    inline TargetKey Key(Candidate const& candidate)
    {
        return {candidate.rule.map, candidate.instance, candidate.groupGuid,
            candidate.bossGuid, candidate.targetGuid};
    }
    inline RetryKey Retry(Candidate const& candidate, Player* bot)
    {
        return {Key(candidate), bot->GetObjectGuid(), uint32(candidate.action)};
    }
    inline bool Context(Player* bot, Unit* boss, Candidate const& candidate)
    {
        return bot && boss && bot->IsInWorld() && boss->IsInWorld()
            && bot->GetMapId() == candidate.rule.map && bot->GetInstanceId() == candidate.instance
            && boss->GetEntry() == candidate.rule.boss && boss->GetObjectGuid() == candidate.bossGuid
            && boss->IsInMap(bot) && candidate.groupGuid == (bot->GetGroup()
                ? bot->GetGroup()->GetObjectGuid() : bot->GetObjectGuid());
    }
    inline bool Available(Player* bot, Candidate const& candidate, uint32 now)
    {
        Coordinator& shared = Shared();
        std::lock_guard<std::mutex> lock(shared.mutex);
        auto lease = shared.targets.find(Key(candidate));
        if (lease != shared.targets.end() && LeaseActive(lease->second.at, now, lease->second.duration)) return false;
        auto retry = shared.failures.find(Retry(candidate, bot));
        return retry == shared.failures.end() || !LeaseActive(retry->second, now, 1500);
    }

    inline Candidate Make(Player* bot, Unit* boss, Player* target, Rule const& rule, Action action)
    {
        Candidate candidate;
        candidate.rule = rule; candidate.target = target; candidate.targetGuid = target->GetObjectGuid();
        candidate.bossGuid = boss->GetObjectGuid(); candidate.instance = bot->GetInstanceId();
        candidate.groupGuid = bot->GetGroup() ? bot->GetGroup()->GetObjectGuid() : bot->GetObjectGuid();
        candidate.action = action; candidate.spell = KnownSpell(action, bot);
        return candidate;
    }

    inline bool SelfRecovery(Player* target, Unit* boss, Rule const& rule, uint32 now)
    {
        PlayerbotAI* ai = target->GetPlayerbotAI();
        SpellAuraHolder* holder = Affected(target, rule);
        if (!ai || !holder) return false;
        for (Action action : {Action::Stoneform, Action::DivineShield, Action::IceBlock, Action::CloakOfShadows})
        {
            if (!(rule.actionMask & uint32(action))) continue;
            Candidate c = Make(target, boss, target, rule, action);
            if (c.spell && Available(target, c, now) && CanClear(action, c.spell, holder)
                && Castable(ai, target, target, c.spell, c.waitGcd)) return true;
        }
        return false;
    }

    inline Candidate Select(PlayerbotAI* ai, Player* bot, Unit* boss, uint32 now)
    {
        if (!ai || !bot || !boss || !Member(bot, bot) || !boss->IsAlive()
            || !boss->IsInCombat() || !boss->IsInMap(bot)) return {};
        auto const rules = Rules(bot->GetMapId(), boss->GetEntry());
        for (Action action : {Action::Stoneform, Action::DivineShield, Action::IceBlock,
            Action::CloakOfShadows, Action::BlessingOfProtection})
        {
            if (!KnownSpell(action, bot)) continue;
            std::vector<Player*> targets{bot};
            if (action == Action::BlessingOfProtection)
            {
                targets.clear();
                if (Group* group = bot->GetGroup())
                    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                        if (Player* member = ref->getSource()) if (member != bot) targets.push_back(member);
                std::sort(targets.begin(), targets.end(), [](Player* a, Player* b)
                { return a->GetObjectGuid() < b->GetObjectGuid(); });
            }
            for (Rule const& rule : rules) for (Player* target : targets)
            {
                if (!(rule.actionMask & uint32(action)) || !Member(bot, target)) continue;
                SpellAuraHolder* holder = Affected(target, rule);
                Candidate c = Make(bot, boss, target, rule, action);
                if (!holder || !Available(bot, c, now) || !CanClear(action, c.spell, holder)) continue;
                if (action == Action::BlessingOfProtection && (!paladinaura::AllowsProtection(target) || PlayerbotAI::IsTank(target)
                    || boss->GetVictim() == target || SelfRecovery(target, boss, rule, now))) continue;
                if (Castable(ai, bot, target, c.spell, c.waitGcd)) return c;
            }
        }
        return {};
    }

    inline bool Claim(Player* bot, Unit* boss, Candidate const& candidate, uint32 now)
    {
        if (!candidate || !Member(bot, candidate.target) || !Context(bot, boss, candidate) || !boss->IsAlive()
            || !boss->IsInCombat()
            || candidate.target->GetObjectGuid() != candidate.targetGuid || !Affected(candidate.target, candidate.rule)) return false;
        Coordinator& shared = Shared();
        std::lock_guard<std::mutex> lock(shared.mutex);
        for (auto it = shared.targets.begin(); it != shared.targets.end();)
            if (!LeaseActive(it->second.at, now, it->second.duration)) it = shared.targets.erase(it); else ++it;
        for (auto it = shared.failures.begin(); it != shared.failures.end();)
            if (!LeaseActive(it->second, now, 1500)) it = shared.failures.erase(it); else ++it;
        if (shared.targets.count(Key(candidate)) || shared.failures.count(Retry(candidate, bot))) return false;
        shared.targets[Key(candidate)] = {bot->GetObjectGuid(), now, 10000};
        return true;
    }

    inline void Release(Player* bot, Candidate const& candidate, uint32 now, bool failed = true)
    {
        if (!bot) return;
        Coordinator& shared = Shared();
        std::lock_guard<std::mutex> lock(shared.mutex);
        auto found = shared.targets.find(Key(candidate));
        if (found != shared.targets.end() && found->second.owner == bot->GetObjectGuid()) shared.targets.erase(found);
        if (failed) shared.failures[Retry(candidate, bot)] = now;
    }

    // Accepted/queued is never success. Keep the lease while native effects are
    // pending; the caller ends a timed-out observation with Release().
    inline bool Finish(Player* bot, Unit* boss, Candidate const& candidate, uint32 now, bool castAccepted)
    {
        if (!bot) return false;
        if (!castAccepted || !Context(bot, boss, candidate) || !Member(bot, candidate.target)
            || candidate.target->GetObjectGuid() != candidate.targetGuid)
        { Release(bot, candidate, now); return false; }
        if (candidate.target->HasAura(candidate.rule.debuff)) return false;
        Coordinator& shared = Shared();
        std::lock_guard<std::mutex> lock(shared.mutex);
        auto found = shared.targets.find(Key(candidate));
        if (found == shared.targets.end() || found->second.owner != bot->GetObjectGuid()) return false;
        // Empty owner represents a short shared target cooldown after confirmed success.
        found->second = {ObjectGuid(), now, 1000};
        return true;
    }
}
