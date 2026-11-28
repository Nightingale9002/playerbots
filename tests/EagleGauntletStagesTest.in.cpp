// Production functions are injected verbatim by test_eagle_gauntlet_stages.py.
// Stubs control world state, native spawn lookup, roster, threat and grid search.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iostream>
#include <list>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
constexpr uint32 CLASS_PALADIN = 2;
constexpr uint32 CLASS_MAGE = 8, CLASS_WARLOCK = 9;
constexpr uint32 TYPEID_UNIT = 3;
constexpr uint32 TYPEID_PLAYER = 4;
constexpr uint32 TYPE_AKILZON = 1;
constexpr uint32 TYPE_AKILZON_GAUNTLET = 2;
constexpr uint32 NOT_STARTED = 0;
constexpr uint32 IN_PROGRESS = 1;
constexpr uint32 SPECIAL = 3;
constexpr uint32 NPC_TEMPEST = 24;
constexpr uint32 NPC_PROTECTOR = 25;
constexpr uint32 NPC_WIND_WALKER = 26;
constexpr uint32 SPELL_AURA_MOD_ROOT = 1;
constexpr int DIST_CALC_NONE = 0;
enum class BotState { BOT_STATE_COMBAT };
enum class MovementOwner { Mechanic };
namespace G3D
{
    struct Vector3
    {
        float x = 0, y = 0, z = 0;
        Vector3() = default;
        Vector3(float px, float py, float pz) : x(px), y(py), z(pz) {}
        Vector3 operator-(Vector3 const& rhs) const { return {x-rhs.x, y-rhs.y, z-rhs.z}; }
        float squaredLength() const { return x*x + y*y + z*z; }
    };
}
struct Spline
{
    bool finalized = true, falling = false;
    G3D::Vector3 destination;
    bool Finalized() const { return finalized; }
    bool IsFalling() const { return falling; }
    G3D::Vector3 FinalDestination() const { return destination; }
};
struct MotionMaster
{
    unsigned holds = 0, stops = 0;
    bool owned = true;
    bool OwnsBotMovement(MovementOwner) const { return owned; }
    void HoldBotPosition(MovementOwner) { ++holds; }
    void StopOwnedBotMovement(MovementOwner) { ++stops; }
};

