#include <algorithm>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>
#include <cstdlib>

using uint32 = uint32_t;
using SkillType = uint32;
enum { SKILL_NONE, SKILL_SKINNING, SKILL_MINING, SKILL_HERBALISM, SKILL_FISHING };
enum { CORPSE, GAMEOBJECT_TYPE_CHEST, GAMEOBJECT_FLAGS, GO_FLAG_LOCKED, GO_STATE_ACTIVE, GO_READY };
enum { CMSG_LOOT_RELEASE };
namespace BotState { enum { BOT_STATE_NON_COMBAT }; }
constexpr float INTERACTION_DISTANCE = 5.0f;
struct Config { float lootDistance = 20, contactDistance = 1, sightDistance = 60; } sPlayerbotAIConfig;

struct ObjectGuid
{
    int id = 0;
    bool IsCreature() const { return id > 0; }
    bool IsGameObject() const { return id < 0; }
    int GetEntry() const { return std::abs(id); }
    uint64_t GetRawValue() const { return uint64_t(id); }
    operator int() const { return id; }
    bool operator==(ObjectGuid other) const { return id == other.id; }
    bool operator!=(ObjectGuid other) const { return id != other.id; }
    bool operator<(ObjectGuid other) const { return id < other.id; }
};
struct WorldObject { ObjectGuid guid; float x = 0; bool los = true; };
struct WorldPosition { WorldObject* object; explicit WorldPosition(WorldObject* o) : object(o) {} };
struct WorldLocation { uint32 mapid = 0; float coord_x = 0, coord_y = 0, coord_z = 0; };
struct GuidPosition
{
    float center = 0;
    explicit operator bool() const { return false; }
    float distance(WorldPosition position) const { return std::abs(position.object->x - center); }
};
struct Player;
struct PlayerbotAI;
struct AiObjectContext;
struct LootObjectStack;
struct NativeLoot { bool allowed = true; bool CanLoot(Player*) { return allowed; } };
struct Creature : WorldObject { NativeLoot nativeLoot; NativeLoot* m_loot = &nativeLoot; };
struct GameObject : WorldObject
{
    struct Info { uint32 type = 0; uint32 GetLootId() const { return 0; } } info;
    Info* GetGOInfo() { return &info; }
    bool HasFlag(int, int) { return false; }
    bool ActivateToQuest(Player*) { return true; }
    int GetLootState() { return GO_READY; }
    bool IsInUse() { return false; }
    int GetGoState() { return GO_READY; }
};
struct WorldPacket
{
    ObjectGuid guid;
    WorldPacket(int, int) {}
    WorldPacket& operator<<(ObjectGuid g) { guid = g; return *this; }
};
struct Session
{
    int releases = 0;
    void HandleLootReleaseOpcode(WorldPacket&) { ++releases; }
};
struct Unit : WorldObject
{
    bool IsPlayer() { return true; }
    bool IsTaxiFlying() { return false; }
    int GetGUIDLow() { return guid.id; }
    ObjectGuid GetObjectGuid() { return guid; }
};
struct Player : Unit
{
    PlayerbotAI* ai = nullptr;
    bool combat = false, alive = true;
    Session session;
    PlayerbotAI* GetPlayerbotAI() { return ai; }
    bool IsInCombat() { return combat; }
    bool IsAlive() { return alive; }
    float GetDistance(WorldObject* object) { return std::abs(x - object->x); }
    bool HasItemCount(uint32, uint32) { return true; }
    uint32 GetSkillValue(uint32) { return 300; }
    Session* GetSession() { return &session; }
    bool IsFreeFlying() { return false; }
    bool IsFlying() { return false; }
    bool IsSwimming() { return false; }
    uint32 GetMapId() { return 0; }
};
struct LootObject
{
    ObjectGuid guid;
    uint32 skillId = SKILL_NONE, reqSkillValue = 0, reqItem = 0;
    LootObject() = default;
    LootObject(Player*, ObjectGuid g) : guid(g) {}
    bool IsEmpty() { return !guid; }
    WorldObject* GetWorldObject(Player*);
    bool IsLootPossible(Player*);
};
struct LootTarget
{
    ObjectGuid guid;
    bool operator<(LootTarget other) const { return guid < other.guid; }
};
struct LootTargetList : std::set<LootTarget> { void shrink(time_t) {} };
struct LootObjectStack
{
    Player* bot;
    LootTargetList availableLoot;
    int deferred = 0;
    explicit LootObjectStack(Player* p) : bot(p) {}
    void Defer(ObjectGuid guid) { ++deferred; availableLoot.erase(LootTarget{guid}); }
    bool CanLoot(float maxDistance);
    LootObject GetLoot(float maxDistance = 0);
    std::vector<LootObject> OrderByDistance(float maxDistance = 0);
};
struct Formation
{
    WorldLocation GetLocation() { return {}; }
    static bool IsNullLocation(WorldLocation) { return false; }
    float GetAngle() { return 0; }
    float GetOffset() { return 0; }
};
struct AiObjectContext
{
    Player* bot = nullptr;
    LootObject target;
    LootObjectStack* stack = nullptr;
    float range = 0;
    GuidPosition center;
    Unit followTarget;
    Formation formation;
    bool shouldLoot = true;
    template<class T> T Read(std::string const& name);
    template<class T> struct Value
    {
        AiObjectContext* context; std::string name;
        T Get() { return context->Read<T>(name); }
        void Set(T value) { if constexpr(std::is_same_v<T, LootObject>) context->target = value; }
    };
    template<class T> Value<T>* GetValue(std::string const& name)
    {
        static Value<T> value;
        value = {this, name};
        return &value;
    }
};
struct PlayerbotAI
{
    AiObjectContext* context;
    std::map<ObjectGuid, WorldObject*> objects;
    bool follow = false;
    AiObjectContext* GetAiObjectContext() { return context; }
    Creature* GetCreature(ObjectGuid g) { return g.IsCreature() ? static_cast<Creature*>(objects[g]) : nullptr; }
    GameObject* GetGameObject(ObjectGuid g) { return g.IsGameObject() ? static_cast<GameObject*>(objects[g]) : nullptr; }
    bool HasStrategy(std::string const& name, int) { return name == "follow" && follow; }
    int GetState() { return 0; }
    bool HasSkill(SkillType) { return true; }
    Player* GetMaster() { return nullptr; }
    template<class T> void TellPlayerNoFacing(Player*, T const&) {}
    bool IsFollowingPlayerPull() { return false; }
    bool CanMove() { return true; }
    Unit* GetUnit(ObjectGuid) { return &context->followTarget; }
    bool AllowActivity() { return false; }
};
WorldObject* LootObject::GetWorldObject(Player* bot) { return bot->ai->objects[guid]; }
struct Facade
{
    float GetDistance2d(Player* bot, WorldObject* object) { return std::round(std::abs(bot->x - object->x)*10)/10; }
    float GetDistance2d(Player* bot, float x, float) { return std::abs(bot->x - x); }
    float GetDistance(Player* bot, WorldObject* object) { return GetDistance2d(bot, object); }
    float GetDistance(Player* bot, float x, float y, float) { return GetDistance2d(bot, x, y); }
    bool IsDistanceGreaterThan(float first, float second) { return first > second; }
    bool IsDistanceLessOrEqualThan(float first, float second) { return first <= second; }
    int GetDeathState(Creature*) { return CORPSE; }
    bool IsWithinLOSInMap(Player*, WorldObject* object) { return object->los; }
    Unit* GetChaseTarget(Player*) { return nullptr; }
    float GetChaseAngle(Player*) { return 0; }
    float GetChaseOffset(Player*) { return 0; }
} sServerFacade;
struct ObjectManager { bool IsGameObjectForQuests(int) { return false; } } sObjectMgr;
struct ItemUsageValue { static bool IsNeededForQuest(Player*, uint32) { return false; } };
struct CanFreeMoveValue { static bool CanFreeMoveTo(PlayerbotAI*, GuidPosition) { return true; } };
struct PullStrategy { static PullStrategy* Get(PlayerbotAI*) { return nullptr; } bool HasTarget() { return false; } };
struct ChatHelper { static std::string formatWorldobject(WorldObject*) { return "object"; } };
template<class T> T AiObjectContext::Read(std::string const& name)
{
    if constexpr(std::is_same_v<T, LootObject>) return target;
    else if constexpr(std::is_same_v<T, LootObjectStack*>) return stack;
    else if constexpr(std::is_same_v<T, float>)
    {
        if (name == "free move range") return range;
        WorldObject* object = target.GetWorldObject(bot);
        return object ? sServerFacade.GetDistance2d(bot, object) : 0;
    }
    else if constexpr(std::is_same_v<T, GuidPosition>) return center;
    else if constexpr(std::is_same_v<T, Formation*>) return &formation;
    else if constexpr(std::is_same_v<T, ObjectGuid>) return followTarget.guid;
    else if constexpr(std::is_same_v<T, bool>) return stack->CanLoot(sPlayerbotAIConfig.lootDistance);
    else return T{};
}
#define AI_VALUE(type, name) context->GetValue<type>(name)->Get()
#define AI_VALUE2(type, name, qualifier) AI_VALUE(type, name)
#define AI_VALUE2_LAZY(type, name, qualifier) context->shouldLoot
#define GAI_VALUE2(type, name, qualifier) type{}
#define BOT_TEXT2(text, args) std::string(text)
struct Event {};
struct State
{
    PlayerbotAI* ai; Player* bot; AiObjectContext* context;
    explicit State(PlayerbotAI* a) : ai(a), bot(a->context->bot), context(a->context) {}
    Player* GetMaster() { return nullptr; }
};
struct MovementAction : State
{
    using State::State;
    int movesNear = 0, movesTo = 0, waits = 0;
    bool MoveNear(WorldObject*, float) { ++movesNear; return true; }
    bool MoveTo(WorldPosition) { ++movesTo; return true; }
    void WaitForReach(float) { ++waits; }
};
struct LootAction : State { using State::State; bool Execute(Event&); };
struct MoveToLootAction : MovementAction { using MovementAction::MovementAction; bool Execute(Event&); };
struct FollowAction : State
{
    using State::State; bool isUseful();
    bool CanDeadFollow(Unit*) { return true; }
};
struct FarFromCurrentLootTrigger : State { using State::State; bool IsActive(); };
struct CanLootValue : State { using State::State; bool Calculate(); };
bool LootAllowedHere(Player*) { return true; }

