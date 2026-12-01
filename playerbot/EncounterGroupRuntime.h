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
    bool AllowsHealing(Player* bot,Unit* target);
    bool IsAssignedTank(Player* bot,Unit* patient);
}
