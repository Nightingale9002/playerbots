#include <initializer_list>
#include <iostream>
#include <string>
#include <vector>

struct Unit
{
    bool combat = false;
    Unit* victim = nullptr;
    std::vector<Unit*> attackers;
    unsigned clears = 0;
    bool IsInCombat() const { return combat; }
    Unit* GetVictim() const { return victim; }
    const std::vector<Unit*>& getAttackers() const { return attackers; }
    void ClearInCombat() { combat = false; ++clears; }
};
struct Group;
struct Player : Unit
{
    bool tank = true, alive = true, world = true;
    unsigned map = 1;
    Group* group = nullptr;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInMap(const Player* other) const { return map == other->map; }
    Group* GetGroup() const { return group; }
};
struct GroupReference
{
    Player* member = nullptr;
    GroupReference* nextRef = nullptr;
    Player* getSource() const { return member; }
    GroupReference* next() const { return nextRef; }
};
struct Group
{
    std::vector<GroupReference> refs;
    Group(std::initializer_list<Player*> members)
    {
        for (Player* p : members) refs.push_back({p, nullptr});
        for (std::size_t i = 1; i < refs.size(); ++i) refs[i-1].nextRef = &refs[i];
    }
    GroupReference* GetFirstMember() { return refs.empty() ? nullptr : &refs.front(); }
};
struct PlayerbotAI
{
    Player* bot;
    Player* GetBot() const { return bot; }
    bool IsTank(const Player* p) const { return p->tank; }
};
namespace ai
{
@@HELPERS@@
bool IsTankCombatPickup(PlayerbotAI* ai);
}
@@PICKUP@@

struct Fixture
{
    Player bot, mate;
    Unit enemy;
    Group group;
    PlayerbotAI ai;
    Fixture() : group({&bot, &mate}), ai{&bot}
    {
        bot.group = mate.group = &group;
        mate.tank = false;
    }
};
unsigned checks = 0, failures = 0, cases = 0;
void expect(const std::string& label, bool passed)
{
    ++checks;
    if (!passed) { ++failures; std::cerr << "FAIL " << label << '\n'; }
}
// Deliberately only a dispatch model: no real PullStrategy, movement, attack,
// engine queue, or OnPullEnded is linked. Actual predicate controls the branch.
void pickup(const std::string& label, PlayerbotAI* ai, bool expected)
{
    ++cases;
    bool pending = true;
    unsigned endCalls = 0;
    const bool admitted = ai::IsTankCombatPickup(ai);
    if (admitted) { ++endCalls; pending = false; }
    expect(label + ":predicate", admitted == expected);
    expect(label + ":pending-dispatch-model", pending == !expected && endCalls == unsigned(expected));
}
int main()
{
    pickup("null-ai", nullptr, false);
    { PlayerbotAI ai{nullptr}; pickup("null-bot", &ai, false); }
    { Fixture f; f.bot.tank=false; f.bot.combat=true; f.bot.victim=&f.enemy; pickup("non-tank", &f.ai, false); }
    { Fixture f; pickup("idle-no-enemy", &f.ai, false); }
    { Fixture f; f.bot.victim=&f.enemy; pickup("own-victim-combat0", &f.ai, false); }
    { Fixture f; f.bot.attackers.push_back(&f.enemy); pickup("own-attacker-combat0", &f.ai, false); }
    { Fixture f; f.bot.combat=true; f.bot.victim=&f.enemy; pickup("own-victim-combat1", &f.ai, true); }
    { Fixture f; f.bot.combat=true; f.bot.attackers.push_back(&f.enemy); pickup("own-attacker-combat1", &f.ai, true); }
    { Fixture f; f.bot.combat=true; pickup("own-stale-combat1", &f.ai, false); }
    { Fixture f; f.mate.victim=&f.enemy; pickup("party-victim-combat0", &f.ai, false); }
    { Fixture f; f.mate.attackers.push_back(&f.enemy); pickup("party-attacker-combat0", &f.ai, false); }
    { Fixture f; f.mate.combat=true; f.mate.victim=&f.enemy; pickup("party-victim-combat1", &f.ai, true); }
    { Fixture f; f.mate.combat=true; f.mate.attackers.push_back(&f.enemy); pickup("party-attacker-combat1", &f.ai, true); }
    { Fixture f; f.mate.combat=true; pickup("party-stale-combat1", &f.ai, false); }
    { Fixture f; f.mate.combat=true; f.mate.victim=&f.enemy; f.mate.alive=false; pickup("party-dead", &f.ai, false); }
    { Fixture f; f.mate.combat=true; f.mate.victim=&f.enemy; f.mate.world=false; pickup("party-out-of-world", &f.ai, false); }
    { Fixture f; f.mate.combat=true; f.mate.victim=&f.enemy; f.mate.map=2; pickup("party-other-map", &f.ai, false); }
    { Fixture f; f.group.refs[1].member=nullptr; pickup("party-null-member", &f.ai, false); }
    { Fixture f; f.bot.group=nullptr; pickup("no-group", &f.ai, false); }
    { Fixture f; f.bot.combat=true; f.mate.combat=true; f.mate.victim=&f.enemy; pickup("own-stale-party-real-combat", &f.ai, true); }

    std::cout << "cases=" << cases << " checks=" << checks << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
