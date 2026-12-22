#pragma once

class Creature;
class Player;
class PlayerbotAI;
class Unit;
struct SpellEntry;

namespace ai::leotheras
{
    void OnReadyCheck(Player* requester);
    bool ReadyForCheck(Player* member, bool move=false);
    bool HasPrepullPost(Player* member);
    bool Madness(Player* bot, Unit* target);
    Player* MadnessTarget(Player* bot);
    unsigned InnerManaReserve(Player* bot);
    bool ReserveMana(Player* bot, Unit* target, SpellEntry const* spell);
    bool InEncounterArea(Player* member);
    bool FireGearFor(Player* member);
    bool IsBoss(Unit const* boss);
    bool Humanoid(Unit const* boss);
    bool TryRedirect(PlayerbotAI* ai, bool& handled);
    bool HoldConsecration(Player* bot);
    bool ReserveDirectDamage(Unit* target, unsigned lifetimeMs);
    Player* Holder(Player* member, Unit* boss);
    Creature* TankPickupBoss(Player* bot);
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
