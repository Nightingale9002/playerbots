#pragma once

class Creature;
class Player;
class PlayerbotAI;
class Unit;
namespace ai::encounterposition { struct FixedBossPoint; }

namespace ai::leotheras
{
    bool FireGearFor(Player* member);
    bool IsBoss(Unit const* boss);
    bool Humanoid(Unit const* boss);
    bool TryRedirect(PlayerbotAI* ai, bool& handled);
    bool HoldConsecration(Player* bot);
    bool ReserveDirectDamage(Unit* target, unsigned lifetimeMs);
    Player* Holder(Player* member, Unit* boss);
    Creature* TankPickupBoss(Player* bot);
    bool ReturnPoint(Player* bot, encounterposition::FixedBossPoint& point);
    bool Tick(PlayerbotAI* ai);
    bool Whirling(Unit* enemy);
    bool HoldThreatRelief(Player* bot);
    bool PreloadDot(Player* bot, Unit* boss, unsigned firstRank);
    bool RecallPet(Player* bot);
    bool BleedingPlayer(Unit* patient);
    bool BleedDue(Unit* patient, unsigned withinMs);
    bool Whispered(Player* bot);
    bool PersonalTarget(Player* bot, Unit* enemy);
    bool AllowsTarget(Player* bot, Unit* caster, Unit* target);
    Player* DemonTank(Player* bot, Unit* enemy);
    Player* HealingAnchor(Player* bot);
}