struct ObjectGuid
{
    uint64 value = 0;
    uint64 GetRawValue() const { return value; }
    bool operator<(ObjectGuid const& rhs) const { return value < rhs.value; }
    bool operator==(ObjectGuid const& rhs) const { return value == rhs.value; }
};
struct Map;
struct Unit;
struct Player;
struct Creature;
struct ThreatManager
{
    Unit* owner = nullptr;
    std::map<Unit*, float> threats;
    Unit* getOwner() { return owner; }
    float getThreat(Unit* victim) { return threats[victim]; }
};
struct HostileReference
{
    ThreatManager* source = nullptr;
    HostileReference* following = nullptr;
    ThreatManager* getSource() { return source; }
    HostileReference* next() { return following; }
};
struct HostileRefManager
{
    HostileReference* head = nullptr;
    HostileReference* getFirst() { return head; }
};
struct Unit
{
    virtual ~Unit() = default;
    uint32 guid = 0, entry = 0;
    bool player = false, alive = true, world = true, combat = false;
    bool cc = false, breakable = false, root = false, admitted = true, engaged = false;
    Map* map = nullptr;
    float x = 0, y = 0, z = 0;
    Unit* victim = nullptr;
    std::set<Unit*> attackers;
    HostileRefManager hostile;
    ThreatManager threat;
    bool IsCreature() const { return !player; }
    bool IsPlayer() const { return player; }
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInMap(Unit const* other) const { return map == other->map; }
    bool IsInCombat() const { return combat; }
    bool IsCrowdControlled() const { return cc; }
    bool HasBreakableByDamageCrowdControlAura() const { return breakable; }
    bool HasAuraType(uint32) const { return root; }
    uint32 GetTypeId() const { return player ? TYPEID_PLAYER : TYPEID_UNIT; }
    uint32 GetEntry() const { return entry; }
    uint32 GetGUIDLow() const { return guid; }
    ObjectGuid GetObjectGuid() const { return {guid}; }
    Unit* GetVictim() { return victim; }
    std::set<Unit*> const& getAttackers() const { return attackers; }
    HostileRefManager& getHostileRefManager() { return hostile; }
    ThreatManager& getThreatManager() { return threat; }
    float GetDistance(Unit const* other) const
    { return std::sqrt((x-other->x)*(x-other->x)+(y-other->y)*(y-other->y)+(z-other->z)*(z-other->z)); }
    float GetDistance(float px, float py, float pz, int) const
    { return (x-px)*(x-px)+(y-py)*(y-py)+(z-pz)*(z-pz); }
    float GetPositionZ() const { return z; }
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    bool IsWithinDist3d(float px, float py, float pz, float range) const
    { return (x-px)*(x-px)+(y-py)*(y-py)+(z-pz)*(z-pz) <= range*range; }
    float GetAttackDistance(Player*) const { return 10.0f; }
};
struct Pet : Unit {};
using WorldObject = Unit;
struct Creature : Unit
{
    bool elite = true;
    uint32 GetDbGuid() const { return guid; }
    bool IsElite() const { return elite; }
};
struct DynamicObject : Unit
{
    float radius = 8;
    float GetRadius() const { return radius; }
    float GetDistance(Unit const* other, bool, int) const
    { return (x-other->x)*(x-other->x)+(y-other->y)*(y-other->y)+(z-other->z)*(z-other->z); }
};
struct GroupReference
{
    Player* member = nullptr;
    GroupReference* following = nullptr;
    Player* getSource() { return member; }
    GroupReference* next() { return following; }
};
struct Group
{
    uint32 id = 0;
    std::array<GroupReference, 4> refs;
    GroupReference* GetFirstMember() { return &refs[0]; }
    uint32 GetId() const { return id; }
    bool IsMember(ObjectGuid guid);
};
struct PlayerbotAI
{
    bool route = true, canMove = true, interruptAllowed = false, jumping = false;
    unsigned interrupts = 0;
    static bool IsTank(Player* player);
    bool HasStrategy(char const*, BotState) const { return route; }
    bool CanMove() const { return canMove; }
    bool IsJumping() const { return jumping; }
};
struct Player : Unit
{
    Player() { player = true; }
    bool tank = false, teleport = false, casting = false;
    uint32 classId = 1, instanceId = 0;
    Group* group = nullptr;
    PlayerbotAI ai;
    Pet* pet = nullptr;
    Spline spline;
    Spline* movespline = &spline;
    MotionMaster motion;
    Group* GetGroup() { return group; }
    PlayerbotAI* GetPlayerbotAI() { return &ai; }
    Map* GetMap() { return map; }
    uint32 GetMapId() const;
    uint32 GetInstanceId() const { return instanceId; }
    uint32 getClass() const { return classId; }
    bool IsBeingTeleported() const { return teleport; }
    bool CanAttack(Unit const*) const { return true; }
    Pet* GetPet() { return pet; }
    bool IsNonMeleeSpellCasted(bool, bool, bool) const { return casting; }
    MotionMaster* GetMotionMaster() { return &motion; }
};
bool PlayerbotAI::IsTank(Player* p) { return p->tank; }
bool Group::IsMember(ObjectGuid guid)
{
    for (auto const& r : refs) if (r.member && r.member->GetObjectGuid() == guid) return true;
    return false;
}
struct InstanceData { virtual ~InstanceData() = default; };
struct instance_zulaman : InstanceData
{
    uint32 boss = NOT_STARTED, phase = IN_PROGRESS;
    uint32 GetData(uint32 type) const { return type == TYPE_AKILZON ? boss : phase; }
};
struct PersistentState
{
    std::map<uint32, time_t> respawns;
    time_t GetCreatureRespawnTime(uint32 guid) { return respawns[guid]; }
};
struct SpawnManager
{
    uint32 GetGroupIdForObject(ObjectGuid) { return 0; }
};
struct Map
{
    uint32 id = 568;
    instance_zulaman instance;
    PersistentState persistent;
    SpawnManager spawns;
    std::map<uint32, Creature*> loaded;
    std::vector<Unit*> nearby;
    InstanceData* GetInstanceData() { return &instance; }
    PersistentState* GetPersistentState() { return &persistent; }
    SpawnManager& GetSpawnManager() { return spawns; }
    Creature* GetCreature(uint32 guid)
    { auto const it = loaded.find(guid); return it == loaded.end() ? nullptr : it->second; }
    Unit* GetUnit(ObjectGuid guid) { return GetCreature(uint32(guid.value)); }
};
uint32 Player::GetMapId() const { return map->id; }
struct CreatureData { uint32 mapid = 568; float posX = 0, posY = 0, posZ = 0; };
struct ObjectMgr
{
    std::map<uint32, CreatureData> data;
    CreatureData const* GetCreatureData(uint32 guid)
    { auto const it = data.find(guid); return it == data.end() ? nullptr : &it->second; }
} sObjectMgr;
struct Log { template<class... Args> void outError(char const*, Args...) {} } sLog;
namespace partypos
{
    constexpr uint32 ROLE_RANGED = 2;
    struct Slot { uint32 guid = 0, role = 0; float x = 0, y = 0, z = 0; };
    uint32 RoleOf(Player*, Unit*) { return 0; }
    bool EngagedByParty(Player*, Unit* unit) { return unit->engaged; }
    using MechanicInterruptFn = bool (*)(Player*);
    MechanicInterruptFn interrupt = nullptr;
    MechanicInterruptFn MechanicInterruptProvider() { return interrupt; }
    std::list<Unit*> ScanHostiles(Player*, float) { return {}; }
    bool terrainSafe = true, lineOfSight = true;
    bool TerrainOK(Map*, float reference, float, float, float& z, bool)
    { z = reference; return terrainSafe; }
    bool SlotHasLosTo(Unit*, Map*, float, float, float) { return lineOfSight; }
    float UsableCombatCenterRange(Player*, Unit*, uint32) { return 30.0f; }
}
namespace akilzon
{
    inline std::set<Unit*> GauntletEnemies(Player* bot);
    DynamicObject* testGround = nullptr;
    inline DynamicObject* GauntletConsecration(Player*, Player*) { return testGround; }
    bool sideRouteSafe = true;
    inline bool GauntletRouteAllowed(Player*, partypos::Slot const&) { return sideRouteSafe; }
    // INSERT_GAUNTLET
}
namespace Movement
{
    struct Vector { float x, y, z; };
    using PointsArray = std::vector<Vector>;
}
namespace MaNGOS
{
    template<class Check> struct UnitListSearcher
    {
        std::list<Unit*>& out;
        Check& check;
        UnitListSearcher(std::list<Unit*>& result, Check& predicate) : out(result), check(predicate) {}
    };
}
namespace Cell
{
    template<class Check> void VisitAllObjects(float, float, Map* map,
        MaNGOS::UnitListSearcher<Check>& searcher, float)
    { for (Unit* unit : map->nearby) if (searcher.check(unit)) searcher.out.push_back(unit); }
}
namespace targetadmission { bool AllowsAttack(Player*, Unit* unit) { return unit->admitted; } }
namespace kargath { bool Active(Player*) { return false; } }
struct { bool combatMoveSafetyEnabled = true; float combatMoveSafetyMargin = 1; } sPlayerbotAIConfig;
namespace pullback
{
    struct Point { float x, y, z; };
    struct Obstacle { uint64 sourceGuid = 0; uint32 sourceEntry = 0; std::vector<Point> points; float radius = 0; };
    Unit* AdmittedApproachTarget(Player*) { return nullptr; }
    bool NeedsAggroClearance(Unit*) { return true; }
    Point At(Unit const* unit) { return {unit->x, unit->y, unit->z}; }
    float Distance(Point a, Point b) { return std::sqrt((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y)+(a.z-b.z)*(a.z-b.z)); }
    void Bound(Obstacle&) {}
    // INSERT_OBSTACLES
    unsigned admissionCalls = 0, pathCalls = 0, facingCalls = 0;
    bool admittedRoute = true, admittedPrefix = true, facingLateral = false;
    Unit* facingTarget = nullptr;
    Point requestedGoal;
    std::vector<Point> checkedRoute, checkedPrefix, facingPath;
    bool MoveAllowed(Player*, float x, float y, float z, std::vector<Point>* path)
    {
        ++admissionCalls;
        requestedGoal = {x, y, z};
        *path = checkedRoute;
        return admittedRoute;
    }
    bool PathAllowed(Player*, std::vector<Point> const& path)
    {
        ++pathCalls;
        checkedPrefix = path;
        return admittedPrefix;
    }
    void MoveFacingEnemy(Player* bot, std::vector<Point> const& path, Unit* enemy, bool lateral)
    {
        ++facingCalls;
        facingPath = path; facingTarget = enemy; facingLateral = lateral;
        if (!path.empty()) bot->movespline->destination = {path.back().x, path.back().y, path.back().z};
        bot->movespline->finalized = false;
        bot->motion.owned = true;
    }
}
namespace tankcarry
{
    // INSERT_TANKCARRY
}
namespace ai
{
    namespace shareddamage
    {
        struct Choice {};
        bool chosen = false, routeSafe = true;
        bool GetChoice(Player*, Choice&) { return chosen; }
        float ArrivalTolerance(Player*) { return 0.75f; }
        bool RouteSafe(Player*, std::list<Unit*> const&) { return routeSafe; }
    }
    namespace spread
    {
        struct Point { float x = 0, y = 0, z = 0; };
        enum class RouteEnd { Advance, Exact };
    }
}
namespace encounterposition
{
    bool SlotMayInterruptCast(PlayerbotAI* ai) { return ai->interruptAllowed; }
    void InterruptSlotCast(PlayerbotAI* ai, Player* bot) { ++ai->interrupts; bot->casting = false; }
    namespace mechanics
    {
        constexpr float AkilzonStormArrival = 1.0f;
        unsigned launches = 0;
        bool moveSucceeds = true;
        Unit* PrinceTankWallTarget(Player*) { return nullptr; }
        bool MoveToPoint(Player* bot, ai::spread::Point point, Unit*, float, bool,
            char const**, ai::spread::RouteEnd)
        {
            ++launches;
            if (!moveSucceeds) return false;
            bot->movespline->destination = {point.x, point.y, point.z};
            bot->movespline->finalized = false;
            return true;
        }
    }
}
// Only Execute's verbatim mechanic branch is under test here. Owner reservation,
// slot planning, seats and ordinary formations remain outside this fixture.
static bool ExecuteMechanic(Player* bot, PlayerbotAI* ai, partypos::Slot slot, bool storm = false)
{
    using namespace encounterposition::mechanics;
    bool const mechanic = true, murmur = false, traceStorm = false;
    MovementOwner const owner = MovementOwner::Mechanic;
    auto trace = [](char const*) {};
    // INSERT_EXECUTE_MECHANIC
    return false;
}

