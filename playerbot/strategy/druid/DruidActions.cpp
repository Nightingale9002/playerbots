
#include "playerbot/playerbot.h"
#include "DruidActions.h"
#include "playerbot/strategy/DpsFsm.h"

using namespace ai;

bool CastRebirthAction::TankReady(Player* player)
{
    // Both encounters require an empty attacker set and release from tank duties.
    if (!ai::hyjal::IdleRebirth(player) && !ai::the_eye_kaelthas::IdleRebirth(player))
        return false;

    // AttackStop can clear attackers during a targeted spell without a tank swap.
    // Only inspect this bear's hostile links, including adds, never the whole map.
    for (auto& ref : player->getHostileRefManager())
    {
        auto* threat = ref.getSource();
        if (threat && threat->getCurrentVictim() == &ref)
            return false;
    }
    return true;
}

bool CastCasterFormAction::Execute(Event& event)
{
    if (ai::dpsfsm::DeferEngineFormAction(ai, getName()))
        return false;
    ai->RemoveShapeshift();
    return true;
}