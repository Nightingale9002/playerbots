#pragma once
#include <vector>

class Player;
class PlayerbotAI;
class Unit;
namespace ai::encountercombat { struct WavePost; }

namespace ai::hyjal
{
    bool Invader(Player* bot, Unit* enemy);
    Player* SlowMage(Player* bot);
    bool HoldingGate(Player* bot);
    bool Approach(PlayerbotAI* ai);
    Player* Owner(Player* bot, Unit* enemy, bool* canAssist = nullptr);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    bool Preparing(Player* bot);
    bool ReserveRedirect(Player* bot);
    Unit* InfernalFocus(PlayerbotAI* ai);
    bool FireGearFor(Player* bot);
    bool StageForBoss(PlayerbotAI* ai);
    bool IdleRebirth(Player* bot);
    Unit* StunSource(Player* bot);
    bool OverloadsBear(Player* bot, Unit* enemy, unsigned& added);
    bool DeferPickup(Player* bot, Unit* enemy);
    Unit* AbominationHandoff(Player* bot);
    bool Defend(PlayerbotAI* ai, encountercombat::WavePost& post);
}
