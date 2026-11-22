#pragma once

#include "playerbot/playerbot.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"

namespace ai::akilzon
{
    constexpr uint32 Eagle = 24858;
    constexpr uint32 Seed = 27243;
    constexpr uint32 SeedExplosion = 27285;
    constexpr size_t SeedPackSize = 3;

    inline Player* MainTank(Player* bot)
    {
        Group* group = bot->GetGroup();
        Player* first = nullptr;
        if (!group) return nullptr;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)
                || !PlayerbotAI::IsTank(member)) continue;
            if (group->IsLeader(member->GetObjectGuid())) return member;
            if (!first) first = member;
        }
        return first;
    }

    inline Creature* ActiveBoss(Player* bot)
    {
        if (bot->GetMapId() != 568 || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_AKILZON) != IN_PROGRESS) return nullptr;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_AKILZON, true);
        return boss && boss->IsAlive() ? boss : nullptr;
    }

    inline bool OpeningHeld(Player* bot, Unit* boss)
    {
        Player* tank = MainTank(bot);
        if (!tank || bot == tank) return false;
        if (!boss->IsInCombat()) return true;
        Unit* victim = boss->GetVictim();
        if (victim && victim != tank && victim->IsPlayer()
            && PlayerbotAI::IsTank(static_cast<Player*>(victim))
            && bot->GetGroup()->IsMember(victim->GetObjectGuid()))
            tank = static_cast<Player*>(victim);
        return boss->GetVictim() != tank || boss->getThreatManager().getThreat(tank)
            < std::max(1000.0f, float(sPlayerbotAIConfig.waitForAttackThreatLeadBoss));
    }

    inline bool RecoverBoss(PlayerbotAI* ai, Creature* boss)
    {
        Player* bot = ai->GetBot();
        if (MainTank(bot) != bot || boss->GetVictim() == bot || !boss->CanAttackOnSight(bot)) return false;
        uint32 spell = 0;
        Unit* target = boss;
        switch (bot->getClass())
        {
            case CLASS_DRUID: spell = 6795; break;
            case CLASS_WARRIOR: spell = 355; break;
            case CLASS_PALADIN:
                spell = 31789;
                target = boss->GetVictim();
                if (!target || !target->IsPlayer() || !bot->GetGroup()->IsMember(target->GetObjectGuid()))
                    return false;
                break;
            default: return false;
        }
        return sServerFacade.IsSpellReady(bot, spell) && ai->CanCastSpell(spell, target, 0)
            && ai->CastSpell(spell, target);
    }

    inline std::vector<Creature*> LiveEagles(Creature* boss)
    {
        std::vector<Creature*> eagles;
        auto& store = boss->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* eagle = it->second;
            if (eagle && eagle->GetEntry() == Eagle && eagle->IsAlive() && eagle->IsInWorld()
                && eagle->GetSpawnerGuid() == boss->GetObjectGuid())
                eagles.push_back(eagle);
        }
        return eagles;
    }
}