static unsigned checks = 0, failures = 0;
static void Expect(bool condition, char const* message)
{
    ++checks;
    if (!condition) { ++failures; std::cerr << "FAIL: " << message << '\n'; }
}
struct World
{
    Map map;
    Group group;
    Player collector, puller, healer, ranged, outsider;
    std::array<Creature, 4> walkers, protectors;
    Creature tempest;
    DynamicObject ground;
    World()
    {
        akilzon::testGround = nullptr;
        static uint32 serial = 0;
        group.id = ++serial;
        std::array<Player*, 4> members = {{&collector, &puller, &healer, &ranged}};
        for (size_t i = 0; i < members.size(); ++i)
        {
            Player* p = members[i];
            p->guid = uint32(100 + i); p->group = &group; p->map = &map; p->instanceId = serial;
            group.refs[i].member = p;
            group.refs[i].following = i + 1 < members.size() ? &group.refs[i+1] : nullptr;
        }
        collector.tank = puller.tank = outsider.tank = true;
        collector.classId = CLASS_PALADIN;
        outsider.map = &map; outsider.guid = 200;
        for (size_t i = 0; i < walkers.size(); ++i)
        {
            Setup(walkers[i], akilzon::GauntletWalkers[i], NPC_WIND_WALKER);
            Setup(protectors[i], akilzon::GauntletProtectors[i], NPC_PROTECTOR);
            sObjectMgr.data[walkers[i].guid] = {568, float(10 * (i+1)), 0, 0};
            sObjectMgr.data[protectors[i].guid] = {568, float(10 * (i+1)), 0, 0};
        }
        Setup(tempest, akilzon::GauntletTempest, NPC_TEMPEST);
        sObjectMgr.data[tempest.guid] = {568, 50, 0, 0};
    }
    void Setup(Creature& creature, uint32 guid, uint32 entry)
    {
        creature.guid = guid; creature.entry = entry; creature.map = &map; creature.threat.owner = &creature;
        map.loaded[guid] = &creature;
    }
    void FirstTwoDead() { walkers[0].alive = walkers[1].alive = false; }
    void ThirdDead() { FirstTwoDead(); walkers[2].alive = protectors[2].alive = false; }
    void DeliverFourth()
    {
        ground.map = &map; ground.x = collector.x;
        akilzon::testGround = &ground;
        for (Creature* enemy : {&walkers[3], &protectors[3]})
        {
            enemy->x = collector.x; enemy->combat = true; enemy->victim = &collector;
            enemy->threat.threats[&collector] = 5000;
        }
    }
    bool Slot(Player* p, float x)
    {
        partypos::Slot slot;
        return akilzon::GauntletAdvanceSlot(p, slot) && slot.guid == p->guid && slot.x == x;
    }
};

