// Runs the production hook with explicit world/database/engine interface stubs.
// g++ -std=c++17 -Wall -Wextra -Werror -I .. BossStrategyDetectionTest.cpp -o test
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
constexpr int TYPEID_UNIT = 3, TYPEID_PLAYER = 4;
struct Map;
struct Unit;
struct ThreatManager
{
    std::map<Unit const*, float> threat;
    float getThreat(Unit const* member) const
    { auto it = threat.find(member); return it == threat.end() ? 0.0f : it->second; }
};
struct Unit
{
    Map* map = nullptr;
    bool alive = true, world = true, combat = false;
    int type = TYPEID_UNIT;
    uint32 entry = 0;
    uint64 guid = 0;
    Unit* victim = nullptr;
    ThreatManager threat;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInCombat() const { return combat; }
    bool IsInMap(Unit const* other) const { return map && other && map == other->map; }
    int GetTypeId() const { return type; }
    uint32 GetEntry() const { return entry; }
    Unit* GetVictim() const { return victim; }
    uint64 GetObjectGuid() const { return guid; }
    ThreatManager& getThreatManager() { return threat; }
};
using Creature = Unit;
using Pet = Unit;
struct Map
{
    uint32 id = 532;
    std::map<uint64, Unit*> creatures;
    Unit* GetCreature(uint64 guid) { auto it = creatures.find(guid); return it == creatures.end() ? nullptr : it->second; }
    Map& GetObjectsStore() { return *this; }
    template<class T> auto begin() { return creatures.begin(); }
    template<class T> auto end() { return creatures.end(); }
};
struct Group;
struct Player : Unit
{
    Player() { type = TYPEID_PLAYER; }
    bool real = false, teleport = false, tank = false, healer = false, ranged = true;
    uint64 selection = 0;
    Group* group = nullptr;
    Pet* pet = nullptr;
    std::set<Unit*> attackers;
    unsigned attacks = 0, selectionWrites = 0;
    bool IsBeingTeleported() const { return teleport; }
    bool isRealPlayer() const { return real; }
    Group* GetGroup() const { return group; }
    Map* GetMap() const { return map; }
    uint32 GetMapId() const { return map->id; }
    Pet* GetPet() const { return pet; }
    bool IsWithinDistInMap(Unit* unit, float) const { return IsInMap(unit); }
    uint64 GetSelectionGuid() const { return selection; }
    std::set<Unit*> const& getAttackers() const { return attackers; }
    char const* GetName() const { return "test-bot"; }
    void Attack(Unit*, bool) { ++attacks; }
    void SetSelectionGuid(uint64 guid) { ++selectionWrites; selection = guid; }
};
struct GroupReference
{
    Player* player = nullptr;
    GroupReference* following = nullptr;
    Player* getSource() const { return player; }
    GroupReference* next() const { return following; }
};
struct Group
{
    std::vector<GroupReference> refs;
    Player* leader = nullptr;
    void Assign(std::initializer_list<Player*> members)
    {
        refs.clear();
        for (Player* member : members) { refs.push_back({member, nullptr}); if (member) member->group = this; }
        for (size_t i = 1; i < refs.size(); ++i) refs[i - 1].following = &refs[i];
    }
    GroupReference* GetFirstMember() { return refs.empty() ? nullptr : &refs.front(); }
};
enum class BotState { BOT_STATE_COMBAT, BOT_STATE_NON_COMBAT };
struct PlayerbotAI
{
    Player* bot;
    Player* master = nullptr;
    std::set<std::string> strategies;
    bool changedNonCombat = false;
    explicit PlayerbotAI(Player* player) : bot(player) {}
    Player* GetBot() const { return bot; }
    static bool IsTank(Player* player) { return player->tank; }
    static bool IsHeal(Player* player) { return player->healer; }
    bool IsMelee(Player* player) const { return !player->ranged; }
    bool IsRanged(Player* player) const { return player->ranged; }
    bool HasStrategy(std::string const& name, BotState state) const
    { return state == BotState::BOT_STATE_COMBAT && strategies.count(name); }
    void ChangeStrategy(std::string const& command, BotState state)
    {
        if (state != BotState::BOT_STATE_COMBAT) changedNonCombat = true;
        if (command.front() == '+') strategies.insert(command.substr(1));
        else strategies.erase(command.substr(1));
    }
};
std::vector<std::string> split(std::string const& input, char delimiter)
{
    std::vector<std::string> result;
    size_t begin = 0;
    for (size_t end = input.find(delimiter);; end = input.find(delimiter, begin))
    {
        result.push_back(input.substr(begin, end - begin));
        if (end == std::string::npos) return result;
        begin = end + 1;
    }
}
struct Field
{
    std::string value;
    char const* GetString() const { return value.c_str(); }
    uint32 GetUInt32() const { return uint32(std::stoul(value)); }
};
struct Result
{
    std::vector<Field> rows;
    size_t current = 0;
    Field* Fetch() { return &rows[current]; }
    bool NextRow() { return ++current < rows.size(); }
};
struct Database
{
    std::unique_ptr<Result> Query(char const* sql)
    {
        auto result = std::make_unique<Result>();
        if (std::string(sql).find("SELECT DISTINCT name") == 0)
            result->rows = {{"boss_common"}, {"boss_101"}, {"boss_101_dps"}, {"boss_101_tank"}, {"boss_202"}};
        else result->rows = {{"101"}, {"202"}, {"303"}};
        return result;
    }
} CharacterDatabase;
struct Config { bool bossStrategies = true; float sightDistance = 80.0f; } sPlayerbotAIConfig;
struct Logger { template<class... Args> void outError(char const*, Args...) {} } sLog;
namespace WorldTimer
{
    uint32 now = 10000;
    uint32 getMSTime() { return now; }
    uint32 getMSTimeDiff(uint32 from, uint32 to) { return to - from; }
}

