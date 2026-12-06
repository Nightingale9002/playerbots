#include "playerbot/playerbot.h"
#include "UnstuckAction.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/encounters/nightbane/nightbane.h"

bool UnstuckAction::Execute(Event& event)
{
    std::string source = event.getSource();
    Player* bot = ai->GetBot();
    if (partypos::MechanicOwnsPosition(bot) || ai::spread::OwnsPosition(bot)
        || partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot)
        || ai::nightbane::MainTank(bot)) return false;
    Player* master = ai->GetMaster();

    // Default action if no specific source is matched
    if (source.empty())
    {
        ai->TellDebug(master,BOT_TEXT("Unstuck: No specific source, resetting."), "debug unstuck");
        return ai->DoSpecificAction("reset", event, true);
    }

    // Handle move stuck scenarios
    if (source.find("move stuck") != std::string::npos)
    {
        ai->TellDebug(master,BOT_TEXT("Unstuck: Move stuck detected, resetting."), "debug unstuck");
        return ai->DoSpecificAction("reset", event, true);
    }

    // Handle long move stuck scenarios
    if (source.find("move long stuck") != std::string::npos)
    {
        ai->TellDebug(master,BOT_TEXT("Unstuck: Long move stuck detected, attempting hearthstone or repop."), "debug unstuck");
        if (AI_VALUE2(bool, "action useful", "hearthstone") && bot->IsAlive())
        {
            return ai->DoSpecificAction("hearthstone", event, true);
        }
        else
        {
            return ai->DoSpecificAction("repop", event, true);
        }
    }

    // Handle combat stuck scenarios
    if (source.find("combat stuck") != std::string::npos)
    {
        ai->TellDebug(master,BOT_TEXT("Unstuck: Combat stuck detected, resetting position."), "debug unstuck");
        return ai->DoSpecificAction("reset", event, true);
    }

    // Handle long combat stuck scenarios
    if (source.find("combat long stuck") != std::string::npos)
    {
        ai->TellDebug(master,BOT_TEXT("Unstuck: Long combat stuck detected, attempting hearthstone or repop."), "debug unstuck");
        if (AI_VALUE2(bool, "action useful", "hearthstone") && bot->IsAlive())
        {
            return ai->DoSpecificAction("hearthstone", event, true);
        }
        else
        {
            return ai->DoSpecificAction("repop", event, true);
        }
    }

    // Fallback to reset if no specific condition is met
    ai->TellDebug(master,BOT_TEXT("Unstuck: Fallback to reset action."), "debug unstuck");
    return ai->DoSpecificAction("reset", event, true);
}