static void OpeningAndAssignment()
{
    World w;
    using namespace akilzon;
    Expect(GauntletWalkers == std::array<uint32, 4>{{5680398, 5680400, 5680399, 5680401}}, "walker stages retain native linking order");
    Expect(GauntletProtectors == std::array<uint32, 4>{{5680404, 5680403, 5680402, 5680405}}, "protector stages retain native pair association");
    Expect(GauntletTank(&w.puller) == &w.collector, "paladin collects");
    Expect(GauntletPullTank(&w.collector) == &w.puller, "second tank pulls");
    Expect(GauntletStage(&w.collector) == 1, "opening is stage one");
    Expect(w.Slot(&w.collector, 10), "collector initially approaches pair one");
    Expect(w.Slot(&w.puller, 20), "puller simultaneously approaches pair two");
    Expect(GauntletAssignedTank(&w.collector, &w.walkers[0]) == &w.collector, "first walker assigned collector");
    Expect(GauntletAssignedTank(&w.puller, &w.protectors[0]) == &w.collector, "first protector assigned collector");
    for (size_t i = 1; i < w.walkers.size(); ++i)
    {
        Expect(GauntletAssignedTank(&w.collector, &w.walkers[i]) == &w.puller, "later walker initially assigned puller");
        Expect(GauntletAssignedTank(&w.collector, &w.protectors[i]) == &w.puller, "later protector initially assigned puller");
    }
    w.protectors[0].combat = true;
    Expect(w.Slot(&w.collector, 20), "first protector combat joins collector at pair two");
    w.protectors[0].combat = false; w.walkers[0].combat = true;
    Expect(w.Slot(&w.collector, 20), "first walker combat joins collector at pair two");
    w.walkers[0].combat = false; w.walkers[0].alive = false;
    Expect(w.Slot(&w.collector, 20), "dead first walker keeps collector at pair two");
    Expect(GauntletStage(&w.collector) == 1, "one dead walker cannot open third pair");
    w.walkers[0].alive = true; w.walkers[1].alive = false;
    Expect(GauntletStage(&w.puller) == 1, "other walker alone cannot open third pair");
    w.walkers[0].alive = false;
    Expect(GauntletStage(&w.collector) == 2, "both opening walkers open stage two");
    Expect(w.Slot(&w.collector, 30) && w.Slot(&w.puller, 30), "both tanks advance to third pair");
    Creature eagle, warrior, unrelated;
    w.Setup(eagle, 9001, GauntletEagle); w.Setup(warrior, 9002, GauntletWarrior);
    w.Setup(unrelated, 9003, NPC_TEMPEST);
    Expect(GauntletAssignedTank(&w.puller, &eagle) == &w.collector, "eagle reinforcement collected");
    Expect(GauntletAssignedTank(&w.puller, &warrior) == &w.collector, "warrior reinforcement collected");
    Expect(!GauntletAssignedTank(&w.collector, &unrelated), "unrelated tempest has no gauntlet tank assignment");
}