// PRODUCTION_FUNCTIONS

int checks = 0;
void Require(bool condition, char const* name)
{
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << name << '\n'; std::exit(1); }
}
struct Fixture
{
    Player bot;
    AiObjectContext context;
    PlayerbotAI ai;
    LootObjectStack stack;
    Creature corpse;
    GameObject node;
    Event event;
    Fixture() : ai{&context, {}}, stack(&bot)
    {
        bot.ai = &ai; bot.guid = {100};
        context.bot = &bot; context.stack = &stack;
        context.followTarget.guid = {101}; context.followTarget.x = 20;
        corpse.guid = {1}; node.guid = {-2};
        ai.objects[corpse.guid] = &corpse; ai.objects[node.guid] = &node;
    }
    void Select(WorldObject& object)
    {
        stack.availableLoot.clear();
        stack.availableLoot.insert(LootTarget{object.guid});
        context.target = LootObject(&bot, object.guid);
    }
};
int main()
{
    for (bool follow : {false, true})
    {
        Fixture f; f.ai.follow = follow;
        for (float distance : {0.0f, 4.9f, 5.0f})
        {
            f.corpse.x = distance; f.Select(f.corpse);
            f.context.target = LootObject();
            Require(LootAction(&f.ai).Execute(f.event) && f.context.target.guid == f.corpse.guid,
                    "selection reserves nearby corpse with and without follow");
            LootObject loot = f.context.target;
            Require(loot.IsLootPossible(&f.bot), "near corpse admitted with and without follow");
            Require(f.stack.GetLoot(20).guid == f.corpse.guid, "near corpse selected");
            Require(CanLootValue(&f.ai).Calculate(), "near corpse can loot");
            Require(!FollowAction(&f.ai).isUseful(), "follow yields to nearby corpse");
            Require(!LootAction(&f.ai).Execute(f.event), "near old corpse retained");
            Require(!FarFromCurrentLootTrigger(&f.ai).IsActive(), "corpse never triggers movement");
            MoveToLootAction move(&f.ai);
            Require(!move.Execute(f.event) && !move.movesNear && !move.movesTo && !move.waits,
                    "direct move action never moves nearby corpse");
            Require(f.context.target.guid == f.corpse.guid, "direct move leaves nearby corpse for opening");
        }
        for (float distance : {5.1f, 19.0f, 80.0f})
        {
            f.corpse.x = distance; f.Select(f.corpse);
            LootObject loot = f.context.target;
            Require(!loot.IsLootPossible(&f.bot), "far corpse rejected with and without follow");
            Require(!f.stack.CanLoot(20) && f.stack.GetLoot(20).IsEmpty(), "far corpse excluded from candidate stack");
            Require(!CanLootValue(&f.ai).Calculate(), "far corpse cannot loot");
            Require(FollowAction(&f.ai).isUseful(), "far old corpse releases follow");
            Require(!FarFromCurrentLootTrigger(&f.ai).IsActive(), "far corpse does not request movement");
            MoveToLootAction move(&f.ai);
            Require(!move.Execute(f.event) && !move.movesNear && !move.movesTo && f.context.target.IsEmpty(),
                    "direct move clears far corpse without moving");
            f.Select(f.corpse);
            Require(LootAction(&f.ai).Execute(f.event) && f.context.target.IsEmpty(),
                    "selection clears far old corpse even with no candidates");
            f.Select(f.corpse); f.context.target = LootObject();
            Require(!LootAction(&f.ai).Execute(f.event) && f.context.target.IsEmpty(),
                    "selection never reserves distant corpse with and without follow");
        }
    }
    {
        Fixture f; f.corpse.x = 18; f.node.x = 12; f.Select(f.corpse);
        f.stack.availableLoot.insert(LootTarget{f.node.guid});
        Require(LootAction(&f.ai).Execute(f.event) && f.context.target.guid == f.node.guid,
                "remote old corpse does not block a gathering candidate");
        Require(f.bot.session.releases == 1, "switch releases old corpse");
        for (bool los : {true, false})
        {
            f.node.los = los; f.Select(f.node);
            LootObject loot = f.context.target;
            Require(loot.IsLootPossible(&f.bot), "gathering still admits distant node");
            Require(!FollowAction(&f.ai).isUseful(), "gathering keeps follow reservation");
            Require(FarFromCurrentLootTrigger(&f.ai).IsActive(), "gathering still triggers movement");
            MoveToLootAction move(&f.ai);
            Require(move.Execute(f.event), "gathering movement remains executable");
            Require(los ? move.movesNear == 1 && !move.movesTo && move.waits == 1
                        : move.movesTo == 1 && !move.movesNear && !move.waits,
                    "gathering keeps LOS MoveNear and non-LOS MoveTo paths");
        }
        f.ai.follow = true; f.context.range = 1.5f; f.node.x = 19;
        LootObject node = f.context.target;
        Require(node.IsLootPossible(&f.bot), "follow gathering leash still extends to loot distance");
        f.node.x = 20;
        Require(!node.IsLootPossible(&f.bot), "gathering outside existing leash remains rejected");
    }
    {
        Fixture f; f.corpse.x = 2; f.Select(f.corpse);
        f.context.followTarget.x = 80;
        Require(FollowAction(&f.ai).isUseful(), "emergency catch-up wins over nearby corpse");
        f.context.followTarget.x = 20; f.bot.combat = true;
        Require(FollowAction(&f.ai).isUseful(), "combat does not yield to loot");
        MoveToLootAction move(&f.ai);
        Require(!move.Execute(f.event) && !move.movesTo && !move.movesNear, "combat never starts loot movement");
        f.bot.combat = false; f.bot.alive = false;
        Require(FollowAction(&f.ai).isUseful(), "death does not yield to loot");
        f.bot.alive = true; f.corpse.nativeLoot.allowed = false;
        LootObject loot = f.context.target;
        Require(!loot.IsLootPossible(&f.bot) && FollowAction(&f.ai).isUseful(), "native loot permission still releases reservation");
    }
    std::cout << "PASS: " << checks << " production loot decision checks\n";
}
