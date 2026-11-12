
#include "playerbot/playerbot.h"
#include "DruidActions.h"
#include "playerbot/strategy/DpsFsm.h"

using namespace ai;

bool CastCasterFormAction::Execute(Event& event)
{
    if (ai::dpsfsm::DeferEngineFormAction(ai, getName()))
        return false;
    ai->RemoveShapeshift();
    return true;
}