static void ThirdPairAndRelease()
{
    World w;
    using namespace akilzon;
    w.FirstTwoDead();
    w.protectors[2].alive = false;
    Expect(GauntletStage(&w.collector) == 2, "third protector death alone cannot release");
    Creature reinforcement, later;
    w.Setup(reinforcement, 9010, GauntletWarrior);
    w.healer.attackers.insert(&reinforcement);
    reinforcement.victim = &w.collector; reinforcement.threat.threats[&w.collector] = 5000;
    w.walkers[2].alive = false;
    Expect(GauntletStage(&w.collector) == 3, "third walker death starts reinforcement cleanup");
    Expect(w.Slot(&w.collector, 30) && w.Slot(&w.puller, 30), "both tanks retain third point during cleanup");
    Expect(GauntletDamagePriority(&w.ranged, &reinforcement) == 5, "first backlog has cleanup priority");
    Expect(!GauntletPermitsPull(&w.puller, &w.tempest), "live first backlog keeps tempest closed");
    w.map.loaded.erase(reinforcement.guid);
    Expect(GauntletStage(&w.collector) == 3, "missing reference is not proof of death");
    w.map.loaded[reinforcement.guid] = &reinforcement;
    reinforcement.cc = true;
    Expect(GauntletStage(&w.collector) == 3, "controlled first backlog must still be killed");
    reinforcement.alive = false;
    w.walkers[2].alive = false; w.ranged.x = 35.01f;
    Expect(GauntletStage(&w.collector) == 3, "distant member prevents final release");
    w.ranged.x = 0; w.ranged.teleport = true;
    Expect(GauntletStage(&w.collector) == 3, "teleporting member prevents final release");
    w.ranged.teleport = false; w.ranged.alive = false;
    Expect(GauntletStage(&w.collector) == 3, "dead member prevents final release");
    w.ranged.alive = true; w.ranged.world = false;
    Expect(GauntletStage(&w.collector) == 3, "member outside world prevents final release");
    w.ranged.world = true;
    Map otherMap; w.ranged.map = &otherMap;
    Expect(GauntletStage(&w.collector) == 3, "member outside map prevents final release");
    w.ranged.map = &w.map;
    w.Setup(later, 9012, GauntletEagle); w.collector.attackers.insert(&later);
    later.elite = false; later.victim = &w.healer;
    w.ranged.x = 35;
    Expect(GauntletStage(&w.collector) == 4, "first backlog dead releases despite later ordinary reinforcements on DPS");
    Expect(w.Slot(&w.collector, 30), "collector stays at third point while fourth is opened");
    Expect(w.Slot(&w.puller, 40), "second tank first opens fourth pair");
    Expect(!GauntletPermitsPull(&w.puller, &w.tempest), "fourth handoff required before tempest pull");
    w.walkers[3].combat = true;
    Expect(w.Slot(&w.collector, 30), "collector retains third pair collection point");
    Expect(w.Slot(&w.puller, 30), "puller returns engaged fourth pair to collection point");
    Expect(!GauntletFourthDelivered(&w.puller), "combat alone is not a completed handoff");
    w.DeliverFourth();
    w.protectors[3].x = w.ground.x + w.ground.radius + 0.1f;
    Expect(!GauntletFourthDelivered(&w.puller), "both living fourth actors must reach consecration");
    Expect(GauntletAssignedTank(&w.puller, &w.walkers[3]) == &w.collector,
        "collector can take an actor once it enters consecration");
    Expect(GauntletAssignedTank(&w.collector, &w.protectors[3]) == &w.puller,
        "puller retains the actor still outside consecration");
    w.protectors[3].x = w.ground.x;
    w.protectors[3].victim = &w.puller;
    Expect(!GauntletFourthDelivered(&w.puller), "inside ground but hitting puller is not handed over");
    w.protectors[3].victim = &w.collector;
    w.protectors[3].threat.threats[&w.collector] = 0;
    Expect(!GauntletFourthDelivered(&w.puller), "handoff requires actual collector threat");
    w.protectors[3].threat.threats[&w.collector] = 5000;
    Expect(GauntletFourthDelivered(&w.puller), "both fourth actors secured by collector complete handoff");
    Expect(w.Slot(&w.puller, 50) && GauntletPermitsPull(&w.puller, &w.tempest),
        "only completed handoff dispatches puller to tempest");
    testGround = nullptr;
    Expect(w.Slot(&w.puller, 50), "consecration refresh gap never recalls dispatched puller");
    Expect(GauntletAssignedTank(&w.puller, &w.protectors[3]) == &w.collector,
        "completed handoff retains collector assignment outside temporary ground");
    later.victim = &w.healer; w.ranged.x = 100;
    Expect(GauntletStage(&w.collector) == 4 && w.Slot(&w.puller, 50), "new reinforcement never recalls dispatched puller");
    Expect(GauntletDamageHeld(&w.ranged, &w.tempest), "DPS delays tempest while trash remains");
    Expect(!GauntletDamageHeld(&w.puller, &w.tempest), "tempest tank continues threat");
    Expect(GauntletDamagePriority(&w.ranged, &later) == 5, "second reinforcements precede tempest");
    later.alive = false;
    Expect(!GauntletDamageHeld(&w.ranged, &w.tempest), "DPS resumes tempest after engaged trash dies");
    w.collector.ai.route = false;
    Expect(GauntletStage(&w.puller) == 0, "route off disables stages");
    Expect(!GauntletTankAdvance(&w.collector), "route off disables tank advance");
    Expect(!GauntletPermitsPull(&w.puller, &w.tempest), "route off disables idle-pull exception");
    Expect(!GauntletAssignedTank(&w.puller, &w.tempest), "route off disables tank assignment");
    partypos::Slot slot;
    Expect(!GauntletAdvanceSlot(&w.collector, slot), "route off disables advance slot");
    w.collector.ai.route = true;
    Expect(GauntletStage(&w.collector) == 3, "route off clears final release latch");
    World controlled; controlled.ThirdDead();
    Creature cc; controlled.Setup(cc, 9011, GauntletWarrior); cc.cc = true;
    controlled.healer.attackers.insert(&cc);
    Expect(GauntletStage(&controlled.collector) == 3, "controlled reinforcement remains in first backlog");
    cc.alive = false;
    Expect(GauntletStage(&controlled.collector) == 4, "killed controlled reinforcement releases");
    World protector; protector.FirstTwoDead(); protector.walkers[2].alive = false;
    Expect(GauntletStage(&protector.collector) == 4, "third protector death is not a progression prerequisite");
    World single; single.ThirdDead(); single.puller.tank = false;
    Expect(single.Slot(&single.collector, 40), "single tank still opens fourth pair first");
    single.DeliverFourth();
    Expect(single.Slot(&single.collector, 50), "single tank takes tempest after collecting fourth pair");
    World deadWalker; deadWalker.ThirdDead(); deadWalker.walkers[3].alive = false;
    Expect(deadWalker.Slot(&deadWalker.puller, 40), "dead fourth walker sends puller to surviving protector");
    Expect(!GauntletFourthDelivered(&deadWalker.puller), "one dead actor cannot bypass surviving actor handoff");
    deadWalker.protectors[3].alive = false;
    Expect(GauntletFourthDelivered(&deadWalker.puller), "both dead fourth actors need no threat handoff");
    World unknown; unknown.ThirdDead(); unknown.map.loaded.erase(unknown.protectors[3].guid);
    unknown.DeliverFourth();
    Expect(!GauntletFourthDelivered(&unknown.puller), "unknown fourth actor never counts as delivered");
}

