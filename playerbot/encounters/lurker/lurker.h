#pragma once
#include <map>
#include <vector>
class Player;
class Creature;
namespace ai::encountergroup { struct ReadyMember; }
namespace ai::lurker
{
    constexpr unsigned MapId = 548, Boss = 21217;
    struct Post { unsigned home, pickup; };
    using Layout = std::map<unsigned, Post>;
    bool AtPool(Player* requester);
    bool Ended(Player* member);
    Layout Assign(Player* requester, std::vector<encountergroup::ReadyMember> const& roster, unsigned mainTank);
    bool Move(Player* bot, Post post, Creature* boss);
    bool Fixed(Post post);
    bool AtPost(Player* bot, Post post);
}