#include "playerbot/BossStrategyHook.h"

// INSERT_NATIVE_BOSS_FUNCTIONS

int main()
{
    unsigned checks = 0;
    auto require = [&](bool condition, char const* message)
    {
        ++checks;
        if (!condition) throw std::runtime_error(message);
    };
    Map local, otherInstance;
    Unit first, second, commonOnly, add, fakePlayer;
    first.entry = 101; second.entry = 202; commonOnly.entry = 303; add.entry = 404;
    fakePlayer.entry = 101; fakePlayer.type = TYPEID_PLAYER;
    for (Unit* unit : {&first, &second, &commonOnly, &add, &fakePlayer}) unit->map = &local;
    local.creatures = {{1, &first}, {2, &second}, {3, &commonOnly}, {4, &add}, {5, &fakePlayer}};
    Player bot, humanTank, leader, otherBot;
    for (Player* member : {&bot, &humanTank, &leader, &otherBot}) member->map = &local;
    humanTank.real = true; humanTank.tank = true; leader.real = true;
    Group group;
    group.Assign({&leader, &otherBot, &bot, &humanTank}); group.leader = &leader;
    PlayerbotAI ai(&bot); ai.master = &leader;
    bossstrategy::Load();
    auto detect = [&] { return bossstrategy::FightTargetEntry(&bot); };
    auto update = [&] { WorldTimer::now += 5001; bossstrategy::Update(&ai); };
    auto mounted = [&](char const* name) { return ai.strategies.count(std::string("custom::") + name) != 0; };

    require(detect() == 0, "idle party has no Boss");
    humanTank.selection = 1; bot.selection = 2; otherBot.selection = 2;
    require(detect() == 101, "human preselection overrides stale bot selections");
    update();
    require(mounted("boss_common") && mounted("boss_101") && mounted("boss_101_dps"), "selected Boss mounts production rules");
    require(!mounted("boss_101_tank"), "role filter remains authoritative");
    require(!bot.combat && !bot.victim && !bot.attacks && !bot.selectionWrites && bot.selection == 2,
        "preselection neither attacks nor rewrites target");
    require(!ai.changedNonCombat, "preselection mounts only the combat engine");
    humanTank.selection = 2; bot.selection = 1;
    update();
    require(detect() == 202 && mounted("boss_202") && !mounted("boss_101"), "human selection switch replaces stale Boss rules");
    humanTank.selection = bot.selection = otherBot.selection = 0;
    update();
    require(ai.strategies.empty(), "deselection removes Boss rules");

    // Tank is neither leader nor master and has no outgoing autoattack target.
    first.combat = true; first.victim = &humanTank; humanTank.attackers.insert(&first);
    bot.selection = 2; leader.selection = 2;
    require(detect() == 101, "nonleader human tank incoming Boss is detected without victim");
    update();
    require(mounted("boss_101") && !mounted("boss_202"), "incoming engagement activates the correct production strategy");
    humanTank.victim = &add;
    require(detect() == 101, "tank attacking an add still exposes incoming Boss");
    second.combat = true; bot.victim = &second;
    require(detect() == 101, "human engagement takes priority over bot's older Boss victim");
    humanTank.attackers.clear(); humanTank.victim = nullptr; first.victim = nullptr;
    humanTank.selection = 1;
    require(detect() == 202, "actual bot engagement precedes an unengaged human preselection");
    bot.victim = nullptr; second.combat = false; leader.selection = 0;
    first.combat = false; bot.selection = 0;
    require(detect() == 101, "unengaged human selection remains visible as preparation only");
    humanTank.selection = 0; humanTank.victim = &first;
    require(detect() == 0, "unengaged outgoing victim alone is not an active fight");
    humanTank.victim = nullptr;

    humanTank.attackers.insert(&first); first.combat = true;
    first.alive = false;
    require(detect() == 0, "dead Boss ignored"); first.alive = true;
    first.world = false;
    require(detect() == 0, "removed Boss ignored"); first.world = true;
    first.map = &otherInstance;
    require(detect() == 0, "incoming Boss from another actual instance ignored"); first.map = &local;
    humanTank.map = &otherInstance; humanTank.selection = 1;
    require(detect() == 0, "other-instance member's victim attackers and selection ignored"); humanTank.map = &local;
    humanTank.alive = false;
    require(detect() == 0, "dead member ignored"); humanTank.alive = true;
    humanTank.world = false;
    require(detect() == 0, "out-of-world member ignored"); humanTank.world = true;
    humanTank.teleport = true;
    require(detect() == 0, "teleporting member ignored"); humanTank.teleport = false;
    humanTank.attackers.clear(); humanTank.selection = 0;
    bot.teleport = true;
    require(detect() == 0, "teleporting observer ignored"); bot.teleport = false;
    require(bossstrategy::FightTargetEntry(nullptr) == 0, "null observer ignored");
    humanTank.selection = 5;
    require(detect() == 0, "matching entry on player is not a Boss");
    humanTank.selection = 4;
    require(detect() == 0, "unregistered creature ignored");
    humanTank.selection = 3;
    require(detect() == 303, "registry-only Boss supports common rules");
    update();
    require(mounted("boss_common") && ai.strategies.size() == 1, "common-only registry still mounts correctly");

    humanTank.selection = 0; otherBot.selection = 1;
    require(detect() == 101, "autonomous bot group selection support retained");
    otherBot.selection = 0; otherBot.attackers.insert(&first);
    require(detect() == 101, "bot group incoming Boss support retained");
    otherBot.attackers.clear();
    bot.group = nullptr; bot.selection = 2;
    require(detect() == 202, "solo bot selection support retained");
    bot.selection = 0; bot.attackers.insert(&first);
    require(detect() == 101, "solo bot incoming Boss detected");
    bot.attackers.clear(); bot.group = &group;

    humanTank.selection = 1;
    update();
    ai.strategies.clear();
    update();
    require(mounted("boss_101"), "engine strategy reset is repaired by existing hook");
    humanTank.selection = 2;
    bossstrategy::Update(&ai);
    require(mounted("boss_101") && !mounted("boss_202"), "existing five-second mount throttle retained");
    update();
    require(mounted("boss_202") && !mounted("boss_101"), "new target mounted when throttle expires");
    sPlayerbotAIConfig.bossStrategies = false; humanTank.selection = 1;
    update();
    require(mounted("boss_202") && !mounted("boss_101"), "configuration disable still respected");
    require(!bot.attacks && !bot.selectionWrites && !ai.changedNonCombat, "all hook paths preserve attack authority");
    bossstrategy::Forget(&ai);
    require(bossstrategy::states.empty(), "destruction hook clears state");
    // INSERT_NATIVE_BOSS_CHECKS
    std::cout << "BossStrategyDetectionTest: " << checks << " checks passed\n";
}