static void NativeDeathState()
{
    World w;
    using namespace akilzon;
    uint32 guid = GauntletWalkers[0];
    w.map.persistent.respawns[guid] = time(nullptr) + 86400;
    Expect(!GauntletSpawnDead(&w.collector, guid), "loaded live spawn overrides stale future respawn timer");
    Expect(GauntletStage(&w.collector) == 1, "stale future timer cannot advance live first pair");
    w.walkers[0].alive = false;
    Expect(GauntletSpawnDead(&w.collector, guid), "loaded corpse proves native death");
    w.map.loaded.erase(guid);
    Expect(GauntletSpawnDead(&w.collector, guid), "unloaded spawn with future timer counts dead");
    w.map.persistent.respawns.erase(guid);
    Expect(!GauntletSpawnDead(&w.collector, guid), "unloaded spawn without timer is not dead");
    w.map.persistent.respawns[guid] = time(nullptr) - 1;
    Expect(!GauntletSpawnDead(&w.collector, guid), "expired timer cannot prove death");
    w.ThirdDead(); w.map.loaded[guid] = &w.walkers[0];
    Expect(GauntletTankAdvance(&w.puller), "live tempest allows advance");
    w.tempest.alive = false;
    Expect(!GauntletTankAdvance(&w.puller), "dead tempest stops advance");
    Expect(!GauntletPermitsPull(&w.puller, &w.walkers[3]), "dead tempest closes idle-pull exemption");
}

static bool HasObstacle(std::vector<pullback::Obstacle> const& obstacles, uint32 guid)
{
    return std::any_of(obstacles.begin(), obstacles.end(), [guid](pullback::Obstacle const& o) { return o.sourceGuid == guid; });
}

