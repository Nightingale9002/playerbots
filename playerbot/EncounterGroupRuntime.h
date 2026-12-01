#pragma once

class Player;
class Unit;
class PlayerbotAI;

namespace ai::encountergroup
{
    // Refresh on the bot update thread. Admission queries below never load SQL.
    void Update(Player* bot);
    bool Active(Player* bot);
    Unit* Focus(Player* bot);
    bool AllowsTarget(Player* bot,Unit* target);
    bool HasAssignedOwner(Player* bot,Unit* target);
    Player* Owner(Player* bot,Unit* target);
    bool IsOwner(Player* bot,Unit* target);
    bool AllowsHealing(Player* bot,Unit* target);
    bool IsAssignedTank(Player* bot,Unit* patient);
    // The two Krosh healers keep their assigned mage at full health.
    Player* FullHealthPatient(Player* bot);
    Player* PlannedOwner(Player* bot, uint32 entry);
    bool PlannedTank(Player* bot, Player* patient);
}
