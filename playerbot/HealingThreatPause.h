#pragma once

#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <vector>

// Database-configured healing pauses for immunity/threat-reset phases.
// This owns spell admission only; cast avoidance keeps movement ownership.
namespace healingpause
{
    inline bool RestoresHealth(SpellEntry const* spell)
    {
        if (!spell) return false;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            uint32 const effect = spell->Effect[i];
            if (effect == SPELL_EFFECT_HEAL || effect == SPELL_EFFECT_HEAL_MAX_HEALTH
                || effect == SPELL_EFFECT_HEAL_PCT || effect == SPELL_EFFECT_HEAL_MECHANICAL) return true;
            if (IsAuraApplyEffect(spell, SpellEffectIndex(i))
                && (spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL
                    || spell->EffectApplyAuraName[i] == SPELL_AURA_OBS_MOD_HEALTH)) return true;
        }
        return false;
    }

    struct Rule { uint32 map = 0, entry = 0, aura = 0; };
    inline std::vector<Rule> Rules()
    {
        struct Cache { std::mutex mutex; bool checked = false; uint32 at = 0; std::vector<Rule> rules; };
        static Cache cache;
        std::lock_guard<std::mutex> lock(cache.mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (cache.checked && WorldTimer::getMSTimeDiff(cache.at, now) < 5000) return cache.rules;
        cache.checked = true; cache.at = now;
        auto rows = CharacterDatabase.Query(
            "SELECT map,boss_entry,owner_entry,spell_id FROM ai_playerbot_boss_ability "
            "WHERE category='heal_threat_pause' AND spell_id<>0 UNION ALL SELECT 0,0,0,0");
        if (!rows) return cache.rules;
        std::vector<Rule> next;
        do
        {
            Field* f = rows->Fetch();
            uint32 const map = f[0].GetUInt32(), boss = f[1].GetUInt32();
            uint32 const owner = f[2].GetUInt32(), aura = f[3].GetUInt32();
            if (!aura) continue;
            if (!sSpellTemplate.LookupEntry<SpellEntry>(aura)) return cache.rules;
            if (boss) next.push_back({map, boss, aura});
            if (owner && owner != boss) next.push_back({map, owner, aura});
        } while (rows->NextRow());
        cache.rules.swap(next);
        return cache.rules;
    }

    struct State
    {
        std::map<ObjectGuid, Rule> observed;
        bool paused = false;
        uint32 group = 0, map = 0, instance = 0;
    };
    inline std::shared_ptr<State> GetState(uint32 guid)
    {
        static std::mutex mutex;
        static std::map<uint32, std::shared_ptr<State>> states;
        std::lock_guard<std::mutex> lock(mutex);
        auto& state = states[guid];
        if (!state) state = std::make_shared<State>();
        return state;
    }

    inline bool TankHasLead(Player* healer, Unit* source)
    {
        Group* group = healer->GetGroup();
        if (!group) return true;
        bool tankAlive = false;
        float rival = 0.0f;
        Player* victimTank = nullptr;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(healer)) continue;
            if (PlayerbotAI::IsTank(member))
            {
                tankAlive = true;
                if (source->GetVictim() == member) victimTank = member;
            }
            else rival = std::max(rival, source->getThreatManager().getThreat(member));
        }
        if (!tankAlive || !victimTank) return false;
        float const threat = source->getThreatManager().getThreat(victimTank);
        return threat > 0.0f && threat > rival;
    }

    inline bool Active(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot) return false;
        auto state = GetState(bot->GetGUIDLow());
        if (!bot->IsInWorld() || !bot->IsAlive() || bot->IsBeingTeleported()
            || !bot->GetGroup() || !PlayerbotAI::IsHeal(bot))
        {
            *state = State();
            return false;
        }
        if (state->group != bot->GetGroup()->GetId() || state->map != bot->GetMapId()
            || state->instance != bot->GetInstanceId())
        {
            *state = State();
            state->group = bot->GetGroup()->GetId();
            state->map = bot->GetMapId();
            state->instance = bot->GetInstanceId();
        }
        auto const rules = Rules();
        std::set<Unit*> candidates;
        candidates.insert(bot->GetVictim());
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
            candidates.insert(member->GetVictim());
            for (Unit* enemy : member->getAttackers()) candidates.insert(enemy);
        }
        bool bossThreatHold = false;
        for (Unit* source : candidates)
        {
            if (!partypos::EngagedByParty(bot, source)) continue;
            if (partypos::IsBossLike(source)
                && ai::AttackAction::WaitingForTankThreat(ai, bot, source)) bossThreatHold = true;
            for (Rule const& rule : rules)
                if (rule.map == bot->GetMapId() && rule.entry == source->GetEntry() && source->HasAura(rule.aura))
                    state->observed[source->GetObjectGuid()] = rule;
        }
        for (auto it = state->observed.begin(); it != state->observed.end();)
        {
            Unit* source = ai->GetUnit(it->first);
            Rule const& saved = it->second;
            bool configured = false;
            for (Rule const& rule : rules)
                if (rule.map == saved.map && rule.entry == saved.entry && rule.aura == saved.aura) configured = true;
            // Keep an observed phase through the zero-threat reset, even if the
            // source temporarily has no victim. Do not invent engagement for new sources.
            if (!configured || saved.map != bot->GetMapId() || !source || !source->IsAlive()
                || !source->IsInWorld() || !source->IsInMap(bot) || !source->IsInCombat()
                || (!source->HasAura(saved.aura) && TankHasLead(bot, source)))
                it = state->observed.erase(it);
            else ++it;
        }
        bool const paused = bossThreatHold || !state->observed.empty();
        if (paused != state->paused)
            sLog.outError("[HEAL-THREAT-PAUSE] bot=%s map=%u inst=%u paused=%u sources=%u",
                bot->GetName(), bot->GetMapId(), bot->GetInstanceId(), uint32(paused), uint32(state->observed.size()));
        state->paused = paused;
        return paused;
    }
}