static void ScheduledIdleObstacles()
{
    World w;
    using namespace akilzon;
    Creature lowPatrol, malacrassTempest;
    w.Setup(lowPatrol, 9100, NPC_PROTECTOR); w.Setup(malacrassTempest, 9101, NPC_TEMPEST);
    lowPatrol.z = -20;
    for (size_t i = 0; i < w.walkers.size(); ++i)
    { w.map.nearby.push_back(&w.walkers[i]); w.map.nearby.push_back(&w.protectors[i]); }
    w.map.nearby.push_back(&w.tempest); w.map.nearby.push_back(&lowPatrol); w.map.nearby.push_back(&malacrassTempest);
    auto obstacles = pullback::LiveObstacles(&w.collector);
    for (size_t i = 0; i < w.walkers.size(); ++i)
    {
        Expect(HasObstacle(obstacles, w.walkers[i].guid) == (i >= 2), "stage one permits only first two native walkers");
        Expect(HasObstacle(obstacles, w.protectors[i].guid) == (i >= 2), "stage one permits only first two native protectors");
    }
    Expect(HasObstacle(obstacles, w.tempest.guid), "stage one tempest remains idle obstacle");
    Expect(HasObstacle(obstacles, lowPatrol.guid), "lower patrol with protector template remains obstacle");
    Expect(HasObstacle(obstacles, malacrassTempest.guid), "Malacrass tempest template remains obstacle");
    Expect(!GauntletPermitsPull(&w.healer, &w.walkers[0]), "non-tank never gets pull exception");
    w.walkers[0].cc = true;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[0].guid), "scheduled controlled spawn remains obstacle");
    w.walkers[0].cc = false; w.walkers[0].breakable = true;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[0].guid), "scheduled breakable control remains obstacle");
    w.walkers[0].breakable = false; w.walkers[0].root = true;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[0].guid), "scheduled rooted spawn remains obstacle");
    w.walkers[0].root = false; w.walkers[0].admitted = false;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[0].guid), "scheduled spawn still requires attack admission");
    w.walkers[0].admitted = true; w.FirstTwoDead();
    obstacles = pullback::LiveObstacles(&w.puller);
    Expect(!HasObstacle(obstacles, w.walkers[2].guid) && !HasObstacle(obstacles, w.protectors[2].guid), "stage two permits third native pair");
    Expect(HasObstacle(obstacles, w.walkers[3].guid) && HasObstacle(obstacles, w.protectors[3].guid), "stage two keeps fourth pair blocked");
    Expect(HasObstacle(obstacles, w.tempest.guid), "stage two keeps tempest blocked");
    w.ThirdDead(); obstacles = pullback::LiveObstacles(&w.puller);
    Expect(!HasObstacle(obstacles, w.walkers[3].guid) && !HasObstacle(obstacles, w.protectors[3].guid), "released final stage permits fourth pair");
    Expect(HasObstacle(obstacles, w.tempest.guid), "released stage still blocks tempest before fourth handoff");
    w.DeliverFourth();
    Expect(!HasObstacle(pullback::LiveObstacles(&w.puller), w.tempest.guid), "fourth handoff opens native tempest path");
    Expect(HasObstacle(obstacles, lowPatrol.guid) && HasObstacle(obstacles, malacrassTempest.guid), "final stage still blocks unrelated same-template enemies");
    w.walkers[3].combat = w.protectors[3].combat = false;
    w.collector.ai.route = false; w.puller.combat = true;
    obstacles = pullback::LiveObstacles(&w.puller);
    Expect(HasObstacle(obstacles, w.walkers[3].guid) && HasObstacle(obstacles, w.tempest.guid), "route off retains ordinary idle-obstacle safety");
}

static void CasterSidePosition()
{
    using namespace akilzon;
    World w;
    w.FirstTwoDead();
    w.collector.x = 30;
    w.ranged.classId = CLASS_MAGE;
    partypos::Slot slot;
    Expect(!w.ranged.IsInCombat() && GauntletCasterSlot(&w.ranged, &w.collector, slot),
        "non-combat mage receives third-point side slot");
    Expect(std::abs(slot.y) >= 18 && std::abs(slot.x - 30) < 0.01f,
        "mage stays off incoming and outgoing road at ranged distance");
    float const mageSide = slot.y;
    w.ranged.classId = CLASS_WARLOCK;
    Expect(GauntletCasterSlot(&w.ranged, &w.collector, slot) && slot.y * mageSide < 0,
        "warlock takes deterministic opposite side when both are safe");
    w.ranged.x = slot.x; w.ranged.y = slot.y; w.ranged.z = slot.z;
    Expect(GauntletCasterSlot(&w.ranged, &w.collector, slot) && slot.x == w.ranged.x && slot.y == w.ranged.y,
        "valid side slot persists across target changes");
    sideRouteSafe = false;
    Expect(!GauntletCasterSlot(&w.ranged, &w.collector, slot), "side positioning never bypasses route safety");
    sideRouteSafe = true; w.ranged.x = w.ranged.y = 0; partypos::terrainSafe = false;
    Expect(!GauntletCasterSlot(&w.ranged, &w.collector, slot), "blocked terrain yields no synthetic side slot");
    partypos::terrainSafe = true; partypos::lineOfSight = false;
    Expect(!GauntletCasterSlot(&w.ranged, &w.collector, slot), "side caster requires line of sight to receiving tank");
    partypos::lineOfSight = true; w.ranged.classId = 1;
    Expect(!GauntletCasterSlot(&w.ranged, &w.collector, slot), "other classes retain ordinary encounter positioning");
    w.ranged.classId = CLASS_MAGE; w.walkers[2].alive = false;
    Expect(!GauntletCasterSlot(&w.ranged, &w.collector, slot), "no remaining trash releases side slot for tempest position");
}

