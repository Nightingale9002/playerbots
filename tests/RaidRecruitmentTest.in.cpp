// Native world/session/profile execution is doubled. INSERT blocks are production code.
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "playerbot/RecruitmentState.h"
#include "playerbot/PendingBotLogins.h"
using uint8 = std::uint8_t;
using int32 = std::int32_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
// INSERT_CONSTANTS
constexpr int HIGHGUID_PLAYER = 0;
enum AccountTypes { SEC_PLAYER = 0, SEC_GAMEMASTER = 2 };
enum class BotAlwaysOnline { ACTIVE = 1 };
enum class PlayerbotSecurityLevel { PLAYERBOT_SECURITY_INVITE };
struct ObjectGuid
{
    uint32 value = 0;
    ObjectGuid() = default;
    ObjectGuid(int, uint32 guid) : value(guid) {}
    bool IsEmpty() const { return value == 0; }
    bool operator==(ObjectGuid rhs) const { return value == rhs.value; }
    bool operator!=(ObjectGuid rhs) const { return value != rhs.value; }
};
struct Player;
struct Group;
struct WorldSession;
struct Event { Event(char const*, char const*, Player*) {} };
struct WorldPacket
{
    std::string name;
    WorldPacket& operator<<(char const* value) { name = value; return *this; }
    WorldPacket& operator<<(uint32) { return *this; }
};
constexpr int CHAT_MSG_RAID = 1, LANG_UNIVERSAL = 0, CHAT_TAG_NONE = 0;
constexpr int CLASS_DRUID = 11, CLASS_HUNTER = 3, CLASS_WARLOCK = 9, CLASS_MAGE = 8;
static std::map<uint32, Player*> world;
static std::vector<std::unique_ptr<Player>> players;
static std::vector<std::unique_ptr<Group>> groups;
static std::vector<std::string> messages;
static std::vector<std::string> teamMessages;
static bool commandAllowed = true, inviteAllowed = true, acceptAllowed = true;
static bool prepareAllowed = true, convertAllowed = true, permissionAllowed = true;
static bool changeGroupDuringPrepare = false, fillDuringInvite = false;
static uint32 prepareCount = 0, loadedCount = 0, successCount = 0;
static uint32 nextBot = 100, nextGroup = 1;
static bool submitAllowed = true;
static std::vector<uint32> candidateIds;
constexpr uint32 DEFAULT_MAX_LEVEL = 70, ITEM_CLASS_ARMOR = 4;
constexpr uint32 ITEM_QUALITY_NORMAL = 1, ITEM_QUALITY_EPIC = 4, EQUIPMENT_SLOT_CHEST = 4;
struct ItemPrototype { uint32 Class = 4, RequiredLevel = 1, Duration = 0; };
struct RandomItems
{
    uint32 GetSpecId(uint8, char const*) const { return 1; }
    bool CanEquipArmor(uint8, uint32, uint32, ItemPrototype const*) const { return true; }
    int GetStatWeight(uint32, uint32) const { return 1; }
    std::vector<uint32> Query(uint32, uint8, uint32, uint32, uint32) const { return {}; }
} sRandomItemMgr;
uint32 urand(uint32 first, uint32) { return first; }
struct Field
{
    uint32 value;
    uint32 GetUInt32() const { return value; }
    uint8 GetUInt8() const { return uint8(value); }
};
struct QueryResult
{
    std::vector<std::array<Field, 3>> rows;
    std::size_t row = 0;
    Field* Fetch() { return rows.at(row).data(); }
    bool NextRow() { return ++row < rows.size(); }
};
struct Database
{
    std::unique_ptr<QueryResult> PQuery(char const*, uint32, char const*, char const*)
    {
        auto result = std::make_unique<QueryResult>();
        auto ids = candidateIds.empty() ? std::vector<uint32>{nextBot++} : candidateIds;
        for (uint32 id : ids) result->rows.push_back({Field{id}, Field{1}, Field{70}});
        return result;
    }
} CharacterDatabase;
struct Security
{
    bool CheckLevelFor(PlayerbotSecurityLevel, bool, Player*) { return permissionAllowed; }
};
struct AI
{
    bool real = false;
    Player* master = nullptr;
    Security security;
    uint32 resets = 0;
    bool IsRealPlayer() const { return real; }
    Security* GetSecurity() { return &security; }
    void SetMaster(Player* value) { master = value; }
    void InitializeGroupBehavior(Player* value) { master = value; }
    void DoSpecificAction(char const*, Event const&, bool) { ++resets; }
};
struct WorldSession
{
    Player* player;
    uint32 account;
    AccountTypes security = SEC_GAMEMASTER;
    bool loggingOut = false;
    uint32 GetAccountId() const { return account; }
    AccountTypes GetSecurity() const { return security; }
    bool isLogingOut() const { return loggingOut; }
    void HandleGroupRaidConvertOpcode(WorldPacket&);
    void HandleGroupInviteOpcode(WorldPacket&);
    void HandleGroupAcceptOpcode(WorldPacket&);
};
struct Player
{
    uint32 guid, level = 70, team = 0;
    uint8 cls = 1;
    bool human, alive = true, combat = false, taxi = false, teleport = false;
    bool inWorld = true, battleground = false, arena = false, hasSession = true;
    bool dungeonExit = false, manager = false;
    std::string key, name;
    Group* group = nullptr;
    Group* originalGroup = nullptr;
    Group* invite = nullptr;
    AI ai;
    WorldSession session;
    Player(uint32 id, bool real = false, uint32 account = 1000)
        : guid(id), human(real), name("P" + std::to_string(id)), session{this, account}
    { world[id] = this; }
    static uint32 TeamForRace(uint8 race) { return race == 1 ? 0 : 1; }
    bool GetPlayerbotMgr() const { return manager; }
    void CreatePlayerbotMgr() { manager = true; }
    void CreatePlayerbotAI() {}
    ObjectGuid GetObjectGuid() const { return ObjectGuid(HIGHGUID_PLAYER, guid); }
    uint32 GetGUIDLow() const { return guid; }
    uint32 GetLevel() const { return level; }
    uint32 GetTeam() const { return team; }
    uint8 getClass() const { return cls; }
    char const* GetName() const { return name.c_str(); }
    bool IsAlive() const { return alive; }
    bool IsInCombat() const { return combat; }
    bool IsTaxiFlying() const { return taxi; }
    bool IsBeingTeleported() const { return teleport; }
    bool IsInWorld() const { return inWorld; }
    bool InBattleGround() const { return battleground; }
    bool InArena() const { return arena; }
    bool isRealPlayer() const { return human; }
    bool HasPendingBotDungeonExit() const { return dungeonExit; }
    Group* GetGroup() const { return group; }
    Group* GetOriginalGroup() const { return originalGroup; }
    Group* GetGroupInvite() const { return invite; }
    WorldSession* GetSession() { return hasSession ? &session : nullptr; }
    AI* GetPlayerbotAI() { return human && !ai.real ? nullptr : &ai; }
    void UninviteFromGroup() { invite = nullptr; }
};
struct Group
{
    struct Slot { ObjectGuid guid; uint8 group; };
    uint32 id;
    ObjectGuid leader;
    bool raid = true, battle = false, rejectMoves = false;
    uint32 moves = 0, staged = 0, updates = 0;
    std::vector<Slot> members;
    Group(uint32 identity, ObjectGuid captain) : id(identity), leader(captain) {}
    uint32 GetId() const { return id; }
    bool IsRaidGroup() const { return raid; }
    bool IsBattleGroup() const { return battle; }
    bool IsLeader(ObjectGuid guid) const { return leader == guid; }
    ObjectGuid GetLeaderGuid() const { return leader; }
    uint32 GetMembersCount() const { return members.size(); }
    bool IsFull() const { return members.size() >= (raid ? MAX_RAID_SIZE : MAX_GROUP_SIZE); }
    auto const& GetMemberSlots() const { return members; }
    uint8 GetMemberGroup(ObjectGuid guid) const
    {
        for (auto const& slot : members) if (slot.guid == guid) return slot.group;
        return MAX_RAID_SUBGROUPS + 1;
    }
    uint32 Count(uint8 subgroup) const
    {
        return std::count_if(members.begin(), members.end(),
            [&](auto const& slot) { return slot.group == subgroup; });
    }
    bool HasFreeSlotSubGroup(uint8 subgroup) const
    { return subgroup < MAX_RAID_SUBGROUPS && Count(subgroup) < MAX_GROUP_SIZE; }
    void Add(Player* player, uint8 subgroup)
    {
        assert(subgroup < MAX_RAID_SUBGROUPS && Count(subgroup) < MAX_GROUP_SIZE && !IsFull());
        members.push_back({player->GetObjectGuid(), subgroup});
        player->group = this;
        player->invite = nullptr;
    }
    bool AddFirstFree(Player* player)
    {
        for (uint8 subgroup = 0; subgroup < (raid ? MAX_RAID_SUBGROUPS : 1); ++subgroup)
            if (HasFreeSlotSubGroup(subgroup)) { Add(player, subgroup); return true; }
        return false;
    }
    void ChangeMembersGroup(ObjectGuid guid, uint8 subgroup, bool)
    {
        if (!raid || rejectMoves) return;
        for (auto& slot : members)
            if (slot.guid == guid)
            {
                if (slot.group == subgroup) return;
                // Native ChangeMembersGroup is unchecked: assert the invariant callers must keep.
                assert(subgroup < MAX_RAID_SUBGROUPS && Count(subgroup) < MAX_GROUP_SIZE);
                slot.group = subgroup;
                ++moves;
                if (subgroup >= 6) ++staged;
                return;
            }
    }
    void ChangeMembersGroup(Player* player, uint8 subgroup, bool send)
    { ChangeMembersGroup(player->GetObjectGuid(), subgroup, send); }
    void SendUpdate() { ++updates; }
    void BroadcastPacket(WorldPacket const& packet, bool) { teamMessages.push_back(packet.name); }
    uint32 RemoveMember(ObjectGuid guid, uint8)
    {
        members.erase(std::remove_if(members.begin(), members.end(),
            [&](auto const& slot) { return slot.guid == guid; }), members.end());
        if (world.count(guid.value)) world.at(guid.value)->group = nullptr;
        return members.size();
    }
};
struct ObjectManager
{
    ItemPrototype const* GetItemPrototype(uint32) const { return nullptr; }
    Player* GetPlayer(ObjectGuid guid, bool inWorld = true)
    {
        auto found = world.find(guid.value);
        return found == world.end() || (inWorld && !found->second->inWorld) ? nullptr : found->second;
    }
} sObjectMgr;
struct Config
{
    bool enabled = true;
    std::vector<uint32> randomBotAccounts{1000};
    bool IsInRandomAccountList(uint32 account) const { return account == 1000; }
} sPlayerbotAIConfig;
struct PlayerbotHolder
{
    static bool CheckPlayerBotCommand(Player*, AccountTypes, char const*, char const*, ObjectGuid)
    { return commandAllowed; }
};
struct ChatHandler
{
    explicit ChatHandler(WorldSession*) {}
    void PSendSysMessage(char const*, char const* text) { messages.emplace_back(text); }
    static void BuildChatPacket(WorldPacket& packet, int, char const* text, int, int, ObjectGuid, char const*)
    { packet.name = text; }
};
struct PlayerbotAI
{
    static bool IsHeal(Player* player);
    static bool IsTank(Player* player);
};
// INSERT_ROLE_TYPES
struct AiFactory
{
    static int GetPlayerSpecTab(Player const* player);
    static BotRoles GetPlayerRoles(Player const* player);
};
namespace simscenario
{
    static std::set<uint32> reserved;
    bool IsBotReserved(uint32 guid) { return reserved.count(guid) != 0; }
}
namespace playerbot
{
// INSERT_PROFILE_TYPES
namespace fixtureProfiles
{
// INSERT_PROFILE_DATA
// INSERT_PROFILE_INFERENCE
}
BotSpecialization const* FindBotSpecialization(std::string const& text)
{ return fixtureProfiles::FindBotSpecialization(text); }
std::string BotSpecializationHelp() { return fixtureProfiles::BotSpecializationHelp(); }
BotSpecialization const* GearSpecialization(Player* player)
{ return player ? FindBotSpecialization(player->key) : nullptr; }
BotSpecialization const* PlayerSpecialization(Player* player)
{ return fixtureProfiles::PlayerSpecialization(player); }
bool ApplyBotSpecialization(Player* player, BotSpecialization const& spec, std::string& error);
int FinishBotRecruitment(Player*);
}
bool PlayerbotAI::IsHeal(Player* player)
{ auto spec = playerbot::FindBotSpecialization(player->key); return !player->human && spec && spec->role == playerbot::Healer; }
bool PlayerbotAI::IsTank(Player* player)
{ auto spec = playerbot::FindBotSpecialization(player->key); return !player->human && spec && spec->role == playerbot::Tank; }
int AiFactory::GetPlayerSpecTab(Player const* player)
{ auto spec = playerbot::FindBotSpecialization(player->key); return spec ? spec->talentTab : 0; }
BotRoles AiFactory::GetPlayerRoles(Player const* player)
{
    auto spec = playerbot::FindBotSpecialization(player->key);
    return spec && spec->role == playerbot::Tank ? BOT_ROLE_TANK :
        (spec && spec->role == playerbot::Healer ? BOT_ROLE_HEALER : BOT_ROLE_DPS);
}
struct RandomManager
{
    struct Queued
    {
        playerbot::PendingBotLogins::RequestPtr request;
        std::string spec;
        uint32 level;
    };
    playerbot::PendingBotLogins logins;
    std::vector<Queued> callbacks;
    std::map<uint32, Player*> bots;
    std::set<uint32> quarantine;
    bool HasPendingBotLogin(uint32 guid) const { return logins.Contains(guid); }
    void CancelPlayerBotLogin(uint32 guid, uint64 owner) { logins.Cancel(guid, owner); }
    Player* GetPlayerBot(uint32 guid) const
    { auto found = bots.find(guid); return found == bots.end() ? nullptr : found->second; }
    std::set<uint32> lockedSpecs;
    std::map<uint32, std::map<std::string, uint32>> events;
    std::list<uint32> currentBots;
    void RemoveFromRotation(uint32 bot);
    void SetEventValue(uint32 bot, char const* name, uint32 value, uint32)
    { events[bot][name] = value; }
    void SetValue(Player* player, char const* name, uint32 value, std::string = "", int32 = -1)
    {
        if (std::string_view(name) == "specQuarantine")
        {
            assert(value == 0);
            quarantine.erase(player->guid);
            return;
        }
        if (std::string_view(name) == "specWeight")
        {
            assert(value == 0);
            lockedSpecs.erase(player->guid);
            return;
        }
        events[player->guid][name] = value;
    }
    uint32 GetValue(Player* player, char const* name) const { return GetValue(player->guid, name); }
    uint32 GetValue(uint32 guid, char const* name) const
    {
        if (std::string_view(name) == "specQuarantine") return quarantine.count(guid);
        auto const bot = events.find(guid);
        if (bot == events.end()) return 0;
        auto const event = bot->second.find(name);
        return event == bot->second.end() ? 0 : event->second;
    }
    void LogoutPlayerBot(uint32 guid) { bots.erase(guid); world.erase(guid); }
    void AddPlayerBot(uint32 guid, uint32, uint64 owner);
    int FireOne();
} sRandomPlayerbotMgr;
// INSERT_ROTATION_REMOVAL
struct Started { std::string spec; uint8 presetSize; uint8 fillSize; };
static std::vector<Started> started;
namespace playerbot
{
namespace
{
// INSERT_GLOBALS
// INSERT_HELPERS
// SQL result rows and item cache are doubles; candidate filtering and retry history are production code.
// INSERT_START
// INSERT_RAID
}
// INSERT_PUBLIC
}
static Player* MakePlayer(uint32 guid, bool human = false, uint32 account = 1000)
{
    players.emplace_back(std::make_unique<Player>(guid, human, account));
    return players.back().get();
}
static Player* Master() { return MakePlayer(1, true, 5); }
static Group* MakeGroup(Player* master, uint8 subgroup = 5, bool raid = true)
{
    groups.emplace_back(std::make_unique<Group>(nextGroup++, master->GetObjectGuid()));
    Group* group = groups.back().get();
    group->raid = raid;
    group->Add(master, subgroup);
    return group;
}
static Player* AddBot(Group* group, std::string const& key, uint8 subgroup)
{
    auto spec = playerbot::FindBotSpecialization(key);
    assert(spec);
    Player* bot = MakePlayer(nextBot++);
    bot->key = spec->key;
    bot->cls = spec->classId;
    group->Add(bot, subgroup);
    return bot;
}
void WorldSession::HandleGroupRaidConvertOpcode(WorldPacket&)
{ if (convertAllowed && player->group) player->group->raid = true; }
void WorldSession::HandleGroupInviteOpcode(WorldPacket& packet)
{
    if (!inviteAllowed) return;
    Player* bot = nullptr;
    for (auto const& entry : world) if (entry.second->name == packet.name) bot = entry.second;
    assert(bot);
    Group* group = player->group;
    if (!group)
    {
        groups.emplace_back(std::make_unique<Group>(0, player->GetObjectGuid()));
        group = groups.back().get();
        group->raid = false;
    }
    bot->invite = group;
    if (fillDuringInvite)
    {
        group->raid = true;
        while (!group->IsFull())
        {
            Player* filler = MakePlayer(nextBot++);
            assert(group->AddFirstFree(filler));
        }
    }
}
void WorldSession::HandleGroupAcceptOpcode(WorldPacket&)
{
    if (!acceptAllowed || !player->invite) return;
    Group* group = player->invite;
    auto* master = sObjectMgr.GetPlayer(group->leader);
    assert(master);
    if (!group->id)
    {
        group->id = nextGroup++;
        assert(group->AddFirstFree(master));
    }
    assert(group->AddFirstFree(player));
}
bool playerbot::ApplyBotSpecialization(Player* player, BotSpecialization const& spec, std::string& error)
{
    ++prepareCount;
    if (sRandomPlayerbotMgr.lockedSpecs.count(player->guid))
    { error = "fixture specialization locked"; return false; }
    if (!prepareAllowed) { error = "fixture prepare failed"; return false; }
    player->key = spec.key;
    if (changeGroupDuringPrepare)
    {
        auto request = state.ForBot(player->guid);
        auto* master = sObjectMgr.GetPlayer(Guid(request->master));
        master->group = nullptr;
    }
    return true;
}
void RandomManager::AddPlayerBot(uint32 guid, uint32, uint64 owner)
{
    auto request = playerbot::state.ForBot(guid);
    assert(request);
    auto const& task = playerbot::pending.at(request->master);
    started.push_back({task.spec, task.presetSize, task.fillSize});
    if (!submitAllowed) return;
    auto login = logins.Begin(guid, owner);
    assert(login);
    callbacks.push_back({login, task.spec, world.at(request->master)->level});
}
int RandomManager::FireOne()
{
    assert(!callbacks.empty());
    auto next = callbacks.front();
    callbacks.erase(callbacks.begin());
    if (!logins.Complete(next.request)) return 0;
    ++loadedCount;
    Player* bot = MakePlayer(next.request->guid);
    bot->level = next.level;
    bot->cls = playerbot::FindBotSpecialization(next.spec)->classId;
    sRandomPlayerbotMgr.lockedSpecs.insert(bot->guid);
    bots[bot->guid] = bot;
    int result = playerbot::FinishBotRecruitment(bot);
    if (result > 0) ++successCount;
    else bots.erase(bot->guid);
    return result;
}
static std::array<char const*, 25> const expected25 = {{
    "bear", "protpal", "hpal", "rdruid", "rsham",
    "arms", "combat", "fury", "enhance", "holy",
    "bear", "bm", "bm", "surv", "rsham",
    "destro", "destro", "destro", "destro", "elemental",
    "arcane", "fire", "shadow", "rsham", "holy"
}};
static std::array<char const*, 10> const expected10 = {{
    "bear", "combat", "bm", "rsham", "hpal",
    "frost", "destro", "elemental", "discipline", "protpal"
}};
static void Reset()
{
    playerbot::pending.clear();
    playerbot::recruitedGroups.clear();
    playerbot::state = playerbot::RecruitmentState{};
    sRandomPlayerbotMgr = RandomManager{};
    players.clear(); groups.clear(); world.clear(); messages.clear(); teamMessages.clear(); started.clear();
    simscenario::reserved.clear();
    commandAllowed = inviteAllowed = acceptAllowed = prepareAllowed = true;
    convertAllowed = permissionAllowed = true;
    changeGroupDuringPrepare = fillDuringInvite = false;
    prepareCount = loadedCount = successCount = 0;
    nextBot = 100; nextGroup = 1;
    submitAllowed = true; candidateIds.clear();
    sPlayerbotAIConfig.enabled = true;
}
static void RetryNow()
{
    playerbot::pending.at(1).retryAt = playerbot::Clock::now() - std::chrono::seconds(1);
    playerbot::UpdateBotRecruitment();
}
static void Drain()
{
    uint32 safety = 0;
    while (!sRandomPlayerbotMgr.callbacks.empty())
    { assert(++safety < 50); assert(sRandomPlayerbotMgr.FireOne() > 0); }
}
template<std::size_t N>
static void CheckRoster(Player* master, std::array<char const*, N> const& expected)
{
    Group* group = master->group;
    assert(group && group->raid && group->members.size() == N + 1);
    assert(group->GetMemberGroup(master->GetObjectGuid()) == N / 5);
    std::map<std::pair<uint8, std::string>, uint32> wanted, actual;
    for (std::size_t i = 0; i < N; ++i) ++wanted[{uint8(i / 5), expected[i]}];
    for (auto const& slot : group->members)
        if (slot.guid != master->GetObjectGuid())
        {
            auto* bot = world.at(slot.guid.value);
            ++actual[{slot.group, bot->key}];
        }
    assert(actual == wanted);
    for (uint8 subgroup = 0; subgroup < 8; ++subgroup) assert(group->Count(subgroup) <= 5);
}
static void AddComplete25(Group* group, std::array<uint8, 26> const& locations)
{
    for (std::size_t i = 0; i < expected25.size(); ++i) AddBot(group, expected25[i], locations[i + 1]);
}
static std::map<uint32, uint8> Placements(Group const* group)
{
    std::map<uint32, uint8> result;
    for (auto const& member : group->members) result.emplace(member.guid.value, member.group);
    return result;
}
static std::map<uint32, std::size_t> FillSeats(Group* group)
{
    std::vector<playerbot::FillMember> members;
    for (auto const& slot : group->GetMemberSlots()) members.push_back(playerbot::DescribeFillMember(world.at(slot.guid.value)));
    std::sort(members.begin(), members.end(), [](auto const& a, auto const& b)
        { return a.player->guid < b.player->guid; });
    auto seats = playerbot::PlanFillSeats(playerbot::raid25p, members);
    assert(!seats.empty());
    std::map<uint32, std::size_t> result;
    for (std::size_t seat = 0; seat < seats.size(); ++seat)
        if (seats[seat] >= 0) result[members[seats[seat]].player->guid] = seat;
    return result;
}
static uint32 cases = 0;
template<class F> static void Case(char const* name, F test)
{
    Reset();
    std::cout << "RUN " << name << '\n';
    test();
    ++cases;
}
int main()
{
    std::cout << std::unitbuf;
    Case("human inference reads actual class talents and role including assisted humans", []
    {
        assert(!playerbot::PlayerSpecialization(nullptr));
        for (auto const& profile : playerbot::fixtureProfiles::specs)
            for (bool assisted : {false, true})
            {
                auto* player = MakePlayer(nextBot++, true, 5);
                player->key = profile.key; player->cls = profile.classId; player->ai.real = assisted;
                auto member = playerbot::DescribeFillMember(player);
                assert(member.human && member.spec && std::string_view(member.spec->key) == profile.key);
                assert(member.role == profile.role && player->key == profile.key);
            }
        assert(!prepareCount && started.empty());
    });
    Case("human hunter consumes a hunter quota before existing and future bots", []
    {
        auto* master = Master(); master->key = "bm"; master->cls = 3;
        auto* group = MakeGroup(master, 7); AddBot(group, "bm", 6);
        auto humanSeat = FillSeats(group).at(master->guid);
        assert(humanSeat == 11 || humanSeat == 12);
        playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
        unsigned hunters = 0, recruitedHunters = 0;
        for (auto const& slot : group->GetMemberSlots()) hunters += world.at(slot.guid.value)->cls == 3;
        for (auto const& login : started) recruitedHunters += playerbot::FindBotSpecialization(login.spec)->classId == 3;
        assert(hunters == 3 && recruitedHunters == 1 && FillSeats(group).at(master->guid) == humanSeat);
    });
    Case("four human warlocks consume all four warlock quotas", []
    {
        auto* master = Master(); master->key = "destro"; master->cls = 9;
        auto* group = MakeGroup(master, 7);
        for (int i = 0; i < 3; ++i)
        {
            auto* player = MakePlayer(20 + i, true, 6 + i); player->key = "destro"; player->cls = 9;
            group->Add(player, uint8(i));
        }
        auto before = FillSeats(group);
        playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
        unsigned warlocks = 0;
        for (auto const& slot : group->GetMemberSlots()) warlocks += world.at(slot.guid.value)->cls == 9;
        for (auto const& login : started) assert(playerbot::FindBotSpecialization(login.spec)->classId != 9);
        assert(warlocks == 4 && successCount == 21);
        auto after = FillSeats(group);
        for (auto const& member : before) assert(after.at(member.first) == member.second);
    });
    Case("human healer keeps their exact quota when a same-profile bot already exists", []
    {
        auto* master = Master(); master->key = "hpal"; master->cls = 2; master->ai.real = true;
        auto* group = MakeGroup(master, 7); AddBot(group, "hpal", 6);
        assert(FillSeats(group).at(master->guid) == 2);
        playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
        assert(FillSeats(group).at(master->guid) == 2 && master->key == "hpal");
        unsigned healers = 0;
        for (auto const& slot : group->GetMemberSlots())
            healers += playerbot::DescribeFillMember(world.at(slot.guid.value)).role == playerbot::Healer;
        assert(healers == 7);
        std::string all; for (auto const& line : teamMessages) all += line;
        assert(all.find(master->name + "（真人/治疗）奶骑") != std::string::npos);
    });
    Case("fill25 counts the human leader and stops at exactly 25", []
    {
        auto* master = Master(); master->session.security = SEC_PLAYER;
        assert(playerbot::HandleRaidFillCommand(master, "补位25"));
        assert(playerbot::pending.at(1).fillSize == 25 && !playerbot::pending.at(1).presetSize);
        Drain();
        assert(master->group && master->group->GetMembersCount() == 25 && successCount == 24);
        for (uint8 subgroup = 0; subgroup < 5; ++subgroup) assert(master->group->Count(subgroup) == 5);
        for (uint8 subgroup = 5; subgroup < 8; ++subgroup) assert(master->group->Count(subgroup) == 0);
        assert(master->group->GetMemberGroup(master->GetObjectGuid()) < 5);
        assert(!teamMessages.empty() && teamMessages.front().find("25") != std::string::npos);
        for (auto const& login : started) assert(login.fillSize == 25 && !login.presetSize);
    });
    Case("repeat fill registers restored members and keeps always-online bots", []
    {
        auto* master = Master();
        playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
        auto* group = master->group;
        std::vector<Player*> bots;
        for (auto const& slot : group->members)
            if (auto* member = world.at(slot.guid.value); !member->human) bots.push_back(member);
        // Older builds restored these members without retaining recruitment ownership.
        playerbot::recruitedGroups.clear();
        for (auto* bot : bots)
        {
            sRandomPlayerbotMgr.events[bot->guid].erase("recruitedGroup");
            sRandomPlayerbotMgr.events[bot->guid]["add"] = 1;
            sRandomPlayerbotMgr.currentBots.push_back(bot->guid);
        }
        auto* permanent = bots.front();
        sRandomPlayerbotMgr.events[permanent->guid]["always"] = uint32(BotAlwaysOnline::ACTIVE);
        auto const submitted = started.size();
        playerbot::HandleRaidFillCommand(master, "补位25");
        assert(started.size() == submitted && playerbot::recruitedGroups.size() == 23);
        assert(!playerbot::recruitedGroups.count(permanent->guid));
        for (auto* bot : bots) group->RemoveMember(bot->GetObjectGuid(), 0);
        playerbot::UpdateBotRecruitment();
        assert(sRandomPlayerbotMgr.GetPlayerBot(permanent->guid) == permanent);
        assert(sRandomPlayerbotMgr.GetValue(permanent, "add") == 1);
        assert(sRandomPlayerbotMgr.currentBots == std::list<uint32>{permanent->guid});
        for (auto* bot : bots) if (bot != permanent)
        {
            assert(!sRandomPlayerbotMgr.GetPlayerBot(bot->guid));
            assert(!sRandomPlayerbotMgr.GetValue(bot, "add"));
            assert(!sRandomPlayerbotMgr.GetValue(bot, "recruitedGroup"));
        }
        assert(playerbot::recruitedGroups.empty() && world.at(master->guid) == master);
    });
    Case("restart restores successful recruitment and retires its acquired rotation slot", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "防战"); Drain();
        auto* bot = sRandomPlayerbotMgr.bots.begin()->second;
        auto* group = bot->group;
        assert(sRandomPlayerbotMgr.GetValue(bot, "recruitedGroup") == group->id);
        playerbot::recruitedGroups.clear();
        sRandomPlayerbotMgr.events[bot->guid]["add"] = 1;
        sRandomPlayerbotMgr.currentBots.push_back(bot->guid);
        playerbot::RestoreBotRecruitment(bot);
        playerbot::UpdateBotRecruitment();
        assert(sRandomPlayerbotMgr.GetPlayerBot(bot->guid) == bot);
        group->RemoveMember(bot->GetObjectGuid(), 0);
        playerbot::UpdateBotRecruitment();
        assert(!sRandomPlayerbotMgr.GetPlayerBot(bot->guid) && !bot->ai.master);
        assert(!sRandomPlayerbotMgr.GetValue(bot, "add"));
        assert(sRandomPlayerbotMgr.currentBots.empty());
        assert(!sRandomPlayerbotMgr.GetValue(bot, "recruitedGroup"));
        playerbot::RestoreBotRecruitment(bot);
        assert(playerbot::recruitedGroups.empty());
    });
    Case("recruitment recovery waits for original group dungeon exit and teleport", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "防战"); Drain();
        auto* bot = sRandomPlayerbotMgr.bots.begin()->second;
        auto* original = bot->group;
        bot->originalGroup = original; bot->group = nullptr;
        playerbot::UpdateBotRecruitment();
        assert(sRandomPlayerbotMgr.GetPlayerBot(bot->guid) == bot);
        bot->originalGroup = nullptr; bot->dungeonExit = true;
        playerbot::UpdateBotRecruitment();
        assert(sRandomPlayerbotMgr.GetPlayerBot(bot->guid) == bot);
        bot->dungeonExit = false; bot->teleport = true;
        playerbot::UpdateBotRecruitment();
        assert(sRandomPlayerbotMgr.GetPlayerBot(bot->guid) == bot);
        bot->teleport = false; bot->session.loggingOut = true;
        playerbot::UpdateBotRecruitment();
        assert(sRandomPlayerbotMgr.GetPlayerBot(bot->guid) == bot);
        bot->session.loggingOut = false;
        playerbot::UpdateBotRecruitment();
        assert(!sRandomPlayerbotMgr.GetPlayerBot(bot->guid));
    });
    Case("restoring unmarked bots real players or permanent bots never claims them", []
    {
        auto* master = Master(); auto* group = MakeGroup(master);
        auto* ordinary = AddBot(group, "bear", 0);
        auto* permanent = AddBot(group, "protpal", 0);
        auto* accountBot = AddBot(group, "hpal", 0); accountBot->session.account = 1;
        sRandomPlayerbotMgr.events[master->guid]["recruitedGroup"] = group->id;
        sRandomPlayerbotMgr.events[permanent->guid]["recruitedGroup"] = group->id;
        sRandomPlayerbotMgr.events[permanent->guid]["always"] = uint32(BotAlwaysOnline::ACTIVE);
        sRandomPlayerbotMgr.events[accountBot->guid]["recruitedGroup"] = group->id;
        for (auto* player : {master, ordinary, permanent, accountBot})
            playerbot::RestoreBotRecruitment(player);
        assert(playerbot::recruitedGroups.empty());
    });
    Case("offline recruitment keeps persistent ownership and later permanent promotion is honored", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "防战"); Drain();
        auto* bot = sRandomPlayerbotMgr.bots.begin()->second;
        auto* group = bot->group;
        sRandomPlayerbotMgr.bots.erase(bot->guid);
        playerbot::UpdateBotRecruitment();
        assert(playerbot::recruitedGroups.empty());
        assert(sRandomPlayerbotMgr.GetValue(bot, "recruitedGroup") == group->id);
        sRandomPlayerbotMgr.bots[bot->guid] = bot;
        playerbot::RestoreBotRecruitment(bot);
        sRandomPlayerbotMgr.events[bot->guid]["always"] = uint32(BotAlwaysOnline::ACTIVE);
        sRandomPlayerbotMgr.events[bot->guid]["add"] = 1;
        group->RemoveMember(bot->GetObjectGuid(), 0);
        playerbot::UpdateBotRecruitment();
        assert(sRandomPlayerbotMgr.GetPlayerBot(bot->guid) == bot);
        assert(sRandomPlayerbotMgr.GetValue(bot, "add") == 1);
        assert(!sRandomPlayerbotMgr.GetValue(bot, "recruitedGroup"));
    });
    Case("five distributed humans remain members and require only 20 bots", []
    {
        auto* master = Master(); auto* group = MakeGroup(master, 7);
        std::vector<uint32> humans{master->guid};
        for (uint8 i = 0; i < 4; ++i)
        {
            auto* player = MakePlayer(20 + i, true, 5 + i);
            group->Add(player, i + 1); humans.push_back(player->guid);
        }
        playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
        assert(group->GetMembersCount() == 25 && successCount == 20);
        for (uint32 guid : humans) assert(world.at(guid)->group == group && world.at(guid)->human);
        std::size_t reports = 0;
        for (auto const& line : teamMessages) for (uint32 guid : humans)
            if (line.find(world.at(guid)->name + "（真人/输出）") != std::string::npos) ++reports;
        assert(reports == 5);
    });
    Case("fill accepts 1 through 25 humans with varying existing bots and roles", []
    {
        for (std::size_t humanCount = 1; humanCount <= 25; ++humanCount)
            for (std::size_t rotation : {0u, 7u, 16u})
            {
                Reset();
                auto* master = Master(); master->session.security = SEC_PLAYER;
                auto* group = MakeGroup(master, 7);
                std::map<uint32, std::pair<bool, std::string>> original;
                auto profile = [&](Player* player, std::size_t index)
                {
                    auto spec = playerbot::FindBotSpecialization(expected25[(index + rotation) % 25]);
                    player->key = spec->key; player->cls = spec->classId;
                    original[player->guid] = {player->human, player->key};
                };
                profile(master, 0);
                for (std::size_t i = 1; i < humanCount; ++i)
                {
                    auto* player = MakePlayer(uint32(10 + i), true, uint32(5 + i));
                    profile(player, i); assert(group->AddFirstFree(player));
                }
                std::size_t const existingBots = (25 - humanCount) / 2;
                for (std::size_t i = 0; i < existingBots; ++i)
                {
                    auto* player = AddBot(group, expected25[(humanCount + i + rotation) % 25],
                        uint8((humanCount + i) / 5));
                    original[player->guid] = {false, player->key};
                }
                std::size_t const missing = 25 - humanCount - existingBots;
                playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
                assert(group->GetMembersCount() == 25 && successCount == missing && prepareCount == missing);
                assert(playerbot::pending.empty() && !teamMessages.empty());
                for (auto const& member : original)
                {
                    auto* player = world.at(member.first);
                    assert(player->group == group && player->human == member.second.first && player->key == member.second.second);
                }
                for (uint8 subgroup = 0; subgroup < 5; ++subgroup) assert(group->Count(subgroup) == 5);
                for (uint8 subgroup = 5; subgroup < 8; ++subgroup) assert(group->Count(subgroup) == 0);
            }
    });
    Case("repeat fill is bounded, full roster is stable, fill10 remains unavailable", []
    {
        auto* master = Master();
        assert(!playerbot::HandleRaidFillCommand(master, "补位10"));
        assert(!playerbot::HandleRaidFillCommand(master, "请补位25"));
        assert(!playerbot::HandleRaidFillCommand(master, "补位250"));
        assert(playerbot::HandleRaidFillCommand(master, "  .补位25 \t"));
        playerbot::HandleRaidFillCommand(master, "!补位25"); assert(started.size() == 1);
        Drain(); auto placements = Placements(master->group);
        playerbot::HandleRaidFillCommand(master, "补位25");
        assert(started.size() == 24 && Placements(master->group) == placements);
    });
    Case("fill preserves supported special profiles and prefers bot fixed duties", []
    {
        auto* master = Master(); master->key = "frost"; master->cls = 8;
        auto* group = MakeGroup(master, 7); auto* mage = AddBot(group, "arcane", 6);
        playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
        std::vector<playerbot::FillMember> members;
        for (auto const& slot : group->GetMemberSlots())
        {
            auto* player = world.at(slot.guid.value);
            auto spec = playerbot::GearSpecialization(player);
            members.push_back({player, spec, spec ? spec->role : playerbot::Damage, player->human});
        }
        auto seats = playerbot::PlanFillSeats(playerbot::raid25p, members);
        assert(members[seats[20]].player == mage);
        assert(members[seats[10]].player->cls == 11);
        for (int seat : {11, 12, 13}) assert(members[seats[seat]].player->cls == 3);
        for (int seat : {15, 16}) assert(members[seats[seat]].player->cls == 9);
    });
    Case("human tank and healer are classified without changing their profiles", []
    {
        auto* master = Master(); master->key = "hpal"; master->cls = 2;
        auto* group = MakeGroup(master, 6);
        auto* tank = MakePlayer(22, true, 6); tank->key = "prot"; group->Add(tank, 4);
        playerbot::HandleRaidFillCommand(master, "补位25"); Drain();
        assert(successCount == 23 && master->key == "hpal" && tank->key == "prot");
        std::string all; for (auto const& line : teamMessages) all += line;
        assert(all.find(master->name + "（真人/治疗）") != std::string::npos);
        assert(all.find(tank->name + "（真人/坦克）") != std::string::npos);
    });
    Case("full all-human supported roster matches constrained duties", []
    {
        auto* master = Master(); auto* group = MakeGroup(master, 0);
        master->key = expected25[0]; master->cls = 1;
        for (std::size_t i = 1; i < expected25.size(); ++i)
        {
            auto* player = MakePlayer(nextBot++, true, 5);
            player->key = expected25[i]; player->cls = playerbot::FindBotSpecialization(player->key)->classId;
            group->Add(player, uint8(i / 5));
        }
        playerbot::HandleRaidFillCommand(master, "补位25");
        assert(started.empty() && !teamMessages.empty());
    });
    Case("full incompatible roster reports the actual role gaps", []
    {
        auto* master = Master(); auto* group = MakeGroup(master, 0);
        for (int i = 0; i < 24; ++i) assert(group->AddFirstFree(MakePlayer(nextBot++, true, 5)));
        playerbot::HandleRaidFillCommand(master, "补位25");
        assert(started.empty() && teamMessages.empty() && group->GetMembersCount() == 25);
        assert(messages.back().find("治疗7/0") != std::string::npos);
        assert(messages.back().find("熊坦1/0") != std::string::npos);
    });
    Case("fill rejects excessive size, offline members, nonleader and permission denial", []
    {
        for (int reason = 0; reason < 4; ++reason)
        {
            Reset(); auto* master = Master(); auto* group = MakeGroup(master, 0);
            if (reason == 0) for (int i = 0; i < 25; ++i) assert(group->AddFirstFree(MakePlayer(nextBot++)));
            if (reason == 1) AddBot(group, "frost", 0)->hasSession = false;
            if (reason == 2) group->leader = ObjectGuid(HIGHGUID_PLAYER, 20);
            if (reason == 3) commandAllowed = false;
            playerbot::HandleRaidFillCommand(master, "补位25");
            assert(started.empty() && teamMessages.empty());
        }
    });
    Case("fill retains online dead, fighting and teleporting existing members", []
    {
        for (int state = 0; state < 3; ++state)
        {
            Reset(); auto* master = Master(); auto* group = MakeGroup(master, 0);
            auto* member = AddBot(group, "frost", 0);
            if (state == 0) member->alive = false;
            if (state == 1) member->combat = true;
            if (state == 2) member->teleport = true;
            playerbot::HandleRaidFillCommand(master, "补位25");
            assert(started.size() == 1 && group->GetMembersCount() == 2);
            assert(member->group == group && member->key == "frost" && !prepareCount);
        }
    });
    Case("fill cancellation and roster mutation fence late async login", []
    {
        for (bool cancel : {false, true})
        {
            Reset(); auto* master = Master(); auto* group = MakeGroup(master);
            playerbot::HandleRaidFillCommand(master, "补位25");
            if (cancel) playerbot::RecruitBot(master, "取消");
            else group->Add(MakePlayer(20, true, 6), 0);
            assert(sRandomPlayerbotMgr.FireOne() <= 0 && !prepareCount && !successCount);
            assert(playerbot::pending.empty());
        }
    });
    Case("25p production roster equals requested five parties", []
    {
        for (std::size_t i = 0; i < expected25.size(); ++i)
            assert(std::string_view(playerbot::raid25p[i]) == expected25[i]);
        for (std::size_t i = 0; i < expected10.size(); ++i)
            assert(std::string_view(playerbot::raid10p[i]) == expected10[i]);
    });
    Case("25 async logins preserve mode, exact roster, human sixth party", []
    {
        auto* master = Master();
        playerbot::RecruitBot(master, "25p");
        assert(playerbot::pending.at(1).presetSize == 25 && started.size() == 1);
        assert(playerbot::RecruitBot(master, "状态").find("25p") != std::string::npos);
        Drain();
        assert(successCount == 25 && prepareCount == 25 && started.size() == 25);
        for (auto const& entry : started) assert(entry.presetSize == 25);
        for (std::size_t i = 0; i < expected25.size(); ++i) assert(started[i].spec == expected25[i]);
        assert(playerbot::pending.empty() && playerbot::state.ForMaster(1) == nullptr);
        CheckRoster(master, expected25);
        for (auto const& entry : sRandomPlayerbotMgr.bots)
            assert(entry.second->ai.master == master && entry.second->ai.resets == 1);
    });
    Case("10p async regression, human third party", []
    {
        auto* master = Master();
        playerbot::RecruitBot(master, "10p");
        assert(playerbot::RecruitBot(master, "状态").find("10p") != std::string::npos);
        Drain();
        assert(successCount == 10 && started.size() == 10);
        for (auto const& entry : started) assert(entry.presetSize == 10);
        CheckRoster(master, expected10);
    });
    Case("repeat complete roster preserves all duplicate identities and starts no login", []
    {
        auto* master = Master();
        auto* group = MakeGroup(master);
        std::array<uint8, 26> locations{};
        for (std::size_t i = 0; i < 25; ++i) locations[i + 1] = i / 5;
        AddComplete25(group, locations);
        auto before = Placements(group);
        assert(playerbot::RecruitBot(master, "25p").find("已就绪") != std::string::npos);
        assert(playerbot::RecruitBot(master, "25p").find("已就绪") != std::string::npos);
        assert(started.empty() && Placements(group) == before);
        CheckRoster(master, expected25);
    });
    Case("partial duplicate-heavy roster fills only missing quota", []
    {
        auto* master = Master();
        auto* group = MakeGroup(master);
        uint32 existing = 0;
        for (std::size_t i = 0; i < 25; ++i)
            if (i % 4 != 0) { AddBot(group, expected25[i], i / 5); ++existing; }
        playerbot::RecruitBot(master, "25p");
        Drain();
        assert(successCount == 25 - existing);
        CheckRoster(master, expected25);
    });
    Case("five full parties rotate through spare slot without overfill", []
    {
        auto* master = Master();
        auto* group = MakeGroup(master);
        std::array<uint8, 26> locations{};
        for (std::size_t i = 0; i < 25; ++i) locations[i + 1] = (i / 5 + 1) % 5;
        AddComplete25(group, locations);
        assert(playerbot::RecruitBot(master, "25p").find("已就绪") != std::string::npos);
        assert(group->staged > 0 && group->moves > 25);
        CheckRoster(master, expected25);
    });
    Case("initial human destination is full of bots", []
    {
        auto* master = Master();
        auto* group = MakeGroup(master, 0);
        std::array<uint8, 26> locations{};
        for (std::size_t i = 0; i < 25; ++i) locations[i + 1] = i / 5 + 1;
        AddComplete25(group, locations);
        assert(group->Count(5) == 5);
        playerbot::RecruitBot(master, "25p");
        CheckRoster(master, expected25);
    });
    Case("500 deterministic random legal subgroup distributions", []
    {
        std::mt19937 random(250010);
        for (uint32 run = 0; run < 500; ++run)
        {
            Reset();
            std::array<uint8, 40> slots{};
            for (std::size_t i = 0; i < slots.size(); ++i) slots[i] = i / 5;
            std::shuffle(slots.begin(), slots.end(), random);
            std::array<uint8, 26> locations{};
            std::copy_n(slots.begin(), locations.size(), locations.begin());
            auto* master = Master();
            auto* group = MakeGroup(master, locations[0]);
            AddComplete25(group, locations);
            assert(playerbot::RecruitBot(master, "25p").find("已就绪") != std::string::npos);
            CheckRoster(master, expected25);
        }
    });
    Case("every repeated specialization rejects one excess without roster mutation", []
    {
        for (std::string const key : {"rsham", "holy", "bm", "destro"})
        {
            Reset();
            auto* master = Master();
            auto* group = MakeGroup(master);
            std::array<uint8, 26> locations{};
            for (std::size_t i = 0; i < 25; ++i) locations[i + 1] = i / 5;
            AddComplete25(group, locations);
            AddBot(group, key, 6);
            auto before = Placements(group);
            assert(playerbot::RecruitBot(master, "25p").find("超额") != std::string::npos);
            assert(started.empty() && Placements(group) == before);
        }
    });
    Case("unlisted specialization rejects before conversion or movement", []
    {
        auto* master = Master(); auto* group = MakeGroup(master, 0, false);
        AddBot(group, "frost", 0);
        assert(playerbot::RecruitBot(master, "25p").find("不在") != std::string::npos);
        assert(!group->raid && !group->moves && started.empty());
    });
    Case("invalid existing member readiness, human, level and account", []
    {
        for (int invalid = 0; invalid < 12; ++invalid)
        {
            Reset(); auto* master = Master(); auto* group = MakeGroup(master);
            auto* bot = AddBot(group, "rsham", 0);
            switch (invalid)
            {
                case 0: bot->inWorld = false; break;
                case 1: bot->alive = false; break;
                case 2: bot->combat = true; break;
                case 3: bot->teleport = true; break;
                case 4: bot->human = true; break;
                case 5: bot->ai.real = true; break;
                case 6: bot->level = 69; break;
                case 7: bot->session.account = 7; break;
                case 8: bot->hasSession = false; break;
                case 9: bot->battleground = true; break;
                case 10: bot->taxi = true; break;
                case 11: bot->key = "unknown"; break;
            }
            assert(playerbot::RecruitBot(master, "25p").find("要求") != std::string::npos);
            assert(started.empty() && group->moves == 0);
        }
    });
    Case("GM gates both presets; normal single specialization still works", []
    {
        auto* master = Master(); master->session.security = SEC_PLAYER;
        assert(playerbot::RecruitBot(master, "10p").find("GM") != std::string::npos);
        assert(playerbot::RecruitBot(master, "25p").find("GM") != std::string::npos);
        assert(started.empty());
        playerbot::RecruitBot(master, "防战");
        assert(started.size() == 1 && started.front().presetSize == 0);
        Drain(); assert(successCount == 1 && master->group->GetMembersCount() == 2);
    });
    Case("permission, human leader and readiness gates precede reservation", []
    {
        for (int invalid = 0; invalid < 6; ++invalid)
        {
            Reset(); auto* master = Master();
            switch (invalid)
            {
                case 0: commandAllowed = false; break;
                case 1: master->combat = true; break;
                case 2: master->alive = false; break;
                case 3: master->teleport = true; break;
                case 4: MakeGroup(master)->leader = ObjectGuid(0, 777); break;
                case 5: master->human = false; break;
            }
            playerbot::RecruitBot(master, "25p");
            assert(playerbot::pending.empty() && started.empty());
        }
    });
    Case("pending mode cannot be replaced by other preset or single recruit", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "25p");
        auto request = playerbot::state.ForMaster(1);
        assert(playerbot::RecruitBot(master, "10p").find("已有") != std::string::npos);
        assert(playerbot::RecruitBot(master, "防战").find("已有") != std::string::npos);
        assert(started.size() == 1 && playerbot::state.ForMaster(1) == request);
        assert(playerbot::pending.at(1).presetSize == 25);
    });
    Case("cancel fences late callback and allows a new mode with unique owner", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "25p");
        auto old = playerbot::state.ForMaster(1);
        assert(playerbot::RecruitBot(master, "取消").find("已取消") != std::string::npos);
        assert(!playerbot::IsBotRecruitmentReserved(old->bot));
        assert(sRandomPlayerbotMgr.HasPendingBotLogin(old->bot));
        playerbot::RecruitBot(master, "10p");
        auto fresh = playerbot::state.ForMaster(1);
        assert(fresh && fresh->owner != old->owner);
        assert(sRandomPlayerbotMgr.FireOne() == 0 && loadedCount == 0);
        assert(playerbot::state.ForMaster(1) == fresh && playerbot::pending.at(1).presetSize == 10);
        Drain(); CheckRoster(master, expected10);
    });
    Case("cancel after partial progress retains bots and stops chaining", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "25p");
        for (int i = 0; i < 6; ++i) assert(sRandomPlayerbotMgr.FireOne() == 1);
        assert(master->group->GetMembersCount() == 7);
        playerbot::RecruitBot(master, "取消");
        assert(sRandomPlayerbotMgr.FireOne() == 0);
        assert(master->group->GetMembersCount() == 7 && successCount == 6);
        assert(playerbot::pending.empty() && sRandomPlayerbotMgr.callbacks.empty());
        playerbot::RecruitBot(master, "25p"); Drain(); CheckRoster(master, expected25);
    });
    Case("timeout fences late login and waits for its SQL before replacing candidate", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "25p");
        playerbot::pending.at(1).deadline = playerbot::Clock::now() - std::chrono::seconds(1);
        playerbot::UpdateBotRecruitment();
        assert(playerbot::pending.at(1).retrying && started.size() == 1);
        RetryNow(); RetryNow();
        assert(started.size() == 1 && sRandomPlayerbotMgr.callbacks.size() == 1);
        assert(sRandomPlayerbotMgr.FireOne() == 0 && !loadedCount);
        RetryNow();
        assert(playerbot::pending.at(1).attempts == 2 && started.size() == 2);
        Drain(); CheckRoster(master, expected25);
    });
    Case("single recruitment retries a different candidate after backoff", []
    {
        auto* master = Master(); candidateIds = {100, 101};
        playerbot::RecruitBot(master, "防战");
        auto old = playerbot::state.ForMaster(1);
        assert(old->bot == 100);
        inviteAllowed = false;
        assert(sRandomPlayerbotMgr.FireOne() < 0);
        assert(playerbot::pending.at(1).retrying && started.size() == 1);
        playerbot::UpdateBotRecruitment();
        assert(started.size() == 1);
        assert(playerbot::RecruitBot(master, "状态").find("重试") != std::string::npos);
        assert(playerbot::RecruitBot(master, "防战").find("已有") != std::string::npos);
        inviteAllowed = true; RetryNow();
        auto fresh = playerbot::state.ForMaster(1);
        assert(fresh->bot == 101 && fresh->owner != old->owner);
        assert(playerbot::pending.at(1).attemptedBots == std::vector<uint32>({100, 101}));
        assert(sRandomPlayerbotMgr.FireOne() == 1 && playerbot::pending.empty());
        assert(master->group && master->group->GetMembersCount() == 2);
    });
    Case("four failed submissions terminate without unbounded retries", []
    {
        auto* master = Master(); submitAllowed = false;
        playerbot::RecruitBot(master, "防战");
        assert(playerbot::pending.at(1).retrying && started.size() == 1);
        for (int i = 0; i < 3; ++i) RetryNow();
        assert(playerbot::pending.empty() && started.size() == 4);
        playerbot::UpdateBotRecruitment();
        assert(started.size() == 4 && sRandomPlayerbotMgr.callbacks.empty());
    });
    Case("exhausted candidate pool reports failure and releases command", []
    {
        auto* master = Master(); candidateIds = {100};
        playerbot::RecruitBot(master, "防战"); inviteAllowed = false;
        assert(sRandomPlayerbotMgr.FireOne() < 0);
        RetryNow();
        assert(playerbot::pending.empty() && !playerbot::state.ForMaster(1));
        assert(started.size() == 1 && messages.back().find("没有") != std::string::npos);
    });
    Case("login failure without a loaded player retries from world update", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "防战");
        assert(sRandomPlayerbotMgr.logins.Complete(sRandomPlayerbotMgr.callbacks.front().request));
        sRandomPlayerbotMgr.callbacks.clear();
        playerbot::UpdateBotRecruitment();
        assert(playerbot::pending.at(1).retrying);
        RetryNow(); assert(sRandomPlayerbotMgr.FireOne() == 1 && playerbot::pending.empty());
    });
    Case("cancel during retry wait prevents new submissions", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "防战");
        playerbot::pending.at(1).deadline = playerbot::Clock::now() - std::chrono::seconds(1);
        playerbot::UpdateBotRecruitment();
        assert(playerbot::pending.at(1).retrying);
        playerbot::RecruitBot(master, "取消");
        assert(sRandomPlayerbotMgr.FireOne() == 0);
        playerbot::UpdateBotRecruitment();
        assert(playerbot::pending.empty() && started.size() == 1 && !loadedCount);
    });
    Case("party change during retry wait stops automatically", []
    {
        auto* master = Master(); submitAllowed = false;
        playerbot::RecruitBot(master, "防战"); master->combat = true;
        RetryNow();
        assert(playerbot::pending.empty() && started.size() == 1);
    });
    Case("fill continues after a failed middle candidate without replacing joined bots", []
    {
        auto* master = Master(); master->key = "bm"; master->cls = 3;
        playerbot::HandleRaidFillCommand(master, "补位25");
        for (int i = 0; i < 6; ++i) assert(sRandomPlayerbotMgr.FireOne() == 1);
        auto joined = master->group->GetMemberSlots();
        inviteAllowed = false; assert(sRandomPlayerbotMgr.FireOne() < 0);
        assert(master->group->GetMembersCount() == 7 && playerbot::pending.at(1).fillSize == 25);
        inviteAllowed = true; RetryNow(); Drain();
        assert(master->group->GetMembersCount() == 25 && playerbot::pending.empty());
        for (auto const& slot : joined) assert(world.at(slot.guid.value)->group == master->group);
    });
    Case("logout cancellation uses same fence", []
    {
        auto* master = Master(); playerbot::RecruitBot(master, "25p");
        playerbot::CancelBotRecruitmentForMaster(1, master);
        assert(playerbot::pending.empty() && sRandomPlayerbotMgr.FireOne() == 0);
    });
    Case("roster membership mutation during SQL fails before preparation", []
    {
        auto* master = Master(); auto* group = MakeGroup(master);
        playerbot::RecruitBot(master, "25p");
        AddBot(group, "protpal", 0);
        assert(sRandomPlayerbotMgr.FireOne() < 0 && !prepareCount && !successCount);
        assert(playerbot::pending.empty() && started.size() == 1);
    });
    Case("security loss or group replacement during SQL stops chain", []
    {
        for (int changed = 0; changed < 3; ++changed)
        {
            Reset(); auto* master = Master(); playerbot::RecruitBot(master, "25p");
            if (changed == 0) master->session.security = SEC_PLAYER;
            if (changed == 1) MakeGroup(master);
            if (changed == 2) master->hasSession = false;
            assert(sRandomPlayerbotMgr.FireOne() < 0 && !prepareCount && !successCount);
            assert(playerbot::pending.empty() && started.size() == 1);
        }
    });
    Case("specialization initialization failure still completes recruitment", []
    {
        auto* master = Master();
        playerbot::RecruitBot(master, "防战");
        prepareAllowed = false;
        assert(sRandomPlayerbotMgr.FireOne() == 1 && successCount == 1 && prepareCount == 1);
        assert(playerbot::pending.empty() && started.size() == 1);
        assert(master->group && master->group->GetMembersCount() == 2);
    });
    Case("invite and accept failures retry while security refusal stops", []
    {
        for (int failure = 1; failure < 4; ++failure)
        {
            Reset(); auto* master = Master(); playerbot::RecruitBot(master, "25p");
            if (failure == 1) permissionAllowed = false;
            if (failure == 2) inviteAllowed = false;
            if (failure == 3) acceptAllowed = false;
            assert(sRandomPlayerbotMgr.FireOne() < 0 && !successCount && !master->group);
            assert(started.size() == 1);
            if (failure == 1) assert(playerbot::pending.empty());
            else
            {
                assert(playerbot::pending.at(1).retrying);
                prepareAllowed = inviteAllowed = acceptAllowed = true;
                RetryNow(); Drain(); CheckRoster(master, expected25);
            }
        }
    });
    Case("candidate quarantine or simulation reservation fails before preparation", []
    {
        for (int failure = 0; failure < 2; ++failure)
        {
            Reset(); auto* master = Master(); playerbot::RecruitBot(master, "25p");
            uint32 bot = playerbot::state.ForMaster(1)->bot;
            if (failure == 0) sRandomPlayerbotMgr.quarantine.insert(bot);
            else simscenario::reserved.insert(bot);
            assert(sRandomPlayerbotMgr.FireOne() < 0 && !prepareCount && !successCount);
            assert(playerbot::pending.at(1).retrying);
            RetryNow(); Drain(); CheckRoster(master, expected25);
        }
    });
    Case("post-prepare group mutation is rechecked", []
    {
        auto* master = Master(); MakeGroup(master); playerbot::RecruitBot(master, "25p");
        changeGroupDuringPrepare = true;
        assert(sRandomPlayerbotMgr.FireOne() < 0 && prepareCount == 1 && !successCount);
        assert(playerbot::pending.empty() && started.size() == 1);
    });
    Case("normal full party stops before login; preset converts and continues", []
    {
        auto* master = Master(); auto* group = MakeGroup(master, 0, false);
        for (int i = 0; i < 4; ++i) AddBot(group, expected25[i], 0);
        assert(playerbot::RecruitBot(master, "防战").find("已满") != std::string::npos);
        assert(started.empty());
        playerbot::RecruitBot(master, "25p");
        assert(group->raid && started.size() == 1);
        Drain(); CheckRoster(master, expected25);
    });
    Case("native conversion and subgroup movement rejection are reported", []
    {
        auto* master = Master(); auto* group = MakeGroup(master, 0, false);
        convertAllowed = false;
        assert(playerbot::RecruitBot(master, "25p").find("拒绝") != std::string::npos);
        assert(started.empty());
        group->raid = true; group->rejectMoves = true;
        assert(playerbot::RecruitBot(master, "25p").find("未完成") != std::string::npos);
        assert(started.empty());
    });
    Case("full raid during invite fails without acceptance or chaining", []
    {
        auto* master = Master(); MakeGroup(master); playerbot::RecruitBot(master, "25p");
        fillDuringInvite = true;
        assert(sRandomPlayerbotMgr.FireOne() < 0 && !successCount);
        assert(master->group->GetMembersCount() == 40 && playerbot::pending.empty());
        assert(started.size() == 1);
    });
    Case("idle status, cancel, help and whitespace parsing", []
    {
        auto* master = Master();
        assert(playerbot::RecruitBot(master, "状态").find("没有") != std::string::npos);
        assert(playerbot::RecruitBot(master, "取消").find("没有") != std::string::npos);
        assert(playerbot::RecruitBot(master, "").find("25p") != std::string::npos);
        assert(playerbot::RecruitBot(master, "bad").find("未知") != std::string::npos);
        playerbot::RecruitBot(master, " \t25p\r\n");
        assert(playerbot::pending.at(1).presetSize == 25);
    });
    std::cout << "PASS " << cases << " recruitment cases (including 500 random rosters)\n";
}
