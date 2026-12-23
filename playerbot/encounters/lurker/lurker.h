#pragma once
#include <functional>
#include <map>
#include <vector>
class Player;
class PlayerbotAI;
class Unit;
class Creature;
namespace ai::encountergroup { struct ReadyMember; }
namespace ai::lurker
{
    constexpr unsigned MapId = 548, Boss = 21217;
    constexpr unsigned FirstIsland = 4, FirstRing = 22;
    struct Post
    {
        unsigned home, pickup;
        bool returnToWater = false;
        bool OnIsland() const { return home >= FirstIsland && home < FirstRing; }
        unsigned Island() const { return (home - FirstIsland) % 3; }
    };
    using Layout = std::map<unsigned, Post>;
    unsigned GuardianRoute(Unit* target);
    bool SubmergedPost(Player* bot, Post& post, Creature*& boss);
    Creature* AddFocus(Player* bot, Creature* boss, Post post, std::function<bool(Creature*)> const& admit);
    // Submerge owns selection even when no living add passes admission.
    Unit* DamageFocus(PlayerbotAI* ai, bool melee, std::function<Unit*()> const& priority, bool& submerged);
    bool AtPool(Player* requester);
    bool Ended(Player* member);
    unsigned FishingSpell(Player* bot, Post post);
    bool Fish(Player* bot, Post post);
    bool HasFishingGear(Player const* bot);
    void RestoreWeapons(Player* bot);
    void PreferMeleeTank(std::vector<encountergroup::ReadyMember>& roster);
    Layout Assign(Player* requester, std::vector<encountergroup::ReadyMember> const& roster, unsigned mainTank);
    bool Move(Player* bot, Post post, Creature* boss);
    bool AtPost(Player* bot, Post post);
}