static void MovementDoesNotConsumeThreatTick()
{
    using namespace encounterposition::mechanics;
    World w;
    partypos::Slot slot;
    Expect(akilzon::GauntletAdvanceSlot(&w.collector, slot), "obtain real gauntlet slot for executor branch");
    launches = 0;
    pullback::checkedRoute = {{0, 0, 0}, {0, 3, 0}, {4, 3, 0}, {10, 0, 0}};
    pullback::admissionCalls = pullback::pathCalls = pullback::facingCalls = 0;
    w.collector.victim = &w.walkers[0];
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot), "launching gauntlet movement does not consume action tick");
    Expect(pullback::admissionCalls == 1 && pullback::pathCalls == 1 && pullback::facingCalls == 1,
        "gauntlet executes MoveAllowed then PathAllowed then MoveFacingEnemy");
    Expect(launches == 0 && !w.collector.movespline->Finalized(), "pullback path launched without generic point movement");
    Expect(pullback::requestedGoal.x == slot.x && pullback::requestedGoal.y == slot.y
        && pullback::requestedGoal.z == slot.z, "MoveAllowed receives actual gauntlet goal");
    Expect(pullback::checkedPrefix.size() == 3 && pullback::facingPath.size() == 3,
        "both path recheck and facing launch receive bent prefix");
    Expect(pullback::facingPath[1].x == 0 && pullback::facingPath[1].y == 3
        && pullback::facingPath.back().x == 2 && pullback::facingPath.back().y == 3,
        "five-yard prefix retains bend and interpolates only on checked segment");
    Expect(std::abs(tankcarry::PathLength(pullback::facingPath) - 5.0f) < 0.0001f,
        "pullback prefix uses five yards of route length");
    Expect(pullback::facingTarget == &w.walkers[0] && pullback::facingLateral,
        "pullback preserves victim facing and enables lateral movement");
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::facingCalls == 1
        && pullback::admissionCalls == 1, "owned active mechanic spline is not replanned or resent and keeps tick");
    Expect(w.collector.ai.interrupts == 0, "ordinary gauntlet movement does not interrupt casts without permission");
    w.collector.movespline->finalized = true;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::facingCalls == 2,
        "completed spline permits next admitted step without consuming action tick");
    w.collector.motion.owned = false;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::facingCalls == 3,
        "foreign active spline does not suppress gauntlet path replacement");
    w.collector.movespline->finalized = true; w.collector.casting = true;
    unsigned const beforeCast = pullback::admissionCalls;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot), "ordinary active cast keeps its tick");
    Expect(pullback::admissionCalls == beforeCast && w.collector.casting && w.collector.ai.interrupts == 0,
        "ordinary cast remains intact and movement does not start");
    w.collector.ai.interruptAllowed = true;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::admissionCalls == beforeCast
        && w.collector.ai.interrupts == 0 && w.collector.casting,
        "gauntlet waits for cast even when generic mechanic cast preemption is permitted");
    w.collector.ai.interruptAllowed = false; w.collector.casting = false;
    w.collector.movespline->falling = true;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::admissionCalls == beforeCast,
        "falling tank cannot request pullback step");
    w.collector.movespline->falling = false; w.collector.ai.jumping = true;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::admissionCalls == beforeCast,
        "jumping tank cannot request pullback step");
    w.collector.ai.jumping = false; pullback::admittedRoute = false;
    unsigned const pathBefore = pullback::pathCalls, facingBefore = pullback::facingCalls;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::admissionCalls == beforeCast+1
        && pullback::pathCalls == pathBefore && pullback::facingCalls == facingBefore,
        "MoveAllowed rejection skips prefix recheck and launch");
    pullback::admittedRoute = true; pullback::admittedPrefix = false;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::pathCalls == pathBefore+1
        && pullback::facingCalls == facingBefore, "PathAllowed rejection prevents facing movement");
    pullback::admittedPrefix = true;
    w.collector.casting = false; slot.y = 5;
    unsigned const gauntletAdmissions = pullback::admissionCalls;
    Expect(ExecuteMechanic(&w.collector, &w.collector.ai, slot), "different mechanism goal still consumes tick while gauntlet active");
    Expect(ExecuteMechanic(&w.collector, &w.collector.ai, slot), "continuing different mechanism still consumes tick");
    Expect(pullback::admissionCalls == gauntletAdmissions && launches == 1,
        "different mechanism retains generic movement executor");
    w.collector.movespline->finalized = true;
    Expect(akilzon::GauntletAdvanceSlot(&w.collector, slot), "restore gauntlet goal");
    slot.z = 0.02f;
    Expect(ExecuteMechanic(&w.collector, &w.collector.ai, slot), "different goal height is outside movement-only tolerance");
    w.collector.movespline->finalized = true;
    Expect(akilzon::GauntletAdvanceSlot(&w.collector, slot), "restore exact gauntlet goal");
    slot.x += 0.005f;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot), "small coordinate rounding retains movement-only goal");
    w.collector.movespline->finalized = true; w.collector.ai.route = false;
    Expect(ExecuteMechanic(&w.collector, &w.collector.ai, slot), "route off restores ordinary mechanism tick consumption");
    w.collector.ai.route = true;
    Expect(akilzon::GauntletAdvanceSlot(&w.collector, slot), "restore goal for movement rejection");
    w.collector.movespline->finalized = true; w.collector.ai.canMove = false;
    unsigned const before = pullback::admissionCalls;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && pullback::admissionCalls == before,
        "controlled tank cannot start pullback movement");
    w.collector.ai.canMove = true; w.collector.x = slot.x; w.collector.y = slot.y; w.collector.z = slot.z;
    Expect(!ExecuteMechanic(&w.collector, &w.collector.ai, slot) && w.collector.motion.holds == 1, "arrived gauntlet tank holds point and keeps threat tick");
    World healer;
    partypos::Slot other{healer.healer.guid, 0, 10, 0, 0};
    Expect(ExecuteMechanic(&healer.healer, &healer.healer.ai, other), "non-tank mechanism keeps tick consumption");
    healer.healer.movespline->finalized = true; healer.healer.casting = true;
    Expect(ExecuteMechanic(&healer.healer, &healer.healer.ai, other, true), "urgent storm keeps existing cast preemption");
    Expect(healer.healer.ai.interrupts == 1 && !healer.healer.casting, "urgent mechanism actually interrupts cast");
}

int main()
{
    OpeningAndAssignment();
    ThirdPairAndRelease();
    NativeDeathState();
    ScheduledIdleObstacles();
    CasterSidePosition();
    MovementDoesNotConsumeThreatTick();
    std::cout << "Eagle gauntlet stages: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
