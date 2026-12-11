#include "playerbot/CombatAura.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/encounters/prince/prince.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/BossBurstPolicy.h"

namespace ai::prince
{
    namespace { constexpr uint32 MapId = 532, Boss = 15690, Enfeeble = 30843; }
    static Creature* ActiveBoss(Player* bot)
    {
        return bot && bot->GetMapId() == MapId
            ? encountertactics::FindCreature(bot, Boss, 120.0f) : nullptr;
    }
    static bool BurstReady(Player* bot, Unit* boss)
    {
        return bot && bot->GetMapId() == MapId && !bot->HasAura(Enfeeble)
            && boss && boss->GetMapId() == MapId && boss->GetEntry() == Boss
            && prince::BurstReady(boss->GetHealthPercent());
    }
    static Unit* BurstTarget(Player* bot, bool groupHaste)
    {
        if (!bot || !bot->IsInCombat() || bot->GetMapId() != MapId || bot->HasAura(Enfeeble)) return nullptr;
        Unit* boss = bot->GetVictim();
        if (groupHaste && (!boss || boss->GetEntry() != Boss)) boss = ActiveBoss(bot);
        return BurstReady(bot, boss) && partypos::EngagedByParty(bot, boss) ? boss : nullptr;
    }
}

namespace ai::prince
{
    bossburst::Decision BurstDecision(Player* bot)
    {
        Creature* boss = ActiveBoss(bot);
        return boss ? bossburst::Decide(true, true, true, BurstReady(bot, boss)) : bossburst::Decision::Inherit;
    }
    bool TryBurst(PlayerbotAI* ai, bossburst::Actions const& actions, bool groupHaste)
    {
        Player* bot = ai->GetBot();
        if (bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        if (groupHaste && bot->getClass() != CLASS_SHAMAN) return false;
        Unit* prince = prince::BurstTarget(bot, groupHaste);
        if (!prince) return false;

        auto const cast = [&](std::string const& name)
        {
            if (!ai->DoSpecificAction(name, Event("prince burst"), true)) return false;
            sLog.outError("[PRINCE-BURST] inst=%u guid=%u hp=%.2f action=%s",
                bot->GetInstanceId(), bot->GetGUIDLow(), prince->GetHealthPercent(), name.c_str());
            return true;
        };
        if (groupHaste)
        {
            if (combataura::HasBloodlustOrHeroism(bot)) return false;
            return cast("heroism") || cast("bloodlust");
        }

        bool const melee = ai->IsMelee(bot);
        float const range = partypos::UsableCombatRange(bot, prince,
            melee ? partypos::ROLE_MELEE : partypos::ROLE_RANGED, false);
        bool const inRange = melee ? bot->IsWithinDistInMap(prince, range)
            : bot->IsInMap(prince) && bot->GetDistance(prince, true, DIST_CALC_COMBAT_REACH) <= range;
        if (!inRange || !bot->IsWithinLOSInMap(prince)
            || AttackAction::WaitingForTankThreat(ai, bot, prince)) return false;
        for (std::string const& name : actions())
            if (cast(name)) return true;
        return false;
    }
}
