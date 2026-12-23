#include "playerbot/playerbot.h"
#include "playerbot/BotCombatRank.h"
#include "WarlockActions.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"

using namespace ai;

namespace
{
    bool InDungeonGroup(Player* bot)
    {
        return bot->IsInWorld() && bot->GetMap()->IsDungeon() && bot->GetGroup();
    }

    bool AllowDungeonFear(PlayerbotAI* ai, Unit* target)
    {
        Player* bot = ai->GetBot();
        if (!InDungeonGroup(bot))
            return true; // Preserve solo/world and PvP behavior.
        if (!target || !target->IsAlive() || !bot->CanAttack(target))
            return false;
        // Do not automatically scatter dungeon packs. An explicit CC mark
        // remains a way for the group to request Fear on a chosen add.
        if (target->GetTypeId() == TYPEID_UNIT &&
            (ai::combatrank::IsWorldBoss(static_cast<Creature*>(target)) ||
             sObjectMgr.IsEncounter(target->GetEntry(), target->GetMapId())))
            return false;
        AiObjectContext* context = ai->GetAiObjectContext();
        return PossibleAttackTargetsValue::IsCcMarked(target, bot) ||
            ai->GetUnit(AI_VALUE(ObjectGuid, "rti cc target")) == target;
    }
}

bool CastFearAction::isUseful()
{
    return AllowDungeonFear(ai, GetTarget()) && CastRangedDebuffSpellAction::isUseful();
}

bool CastFearAction::Execute(Event& event)
{
    return AllowDungeonFear(ai, GetTarget()) && CastRangedDebuffSpellAction::Execute(event);
}

bool CastFearOnCcAction::isUseful()
{
    return AllowDungeonFear(ai, GetTarget()) && CastCrowdControlSpellAction::isUseful();
}

bool CastFearOnCcAction::Execute(Event& event)
{
    return AllowDungeonFear(ai, GetTarget()) && CastCrowdControlSpellAction::Execute(event);
}

bool CastHowlOfTerrorAction::isUseful()
{
    // "Enemy ten yards" alone is not a safe reason to fear an entire pack.
    return !InDungeonGroup(bot) && CastMeleeAoeSpellAction::isUseful();
}

bool CastHowlOfTerrorAction::Execute(Event& event)
{
    return !InDungeonGroup(bot) && CastMeleeAoeSpellAction::Execute(event);
}
