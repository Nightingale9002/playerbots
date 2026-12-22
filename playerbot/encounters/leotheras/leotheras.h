#pragma once

class Creature;
class Player;
class PlayerbotAI;
class Unit;
namespace ai::encounterposition { struct FixedBossPoint; }

namespace ai::leotheras
{
    bool FireGearFor(Player* member);
    bool Humanoid(Unit const* boss);
    Unit* RedirectTarget(Player* hunter, Player*& receiver);
    Player* Holder(Player* member, Unit* boss);
    Creature* TankPickupBoss(Player* bot);
    bool ReturnPoint(Player* bot, encounterposition::FixedBossPoint& point);
    bool Tick(PlayerbotAI* ai);
    bool Whirling(Unit* enemy);
    bool RecallPet(Player* bot);
    bool BleedingPlayer(Unit* patient);
    bool Whispered(Player* bot);
    bool PersonalTarget(Player* bot, Unit* enemy);
    bool AllowsTarget(Player* bot, Unit* caster, Unit* target);
    Player* DemonTank(Player* bot, Unit* enemy);
    Player* HealingAnchor(Player* bot);
}
