// Production functions are injected verbatim by test_eagle_gauntlet_stages.py.
// Stubs control world state, native spawn lookup, roster, threat and grid search.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <iostream>
#include <functional>
#include <optional>
#include <list>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
using int32 = std::int32_t;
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
constexpr uint32 MAX_EFFECT_INDEX = 3;
enum SpellModOp { SPELLMOD_RANGE = 5, SPELLMOD_RADIUS = 6 };
// Only fields used by the extracted helper; names and element types match
// DBCStructure.h. DBC 10 and 27085 use range 4 (30) and radius 14 (8).
struct SpellEntry { uint32 Id = 0, rangeIndex = 0, EffectRadiusIndex[MAX_EFFECT_INDEX] = {}; };
struct SpellRangeEntry { uint32 ID = 0; float minRange = 0, maxRange = 0; uint32 Flags = 0; };
struct SpellRadiusEntry { uint32 ID = 0; float Radius = 0; };
template<class Entry> struct DbcStore
{
    std::map<uint32, Entry> rows;
    Entry const* LookupEntry(uint32 id) const
    { auto const it = rows.find(id); return it == rows.end() ? nullptr : &it->second; }
};
struct ServerFacade
{
    DbcStore<SpellEntry> spells;
    SpellEntry const* LookupSpellInfo(uint32 id) const { return spells.LookupEntry(id); }
} sServerFacade;
DbcStore<SpellRangeEntry> sSpellRangeStore;
DbcStore<SpellRadiusEntry> sSpellRadiusStore;
float GetSpellMaxRange(SpellRangeEntry const* range) { return range ? range->maxRange : 0; }
float GetSpellRadius(SpellRadiusEntry const* radius) { return radius ? radius->Radius : 0; }
struct SpellMgr
{
    std::map<uint32, uint32> roots;
    uint32 GetFirstSpellInChain(uint32 id) const
    { auto const it = roots.find(id); return it == roots.end() ? id : it->second; }
} sSpellMgr;
namespace WorldTimer { uint32 getMSTime() { return 10000; } uint32 getMSTimeDiff(uint32 a,uint32 b) { return b-a; } }
enum class MovementOwner { Mechanic };
constexpr uint32 FORCED_MOVEMENT_RUN = 2; // MotionMaster.h -> ForcedMovement
constexpr uint32 PATHFIND_NORMAL = 0x0001, PATHFIND_SHORTCUT = 0x0002;
constexpr uint32 PATHFIND_INCOMPLETE = 0x0004, PATHFIND_NOPATH = 0x0008;
constexpr uint32 PATHFIND_NOT_USING_PATH = 0x0010, PATHFIND_SHORT = 0x0020;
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
    int _currentSplineIdx() const { return 0; }
    Spline const& _Spline() const { return *this; }
    int last() const { return 0; }
    G3D::Vector3 getPoint(int) const { return destination; }
};
struct MotionMaster
{
    unsigned holds = 0, stops = 0, pathMoves = 0;
    uint32 forcedMode = 0;
    Spline* spline = nullptr;
    std::vector<G3D::Vector3> movedPath;
    void MovePath(std::vector<G3D::Vector3> const& path, uint32 forced, bool, bool)
    {
        ++pathMoves; movedPath = path; forcedMode = forced;
        if (spline && !path.empty()) { spline->destination = path.back(); spline->finalized = false; }
    }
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
    float orientation = 0;
    float GetOrientation() const { return orientation; }
    float attackDistance = 10.0f;
    float collisionHeight = 1.5f;
    float combinedCombatReach = 10.0f;
    mutable unsigned combinedReachCalls = 0;
    float GetCombinedCombatReach(Unit const*, bool withMelee) const
    { if (withMelee) ++combinedReachCalls; return combinedCombatReach; }
    float GetCollisionHeight() const { return collisionHeight; }
    std::set<uint32> auras;
    bool HasAura(uint32 id) const { return auras.count(id)!=0; }
    bool IsWithinLOSInMap(Unit const*,bool) const { return true; }
    float GetAngle(Unit const* other) const { return std::atan2(other->y-y,other->x-x); }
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
    float GetAttackDistance(Player*) const { return attackDistance; }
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
    ObjectGuid leaderGuid;
    ObjectGuid const& GetLeaderGuid() const { return leaderGuid; }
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
    bool IsMelee(Player*) const;
    bool CanMove() const { return canMove; }
    bool IsJumping() const { return jumping; }
};
struct Player : Unit
{
    Player() { player = true; motion.spline = &spline; }
    bool tank = false, teleport = false, casting = false, botControlled = true;
    uint32 classId = 1, instanceId = 0, role = 1;
    Group* group = nullptr;
    PlayerbotAI ai;
    Pet* pet = nullptr;
    Spline spline;
    Spline* movespline = &spline;
    MotionMaster motion;
    float spellRangeFlat = 0, spellRadiusFlat = 0;
    unsigned spellRangeModCalls = 0, spellRadiusModCalls = 0, spellModConsumed = 0;
    uint32 lastModSpellId = 0;
    template<class T> void ApplySpellMod(uint32 id, SpellModOp op, T& value, bool finalUse = true)
    {
        lastModSpellId = id;
        if (finalUse) ++spellModConsumed;
        if (op == SPELLMOD_RANGE) { ++spellRangeModCalls; value += T(spellRangeFlat); }
        if (op == SPELLMOD_RADIUS) { ++spellRadiusModCalls; value += T(spellRadiusFlat); }
    }
    Group* GetGroup() { return group; }
    PlayerbotAI* GetPlayerbotAI() { return botControlled ? &ai : nullptr; }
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
bool PlayerbotAI::IsMelee(Player* p) const { return p->tank || p->role==1; }
bool Group::IsMember(ObjectGuid guid)
{
    for (auto const& r : refs) if (r.member && r.member->GetObjectGuid() == guid) return true;
    return false;
}
struct InstanceData { virtual ~InstanceData() = default; virtual uint32 GetData(uint32) const = 0; };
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
    struct LosProbe { float x1, y1, z1, x2, y2, z2; bool ignoreM2Model; };
    uint32 id = 568;
    instance_zulaman instance;
    PersistentState persistent;
    SpawnManager spawns;
    std::map<uint32, Creature*> loaded;
    std::map<uint32, Player*> players;
    std::vector<Unit*> nearby;
    bool nativeLineOfSight = true, legacyLineOfSight = true;
    std::vector<LosProbe> losProbes;
    bool IsInLineOfSight(float x1,float y1,float z1,float x2,float y2,float z2,bool ignoreM2Model);
    InstanceData* GetInstanceData() { return &instance; }
    PersistentState* GetPersistentState() { return &persistent; }
    SpawnManager& GetSpawnManager() { return spawns; }
    Creature* GetCreature(uint32 guid)
    { auto const it = loaded.find(guid); return it == loaded.end() ? nullptr : it->second; }
    Player* GetPlayer(ObjectGuid guid)
    {
        auto const it = players.find(uint32(guid.value));
        Player* player = it == players.end() ? nullptr : it->second;
        return player && player->IsInWorld() && player->map == this ? player : nullptr;
    }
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
    constexpr uint32 ROLE_TANK = 0, ROLE_MELEE = 1, ROLE_MID = 2, ROLE_RANGED = 3, ROLE_HEALER = 4;
    struct Slot { uint32 guid = 0, role = 0; float x = 0, y = 0, z = 0; };
    uint32 RoleOf(Player* bot, Unit*) { return bot->tank ? ROLE_TANK : bot->role; }
    bool EngagedByParty(Player*, Unit* unit) { return unit && unit->engaged; }
    using MechanicInterruptFn = bool (*)(Player*);
    MechanicInterruptFn interrupt = nullptr;
    MechanicInterruptFn MechanicInterruptProvider() { return interrupt; }
    std::list<Unit*> ScanHostiles(Player*, float) { return {}; }
    bool terrainSafe = true, lineOfSight = true, hazardSafe = true;
    float usableRange = 30.0f;
    std::function<bool(float, float, float, float&)> terrainAt;
    std::function<bool(float, float, float)> losAt;
    bool TerrainOK(Map*, float reference, float x, float y, float& z, bool)
    { z = reference; return terrainSafe && (!terrainAt || terrainAt(reference, x, y, z)); }
    bool SlotHasLosTo(Unit* target, Map* map, float x, float y, float z)
    { return map->IsInLineOfSight(x,y,z+1.5f,target->x,target->y,target->z+1.5f,false); }
    float UsableCombatCenterRange(Player*, Unit*, uint32) { return usableRange; }
    bool PathSafeFromHazards(Player*, float, float, float, float, float, float) { return hazardSafe; }
}
bool Map::IsInLineOfSight(float x1,float y1,float z1,float x2,float y2,float z2,bool ignoreM2Model)
{
    losProbes.push_back({x1,y1,z1,x2,y2,z2,ignoreM2Model});
    return (ignoreM2Model ? nativeLineOfSight : legacyLineOfSight)
        && partypos::lineOfSight && (!partypos::losAt || partypos::losAt(x1,y1,z1));
}
namespace akilzon
{
    inline std::set<Unit*> GauntletEnemies(Player* bot);
    DynamicObject* testGround = nullptr;
    inline DynamicObject* GauntletConsecration(Player*, Player* = nullptr) { return testGround; }
    inline bool GauntletTankAdvance(Player*);
    inline bool GauntletRangedPosition(Player*);
    inline bool GauntletPermitsPull(Player*, Unit*);
}
namespace Movement
{
    enum class PathOrigin { Unverified, Navmesh };
    using PointsArray = std::vector<G3D::Vector3>;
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
namespace bossarena { struct Bounds {}; bool Inside(Bounds const&, float, float) { return true; } }
namespace kargath { std::optional<bossarena::Bounds> OccupiedBounds(Player*) { return {}; } }
namespace pullback
{
    struct Point { float x = 0, y = 0, z = 0; };
    struct Obstacle
    {
        uint64 sourceGuid = 0; uint32 sourceEntry = 0;
        std::vector<Point> points; float radius = 0; bool bounded = false; Point low, high;
    };
    struct FailureDetails
    {
        char const* reason = nullptr; Point probe, obstacle;
        float distance = 0, radius = 0; uint64 sourceGuid = 0; uint32 sourceEntry = 0;
    };
    // INSERT_GEOMETRY
    struct State { uint32 scanned = 0; bool routesKnown = true; std::vector<Obstacle> obstacles; };
    State cached;
    Player* stateOwner = nullptr;
    State& OwnState(Player*) { return cached; }
    Player* Owner(Player*) { return stateOwner; }
    Unit* admittedTarget = nullptr;
    Unit* AdmittedApproachTarget(Player*) { return admittedTarget; }
    bool NeedsAggroClearance(Unit*) { return true; }
    Point At(Unit const* unit) { return {unit->x, unit->y, unit->z}; }
    float Distance(Point a, Point b) { return SegmentDistance(a, b, b); }
    unsigned admissionCalls = 0, pathCalls = 0, facingCalls = 0;
    bool admittedRoute = true, admittedPrefix = true, facingLateral = false, emptyPath = false;
    uint32 navFlags = PATHFIND_NORMAL;
    Unit* facingTarget = nullptr;
    Point requestedGoal;
    std::vector<Point> checkedRoute, checkedPrefix, facingPath;
    bool MoveAllowed(Player*, float, float, float, std::vector<Point>* = nullptr,
        bool = false, Unit* = nullptr, FailureDetails* = nullptr, bool* = nullptr);
    // The production hazard engine is an explicit boundary stub. Production
    // MoveAllowed must still propagate a failed hazard gate and clear its output.
    bool LiveHazardRouteSafe(Player*, Movement::PointsArray const&, FailureDetails* failure = nullptr)
    {
        if (partypos::hazardSafe) return true;
        if (failure) failure->reason = "hazard-route";
        return false;
    }
}
struct PathFinder
{
    Player* bot;
    explicit PathFinder(Player* player) : bot(player) {}
    bool calculate(float x, float y, float z)
    { ++pullback::admissionCalls; pullback::requestedGoal = {x,y,z}; return pullback::admittedRoute; }
    uint32 getPathType() const { return pullback::navFlags; }
    bool IsPathExecutable()const{return pullback::admittedRoute && !(pullback::navFlags &
        (PATHFIND_NOPATH|PATHFIND_SHORTCUT|PATHFIND_NOT_USING_PATH|PATHFIND_SHORT));}
    bool IsPathComplete()const{return IsPathExecutable() && !(pullback::navFlags & PATHFIND_INCOMPLETE);}
    Movement::PointsArray getPath() const
    {
        Movement::PointsArray path;
        if (pullback::emptyPath) return path;
        if (pullback::checkedRoute.empty())
            return {{bot->x,bot->y,bot->z}, {pullback::requestedGoal.x,pullback::requestedGoal.y,pullback::requestedGoal.z}};
        for (auto const& p : pullback::checkedRoute) path.emplace_back(p.x,p.y,p.z);
        return path;
    }
};
namespace janalai
{
    void* ActiveInstance(Player*) { return nullptr; }
    bool FirewallPointSafe(Player*,float,float) { return true; }
    template<class Points> bool FirewallPathSafe(Player*,Points const&) { return true; }
}
namespace pullback
{
    // INSERT_OBSTACLES
    bool PathAllowed(Player*, std::vector<Point> const& path)
    { ++pathCalls; checkedPrefix = path; return admittedPrefix; }
    void MoveFacingEnemy(Player* bot, std::vector<Point> const& path, Unit* enemy, bool lateral,
        Movement::PathOrigin = Movement::PathOrigin::Unverified, bool = false)
    {
        ++facingCalls; facingPath = path; facingTarget = enemy; facingLateral = lateral;
        if (!path.empty()) bot->movespline->destination = {path.back().x,path.back().y,path.back().z};
        bot->movespline->finalized = false; bot->motion.owned = true;
    }
}
namespace akilzon
{
    // INSERT_GAUNTLET
}

// Zuljin policy is outside this gauntlet fixture.
namespace zuljin
{
    bool Eagle(Player*) { return false; }
    bool EagleReturnSafe(Player*, Movement::PointsArray const&) { return false; }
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
    struct FixedBossPoint {};
    bool MechanicFixedBossPoint(Player*,partypos::Slot const&,FixedBossPoint&) { return false; }
    void DriveBossToPoint(PlayerbotAI*,Player*,FixedBossPoint const&,MovementOwner,uint32&,uint32&) {}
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
    bool const mechanic = true, murmur = false, traceStorm = false, sampleSlot = false;
    MovementOwner const owner = MovementOwner::Mechanic;
    auto trace = [](char const*) {};
    // INSERT_EXECUTE_FLOOR_GUARD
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
        partypos::terrainSafe = partypos::lineOfSight = partypos::hazardSafe = true;
        partypos::terrainAt = {}; partypos::losAt = {}; partypos::usableRange = 30.0f;
        pullback::checkedRoute.clear(); pullback::emptyPath = false; pullback::navFlags = PATHFIND_NORMAL;
        pullback::admittedRoute = pullback::admittedPrefix = true; pullback::admittedTarget = nullptr;
        pullback::stateOwner = nullptr; pullback::cached = {};
        sPlayerbotAIConfig.combatMoveSafetyEnabled = true; sPlayerbotAIConfig.combatMoveSafetyMargin = 1.0f;
        healer.role = partypos::ROLE_HEALER; ranged.role = partypos::ROLE_RANGED;
        static uint32 serial = 0;
        group.id = ++serial;
        std::array<Player*, 4> members = {{&collector, &puller, &healer, &ranged}};
        for (size_t i = 0; i < members.size(); ++i)
        {
            Player* p = members[i];
            p->guid = uint32(100 + i); p->group = &group; p->map = &map; p->instanceId = serial;
            group.refs[i].member = p;
            map.players[p->guid] = p;
            group.refs[i].following = i + 1 < members.size() ? &group.refs[i+1] : nullptr;
        }
        collector.tank = puller.tank = outsider.tank = true;
        group.leaderGuid = collector.GetObjectGuid();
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
    bool Slot(Player* p, float x, float y = 0, float z = 0)
    {
        partypos::Slot slot;
        return akilzon::GauntletAdvanceSlot(p, slot) && slot.guid == p->guid
            && std::abs(slot.x-x)<0.001f && std::abs(slot.y-y)<0.001f && std::abs(slot.z-z)<0.001f;
    }
};

static void OpeningAndAssignment()
{
    World w;
    using namespace akilzon;
    Expect(GauntletWalkers == std::array<uint32, 4>{{5680398, 5680400, 5680399, 5680401}}, "walker stages retain native linking order");
    Expect(GauntletProtectors == std::array<uint32, 4>{{5680404, 5680403, 5680402, 5680405}}, "protector stages retain native pair association");
    Expect(GauntletTank(&w.puller) == &w.collector && GauntletPullTank(&w.collector) == &w.puller,
        "paladin receives and second tank pulls");
    Expect(GauntletStage(&w.collector) == 1 && !GauntletTankAdvance(&w.collector),
        "opening collector fights in place without an uphill goal");
    Expect(GauntletDamagePriority(&w.ranged,&w.walkers[0])==5
        && GauntletDamagePriority(&w.ranged,&w.walkers[1])==5,
        "opening walkers share priority five without extra tiers");
    Expect(GauntletDamageOrder(&w.ranged,&w.walkers[0])==1
        && GauntletDamageOrder(&w.ranged,&w.walkers[1])==2
        && GauntletDamageOrder(&w.ranged,&w.walkers[2])==0
        && GauntletDamageOrder(&w.ranged,&w.protectors[0])==0,
        "opening damage order includes only the current-stage walkers");
    Expect(GauntletDamageOrder(&w.collector,&w.walkers[0])==0,
        "tank duties do not inherit damage walker order");
    Expect(!GauntletPermitsPull(&w.puller,&w.walkers[1])
        && !GauntletPermitsPull(&w.puller,&w.protectors[1]),
        "second wave stays closed while the first windwalker lives");
    w.collector.x=220; w.collector.y=1390; w.collector.z=43;
    Expect(!w.Slot(&w.puller,220,1394,43), "opening puller does not follow an uphill collector goal");
    w.collector.y=1383;
    Expect(!w.Slot(&w.puller,225,1380,45.38220f), "crossing the wall cannot bypass opening kills");
    for (size_t i=0; i<3; ++i)
    {
        Expect(GauntletAssignedTank(&w.puller,&w.walkers[i])==&w.collector
            && GauntletAssignedTank(&w.puller,&w.protectors[i])==&w.collector,
            "first three native pairs belong to receiving paladin");
    }
    Expect(GauntletAssignedTank(&w.collector,&w.walkers[3])==&w.puller,
        "fourth pair initially belongs to puller");
    for (size_t i=0; i<2; ++i)
    {
        w.walkers[i].combat=true; w.protectors[i].combat=true;
    }
    Expect(!w.Slot(&w.collector,225,1380,45.38220f), "opening combat alone cannot start the uphill route");
    Expect(!GauntletPermitsPull(&w.collector,&w.walkers[2])
        && !GauntletPermitsPull(&w.puller,&w.protectors[2]), "opening stage cannot admit third pair");
    w.walkers[0].alive=false;
    Expect(GauntletStage(&w.collector)==1, "first windwalker death opens wave two, not the uphill stage");
    Expect(GauntletPermitsPull(&w.puller,&w.walkers[1])
        && GauntletPermitsPull(&w.puller,&w.protectors[1])
        && GauntletPermitsPull(&w.collector,&w.walkers[1])
        && !GauntletPermitsPull(&w.puller,&w.walkers[2]),
        "first windwalker kill admits only the second wave for both advancing tanks");
    w.walkers[1].combat=w.protectors[1].combat=false;
    Expect(w.Slot(&w.collector,225,1380,45.38220f)
        && w.Slot(&w.puller,225,1380,45.38220f),
        "both tanks walk to the original near-side wave-two point after the first kill");
    w.collector.y=1390;
    Expect(w.Slot(&w.puller,w.collector.x,w.collector.y+4,w.collector.z),
        "second tank follows the advancing collector before the wall");
    partypos::Slot walking;
    for (Player* member : {&w.ranged,&w.healer})
        Expect(GauntletSlot(member,walking) && walking.x==w.collector.x
            && walking.y==w.collector.y+4 && walking.z==w.collector.z,
            "support walks four yards behind the collector instead of taking final uphill slots early");
    w.ranged.role=partypos::ROLE_MELEE;
    Expect(GauntletSlot(&w.ranged,walking) && walking.y==w.collector.y+4,
        "melee joins the same whole-raid walking approach");
    w.ranged.role=partypos::ROLE_RANGED;
    w.collector.y=1383;
    w.protectors[1].combat=true;
    Expect(w.Slot(&w.collector,225,1380,45.38220f),
        "second-wave engagement cannot skip the second windwalker kill gate");
    w.walkers[0].alive=true; w.walkers[1].alive=false;
    Expect(GauntletStage(&w.puller)==1, "other opening walker death alone cannot open third pair");
    for (unsigned mask = 0; mask < 16; ++mask)
    {
        w.walkers[0].alive = !(mask & 1); w.protectors[0].alive = !(mask & 2);
        w.walkers[1].alive = !(mask & 4); w.protectors[1].alive = !(mask & 8);
        bool const uphill = (mask & 5) == 5;
        bool const advance = (mask & 1) != 0;
        Expect(GauntletStage(&w.collector) == (uphill ? 2u : 1u),
            "only the two windwalker deaths control uphill progression");
        if (!uphill)
            for (Player* member : {&w.collector, &w.puller, &w.ranged, &w.healer})
            {
                partypos::Slot pending;
                bool const tank = member == &w.collector || member == &w.puller;
                Expect(GauntletAdvanceReady(member) == advance
                    && GauntletRunIn(member) == (advance && !tank)
                    && GauntletTankAdvance(member) == (advance && tank)
                    && GauntletPositionActive(member) == advance
                    && GauntletSlot(member, pending) == advance,
                    "the first windwalker kill releases every raid role, independently of protectors");
            }
    }
    w.protectors[0].alive=w.protectors[1].alive=true;
    w.FirstTwoDead();
    Expect(GauntletStage(&w.collector)==2 && w.Slot(&w.collector,236.619034f,1383.934814f,45.590046f),
        "both opening windwalkers dead move collector to fixed T");
    Expect(GauntletDamagePriority(&w.ranged,&w.walkers[2])==5
        && GauntletDamageOrder(&w.ranged,&w.walkers[2])==3
        && GauntletDamageOrder(&w.ranged,&w.walkers[3])==0,
        "third stage walker uses priority five with independent native order");
    Expect(w.Slot(&w.puller,30), "second tank opens third native pair while collector stays T");
    w.protectors[2].combat=true;
    Expect(w.Slot(&w.puller,236.619034f,1383.934814f,45.590046f), "either third actor entering combat returns puller to T");
    Creature eagle, warrior, unrelated;
    w.Setup(eagle,9001,GauntletEagle); w.Setup(warrior,9002,GauntletWarrior); w.Setup(unrelated,9003,NPC_TEMPEST);
    Expect(GauntletAssignedTank(&w.puller,&eagle)==&w.collector
        && GauntletAssignedTank(&w.puller,&warrior)==&w.collector, "reinforcements belong to receiver");
    Expect(!GauntletAssignedTank(&w.collector,&unrelated), "unrelated same-template enemy has no assignment");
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
    Expect(w.Slot(&w.collector, 236.619034f, 1383.934814f, 45.590046f) && w.Slot(&w.puller, 236.619034f, 1383.934814f, 45.590046f), "both tanks retain third point during cleanup");
    Expect(GauntletDamagePriority(&w.ranged, &reinforcement) == 5, "first backlog has cleanup priority");
    Expect(GauntletDamageOrder(&w.ranged,&reinforcement)==0
        && GauntletDamageOrder(&w.ranged,&w.walkers[2])==0,
        "reinforcement cleanup clears walker ordering");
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
    Expect(w.Slot(&w.collector, 236.619034f, 1383.934814f, 45.590046f), "collector stays at third point while fourth is opened");
    Expect(w.Slot(&w.puller, 40), "second tank first opens fourth pair");
    Expect(!GauntletPermitsPull(&w.puller, &w.tempest), "fourth handoff required before tempest pull");
    w.walkers[3].combat = true;
    Expect(w.Slot(&w.collector, 236.619034f, 1383.934814f, 45.590046f), "collector retains third pair collection point");
    Expect(w.Slot(&w.puller, 236.619034f, 1383.934814f, 45.590046f), "puller returns engaged fourth pair to collection point");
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
    Expect(GauntletDamagePriority(&w.ranged,&w.walkers[0])==-1
        && GauntletDamageOrder(&w.ranged,&w.walkers[0])==0,
        "route off disables scripted damage tier and order");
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
    World w; w.FirstTwoDead();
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
        Expect(HasObstacle(obstacles, w.walkers[i].guid) == (i >= 3), "walking stage permits only the next native walker");
        Expect(HasObstacle(obstacles, w.protectors[i].guid) == (i >= 3), "walking stage permits only the next native protector");
    }
    Expect(HasObstacle(obstacles, w.tempest.guid), "walking stage keeps tempest as an idle obstacle");
    Expect(HasObstacle(obstacles, lowPatrol.guid), "lower patrol with protector template remains obstacle");
    Expect(HasObstacle(obstacles, malacrassTempest.guid), "Malacrass tempest template remains obstacle");
    Expect(!GauntletPermitsPull(&w.healer, &w.walkers[2]), "non-tank never gets pull exception");
    w.walkers[2].cc = true;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[2].guid), "scheduled controlled spawn remains obstacle");
    w.walkers[2].cc = false; w.walkers[2].breakable = true;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[2].guid), "scheduled breakable control remains obstacle");
    w.walkers[2].breakable = false; w.walkers[2].root = true;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[2].guid), "scheduled rooted spawn remains obstacle");
    w.walkers[2].root = false; w.walkers[2].admitted = false;
    Expect(HasObstacle(pullback::LiveObstacles(&w.puller), w.walkers[2].guid), "scheduled spawn still requires attack admission");
    w.walkers[2].admitted = true; w.FirstTwoDead();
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
    World w; w.FirstTwoDead();
    w.ranged.y=1400;
    partypos::Slot slot, healerSlot;
    Expect(GauntletCasterSlot(&w.ranged,&w.collector,slot) && slot.x==219 && slot.y==1382
        && std::abs(slot.z-44.62169f)<0.001f, "unpassed wall sends ranged to fixed M");
    w.ranged.y=1383;
    Expect(GauntletCasterSlot(&w.ranged,&w.collector,slot)
        && std::abs(std::hypot(slot.x-223,slot.y-1357)-2)<0.001f
        && std::abs(slot.z-49.19143f)<0.001f, "passing wall selects fixed two-yard R circle");
    auto const initial=slot;
    w.ranged.y=1400; w.collector.x=500; w.collector.y=2000; w.collector.z=200;
    Expect(GauntletCasterSlot(&w.ranged,&w.collector,slot) && slot.x==initial.x && slot.y==initial.y,
        "wall latch and GUID slot survive collector motion and return across wall");
    w.healer.y=1383;
    Expect(GauntletCasterSlot(&w.healer,&w.collector,healerSlot)
        && std::hypot(healerSlot.x-slot.x,healerSlot.y-slot.y)>1,
        "different non-tank GUIDs receive separate stable slots");
    w.group.refs[2].member=&w.ranged; w.group.refs[3].member=&w.healer;
    Expect(GauntletCasterSlot(&w.ranged,&w.collector,slot) && slot.x==initial.x && slot.y==initial.y,
        "roster iteration order cannot rotate assigned R slot");
    for (uint32 role : {partypos::ROLE_MID,partypos::ROLE_RANGED,partypos::ROLE_HEALER})
    {
        w.ranged.role=role;
        Expect(GauntletRangedPosition(&w.ranged) && GauntletCasterSlot(&w.ranged,&w.collector,slot)
            && slot.role==role, "all support roles retain fixed positioning in opening stage");
    }
    partypos::terrainSafe=false;
    Expect(!GauntletCasterSlot(&w.ranged,&w.collector,slot), "fixed R still requires valid terrain");
    Expect(GauntletSlot(&w.ranged,slot) && slot.x==w.ranged.x && slot.y==w.ranged.y && slot.z==w.ranged.z,
        "failed fixed route holds current point");
    partypos::terrainSafe=true; pullback::admittedRoute=false;
    Expect(!GauntletCasterSlot(&w.ranged,&w.collector,slot), "failed native navigation cannot synthesize a fixed route");
}

static void RunInAndMemory()
{
    using namespace akilzon;
    World w; w.FirstTwoDead();
    partypos::Slot slot;
    w.ranged.role=partypos::ROLE_MELEE; w.ranged.y=1400;
    Expect(GauntletRunIn(&w.ranged) && GauntletRangedPosition(&w.ranged), "melee starts walking only after both pairs die");
    Expect(!GauntletRunIn(&w.collector) && !GauntletRangedPosition(&w.collector), "tank never owns non-tank run-in");
    Creature pursuer; w.Setup(pursuer,9200,GauntletWarrior);
    pursuer.victim=&w.ranged; w.ranged.attackers.insert(&pursuer);
    Expect(GauntletSlot(&w.ranged,slot) && slot.x==219 && slot.y==1382,
        "initial run-in takes priority over an off-tank return");
    w.ranged.x=223; w.ranged.y=1357; w.ranged.z=49.19143f+3.01f;
    Expect(GauntletRunIn(&w.ranged), "three-dimensional height outside three yards cannot finish run-in");
    w.ranged.z=49.19143f+3.0f;
    Expect(!GauntletRunIn(&w.ranged), "three-dimensional three-yard boundary latches arrival");
    w.ranged.x=300; w.ranged.y=1400; w.ranged.z=10;
    Expect(!GauntletRunIn(&w.ranged) && !GauntletRangedPosition(&w.ranged), "arrived melee stays entered after moving away");
    Expect(GauntletSlot(&w.ranged,slot) && slot.x==w.collector.x && slot.y==w.collector.y,
        "after run-in the pursued melee resumes receiver return");
    w.healer.y=1383; Expect(GauntletCasterSlot(&w.healer,&w.collector,slot), "support records wall passage");
    w.healer.y=1400;
    for (unsigned i=0;i<3;++i) Expect(GauntletStage(&w.collector)==2
        && !GauntletRunIn(&w.ranged) && GauntletCasterSlot(&w.healer,&w.collector,slot) && slot.y<1360,
        "repeated uphill stage queries preserve entered and wall-passed memory");
    w.FirstTwoDead();
    for (unsigned i=0;i<3;++i) Expect(GauntletStage(&w.collector)==2
        && !GauntletRunIn(&w.ranged) && GauntletCasterSlot(&w.healer,&w.collector,slot) && slot.y<1360,
        "third walker still alive preserves per-member route memory");
    w.collector.ai.route=false; Expect(GauntletStage(&w.collector)==0, "route off ends fixed-position episode");
    w.collector.ai.route=true;
    Expect(GauntletRunIn(&w.ranged) && GauntletCasterSlot(&w.healer,&w.collector,slot) && slot.y==1382,
        "a new enabled episode clears old entered and wall passage latches");
}

static void OpeningBurstOnly()
{
    using namespace akilzon;
    World w;
    Expect(!GauntletBurstTarget(&w.ranged,&w.walkers[0]), "idle opening walker cannot bypass threat wait");
    for (size_t i=0;i<w.walkers.size();++i)
    {
        w.walkers[i].engaged=w.protectors[i].engaged=true;
        Expect(GauntletBurstTarget(&w.ranged,&w.walkers[i])==(i<2), "burst bypass is limited to engaged first two walkers");
        Expect(!GauntletBurstTarget(&w.ranged,&w.protectors[i]), "protectors retain ordinary threat wait");
    }
    Creature add; w.Setup(add,9210,GauntletWarrior); add.engaged=true;
    w.tempest.engaged=true;
    Expect(!GauntletBurstTarget(&w.ranged,&add) && !GauntletBurstTarget(&w.ranged,&w.tempest), "reinforcements and Tempest cannot use opening bypass");
    Expect(w.walkers[0].threat.threats.empty() && GauntletBurstTarget(&w.ranged,&w.walkers[0]), "engaged opening walker bypass needs no tank threat");
    Map other; w.walkers[0].map=&other;
    Expect(!GauntletBurstTarget(&w.ranged,&w.walkers[0]), "same database GUID in another map cannot bypass");
    w.walkers[0].map=&w.map;
    Expect(!GauntletBurstTarget(nullptr,&w.walkers[0]) && !GauntletBurstTarget(&w.ranged,nullptr)
        && !GauntletBurstTarget(&w.ranged,&w.healer), "invalid or player targets cannot bypass");
    w.FirstTwoDead();
    Expect(!GauntletBurstTarget(&w.ranged,&w.walkers[0]), "stage two closes opening burst exception");
    World disabled; disabled.collector.ai.route=false; disabled.walkers[0].engaged=true;
    Expect(!GauntletBurstTarget(&disabled.ranged,&disabled.walkers[0]), "disabled route closes opening burst exception");
}

static void HalfBacklogRelease()
{
    using namespace akilzon;
    for (size_t count=1;count<=5;++count)
    {
        World w;
        std::array<Creature,5> backlog;
        for(size_t i=0;i<count;++i)
        {
            w.Setup(backlog[i],uint32(9500+i),i%2?GauntletWarrior:GauntletEagle);
            backlog[i].elite=false; w.collector.attackers.insert(&backlog[i]);
        }
        Expect(GauntletStage(&w.collector)==1 && !GauntletMemory(&w.collector).captured,
            "opening reinforcement presence cannot freeze backlog early");
        w.FirstTwoDead(); w.walkers[2].combat=true;
        Expect(GauntletStage(&w.collector)==2 && !GauntletMemory(&w.collector).captured,
            "engaged but living third walker cannot trigger cleanup capture");
        w.walkers[2].alive=false;
        Expect(GauntletStage(&w.collector)==3 && GauntletMemory(&w.collector).firstReinforcementCount==count,
            "third walker death freezes exactly the current reinforcement batch");
        size_t const required=(count+1)/2;
        for(size_t i=0;i+1<required;++i)backlog[i].alive=false;
        Expect(GauntletStage(&w.collector)==3, "one kill below ceil-half leaves fourth pair closed");
        Creature later; w.Setup(later,9599,GauntletWarrior); later.elite=false;
        w.collector.attackers.insert(&later);
        backlog[required-1].alive=false;
        Expect(GauntletStage(&w.collector)==4, "ceil-half kills release without requiring later arrivals or all survivors dead");
        Expect(GauntletMemory(&w.collector).firstReinforcementCount==count,
            "later recurring reinforcement does not enlarge frozen quota");
    }
}

static void RealRouteSafety()
{
    using namespace akilzon;
    World w;
    w.collector.x=30; w.ranged.x=30; w.ranged.y=20;
    partypos::Slot slot{w.ranged.guid,w.ranged.role,60,20,0};
    std::vector<pullback::Point> checked{{999,999,999}};
    pullback::FailureDetails failure;
    pullback::checkedRoute={{30,20,0},{30,0,0},{60,20,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot,&checked,&failure) && checked.size()==3 && checked[1].y==0,
        "reinforcement lane crossing keeps the complete native approved route");
    pullback::checkedRoute={{30,20,0},{40,30,0},{60,20,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot,&checked,&failure) && checked.size()==3 && checked[1].y==30,
        "accepted bent path is returned intact rather than a direct endpoint");
    w.ranged.y=2; slot.x=30; slot.y=20; pullback::checkedRoute.clear();
    Expect(GauntletRouteAllowed(&w.ranged,slot), "fixed route may leave the old reinforcement corridor");
    pullback::checkedRoute={{30,2,0},{30,8,0},{30,7,0},{30,20,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot), "native approved bends may approach a reinforcement lane again");
    pullback::checkedRoute={{30,2,0},{30,12,0},{30,9,0},{30,20,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot), "native approved path may cross a reinforcement lane after leaving it");
    pullback::checkedRoute={{30,2,0},{30,10,0},{30,9.97f,0},{30,20,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot), "small bends are authorized by the native path gate");
    pullback::checkedRoute={{30,2,0},{30,20.6f,0}}; checked={{999,999,999}};
    Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked) && checked.empty(), "wrong navigation endpoint clears caller output");
    pullback::checkedRoute={{30,2,0},{30,20.5f,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot,&checked) && checked.back().y==20.5f, "half-yard endpoint tolerance preserves actual checked endpoint");
    pullback::checkedRoute.clear(); pullback::emptyPath=true; checked={{999,999,999}};
    Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked) && checked.empty(), "empty checked navigation never authorizes movement");
    pullback::emptyPath=false;
    for (uint32 flags : {PATHFIND_NOPATH,PATHFIND_SHORTCUT,PATHFIND_NOT_USING_PATH,PATHFIND_SHORT})
    {
        pullback::navFlags=flags; checked={{999,999,999}};
        Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked,&failure) && checked.empty()
            && failure.reason && std::strcmp(failure.reason,"navmesh")==0, "ranged rejects failed and unproven shortcut navigation");
    }
    pullback::navFlags=PATHFIND_NORMAL; pullback::admittedRoute=false;
    Expect(!GauntletRouteAllowed(&w.ranged,slot), "failed navigation calculation cannot produce a side route");
    pullback::admittedRoute=true; partypos::hazardSafe=false; checked={{999,999,999}};
    Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked,&failure) && checked.empty()
        && failure.reason && std::strcmp(failure.reason,"hazard-route")==0, "floor hazard rejection is propagated and clears route output");
}

static void HumanLeaderAutomaticEntry()
{
    using namespace akilzon;
    World w;
    w.healer.botControlled=false;
    w.group.leaderGuid=w.healer.GetObjectGuid();
    w.collector.ai.route=false;
    w.map.instance.phase=NOT_STARTED;
    partypos::Slot slot;
    Expect(GauntletHumanLeader(&w.ranged)==&w.healer && GauntletStage(&w.ranged)==0
        && !GauntletFollowLeader(&w.ranged), "human leader alone cannot activate an event that has not started");
    Expect(!GauntletRangedPosition(&w.ranged)
        && !GauntletPositionActive(&w.ranged) && !GauntletSlot(&w.ranged,slot),
        "pre-event human group receives no automatic mount or mechanic positioning");
    w.map.instance.phase=IN_PROGRESS;
    Expect(GauntletStage(&w.ranged)==1 && !GauntletFollowLeader(&w.ranged),
        "event enables human-led group even with bot paladin route strategy off");
    Expect(!GauntletSlot(&w.ranged,slot),
        "human-led support also waits for both complete opening pairs");
    w.map.players.erase(w.healer.guid);
    w.healer.guid=50; w.healer.tank=true; w.healer.classId=CLASS_PALADIN;
    w.map.players[w.healer.guid]=&w.healer; w.group.leaderGuid=w.healer.GetObjectGuid();
    Expect(GauntletTank(&w.ranged)==&w.collector,
        "lower-GUID human paladin cannot displace the receiving bot paladin");
    w.collector.alive=false;
    Expect(GauntletFollowLeader(&w.ranged)==&w.healer,
        "dead bot paladin no longer suppresses opening human follow");
    w.collector.alive=true; w.collector.teleport=true;
    Expect(GauntletFollowLeader(&w.ranged)==&w.healer,
        "teleporting bot paladin no longer suppresses opening human follow");
}

static void HumanLeaderFollowAndRelease()
{
    using namespace akilzon;
    World w;
    w.healer.botControlled=false; w.group.leaderGuid=w.healer.GetObjectGuid();
    w.collector.classId=1; w.collector.ai.route=false;
    partypos::Slot slot;
    w.healer.x=230; w.healer.y=1390; w.healer.z=45;
    for (size_t i=0; i<2; ++i)
    { w.walkers[i].combat=true; w.protectors[i].combat=true; }
    Expect(GauntletStage(&w.collector)==1 && !GauntletTankAdvance(&w.collector)
        && !GauntletSlot(&w.collector,slot) && !GauntletSlot(&w.ranged,slot),
        "engaging all opening actors cannot trigger human-follow or uphill movement");
    w.walkers[0].alive=false;
    w.protectors[0].combat=w.protectors[1].combat=false;
    Expect(GauntletStage(&w.ranged)==1 && GauntletPositionActive(&w.ranged)
        && GauntletSlot(&w.ranged,slot) && GauntletTankAdvance(&w.collector),
        "human-led tanks and support advance together after the first windwalker kill");
    w.FirstTwoDead();
    w.map.loaded.erase(w.walkers[1].guid);
    Expect(GauntletStage(&w.collector)==1 && w.Slot(&w.collector,225,1380,45.38220f),
        "unknown second windwalker keeps the walking approach, not the final uphill stage");
    w.map.loaded[w.walkers[1].guid]=&w.walkers[1];
    Expect(GauntletStage(&w.collector)==2 && GauntletTankAdvance(&w.collector)
        && w.Slot(&w.collector,236.619034f,1383.934814f,45.590046f),
        "two confirmed windwalker deaths release human-led tank despite live protectors");
    Expect(GauntletSlot(&w.ranged,slot) && GauntletRangedPosition(&w.ranged),
        "support starts the walking route after the same kill gate");
}

static void HumanLeaderUnknownSpawnAndValidity()
{
    using namespace akilzon;
    World w;
    w.collector.classId=1; w.collector.ai.route=false;
    w.healer.botControlled=false; w.group.leaderGuid=w.healer.GetObjectGuid();
    w.walkers[0].combat=w.protectors[0].combat=w.walkers[1].combat=true;
    uint32 const fourth=w.protectors[1].guid;
    w.map.loaded.erase(fourth);
    Expect(GauntletFollowLeader(&w.ranged)==&w.healer,
        "unloaded fourth actor without death evidence keeps human follow active");
    w.map.persistent.respawns[fourth]=time(nullptr)-1;
    Expect(GauntletFollowLeader(&w.ranged)==&w.healer,
        "expired respawn marker cannot release unknown opening actor");
    w.map.persistent.respawns[fourth]=time(nullptr)+86400;
    w.map.loaded[fourth]=&w.protectors[1];
    Expect(GauntletFollowLeader(&w.ranged)==&w.healer,
        "loaded idle actor overrides stale future respawn death marker");
    w.map.loaded.erase(fourth);
    Expect(!GauntletFollowLeader(&w.ranged) && GauntletMemory(&w.ranged).firstPairsEngaged,
        "future native death marker plus other engaged actors releases and latches follow");

    World invalid;
    invalid.collector.classId=1; invalid.collector.ai.route=false;
    invalid.healer.botControlled=false; invalid.group.leaderGuid=invalid.healer.GetObjectGuid();
    invalid.healer.alive=false;
    Expect(!GauntletHumanLeader(&invalid.ranged) && !GauntletFollowLeader(&invalid.ranged)
        && GauntletStage(&invalid.ranged)==0, "dead human leader cannot enable automatic stage or follow");
    invalid.healer.alive=true; invalid.healer.teleport=true;
    Expect(!GauntletHumanLeader(&invalid.ranged) && !GauntletFollowLeader(&invalid.ranged),
        "teleporting human leader is ineligible");
    invalid.healer.teleport=false; invalid.healer.world=false;
    Expect(!GauntletHumanLeader(&invalid.ranged), "map player lookup excludes out-of-world human leader");
    invalid.healer.world=true;
    Map other; invalid.healer.map=&other;
    Expect(!GauntletHumanLeader(&invalid.ranged), "human leader on another map is ineligible");
    invalid.healer.map=&invalid.map; invalid.healer.botControlled=true;
    Expect(!GauntletHumanLeader(&invalid.ranged) && !GauntletFollowLeader(&invalid.ranged)
        && GauntletStage(&invalid.ranged)==0,
        "bot leader cannot use human-follow or route-off automatic stage");
    invalid.collector.ai.route=true;
    Expect(GauntletStage(&invalid.ranged)==1 && !GauntletFollowLeader(&invalid.ranged),
        "bot leader retains ordinary route-enabled fixed-point behavior");
}

static void BlizzardGroundPoint()
{
    using namespace akilzon;
    World w;
    sServerFacade.spells.rows={{10,{10,4,{14,0,0}}},{27085,{27085,4,{14,0,0}}},{999,{999,4,{14,0,0}}}};
    sSpellRangeStore.rows={{4,{4,0,30,0}}};
    sSpellRadiusStore.rows={{14,{14,8}}};
    sSpellMgr.roots={{27085,10}};
    Player* bot=&w.ranged;
    bot->x=100; bot->y=200; bot->z=10;
    float x=132,y=200,z=10;
    GauntletGroundPoint(bot,10,x,y,z);
    Expect(std::abs(x-129.5f)<0.001f && y==200 && z==10
        && std::hypot(x-132,y-200)<=8,
        "thirty-two-yard Blizzard centre moves to twenty-nine-point-five while covering original pack");
    Expect(bot->spellRangeModCalls==1 && bot->spellRadiusModCalls==1
        && bot->spellModConsumed==0 && bot->lastModSpellId==10,
        "range and radius use this spell's non-consuming modifier probes");
    x=128; GauntletGroundPoint(bot,10,x,y,z);
    Expect(x==128 && y==200 && z==10, "in-range twenty-eight-yard centre stays unchanged");
    x=138.01f; GauntletGroundPoint(bot,10,x,y,z);
    Expect(x==138.01f && y==200 && z==10, "centre beyond thirty-eight yards cannot move beyond effect coverage");
    x=132; GauntletGroundPoint(bot,27085,x,y,z);
    Expect(std::abs(x-129.5f)<0.001f && bot->lastModSpellId==27085,
        "high Blizzard rank follows root ten with its own spell modifier id");
    unsigned const beforeNonBlizzard=bot->spellRangeModCalls;
    x=132; GauntletGroundPoint(bot,999,x,y,z);
    Expect(x==132 && y==200 && z==10 && bot->spellRangeModCalls==beforeNonBlizzard,
        "other ground spell keeps its original point and modifiers untouched");
    GauntletGroundPoint(bot,9999,x,y,z);
    Expect(x==132 && y==200 && z==10, "missing spell record cannot move the point");
    w.collector.ai.route=false;
    GauntletGroundPoint(bot,10,x,y,z);
    Expect(x==132 && y==200 && z==10 && bot->spellRangeModCalls==beforeNonBlizzard,
        "outside enabled gauntlet the Blizzard point stays unchanged");
    w.collector.ai.route=true;
    partypos::terrainSafe=false;
    GauntletGroundPoint(bot,10,x,y,z);
    Expect(x==132 && y==200 && z==10, "failed near-side terrain leaves every output coordinate untouched");
    partypos::terrainSafe=true;
    bot->spellRangeFlat=6;
    GauntletGroundPoint(bot,10,x,y,z);
    Expect(x==132 && y==200 && z==10, "range extension keeps an already legal thirty-two-yard centre");
    bot->spellRangeFlat=-5;
    GauntletGroundPoint(bot,10,x,y,z);
    Expect(std::abs(x-124.5f)<0.001f && y==200 && z==10,
        "range reduction moves the point to the modified twenty-four-point-five range");
    bot->spellRangeFlat=0; bot->spellRadiusFlat=-6;
    x=132; GauntletGroundPoint(bot,10,x,y,z);
    Expect(x==132 && y==200 && z==10, "reduced radius refuses a shift that loses original centre coverage");
    bot->spellRadiusFlat=4;
    x=140; GauntletGroundPoint(bot,10,x,y,z);
    Expect(std::abs(x-129.5f)<0.001f && y==200 && z==10,
        "increased radius permits covering a forty-yard centre from the legal near side");
    bot->spellRadiusFlat=0;
    partypos::terrainAt=[](float reference,float,float,float& height) { height=reference+8; return true; };
    x=132; GauntletGroundPoint(bot,10,x,y,z);
    Expect(x==132 && y==200 && z==10,
        "terrain height that puts original centre outside three-dimensional radius rejects the shift");
    partypos::terrainAt={};
    Expect(bot->spellModConsumed==0, "all helper measurements preserve finite spell modifier charges");
}

static void DefaultMarginKeepsNativeAggro()
{
    using namespace akilzon;
    World w; w.FirstTwoDead();
    Creature& fourth = w.walkers[3];
    fourth.x=30; fourth.attackDistance=19;
    w.map.nearby.push_back(&fourth);
    sPlayerbotAIConfig.combatMoveSafetyMargin=5;
    pullback::FailureDetails failure;
    std::vector<pullback::Point> checked;
    for (Player* bot : {&w.collector,&w.ranged})
    {
        auto obstacles=pullback::LiveObstacles(bot);
        Expect(obstacles.size()==1 && obstacles[0].sourceGuid==fourth.guid && obstacles[0].radius==20,
            "default five-yard setting keeps native nineteen plus one for both gauntlet movement roles");
        partypos::Slot slot{bot->guid,bot->role,60,0,0};
        pullback::checkedRoute.clear();
        Expect(!GauntletRouteAllowed(bot,slot,&checked,&failure) && checked.empty()
            && failure.reason && std::strcmp(failure.reason,"idle-route")==0 && failure.sourceGuid==fourth.guid,
            "reduced tactical padding still rejects crossing unopened fourth pair's twenty-yard obstacle");
        pullback::checkedRoute={{0,0,0},{0,21.78f,0},{60,21.78f,0},{60,0,0}};
        Expect(GauntletRouteAllowed(bot,slot,&checked) && checked.size()==4,
            "native-safe twenty-one-point-seven-eight-yard detour survives default configuration");
    }
    w.collector.ai.route=false; w.ranged.combat=true;
    auto obstacles=pullback::LiveObstacles(&w.ranged);
    Expect(obstacles.size()==1 && obstacles[0].radius==24,
        "ordinary combat preserves native nineteen plus configured five-yard padding");
    partypos::Slot slot{w.ranged.guid,w.ranged.role,60,0,0};
    Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked,&failure) && checked.empty()
        && failure.reason && std::strcmp(failure.reason,"idle-route")==0,
        "ordinary combat still rejects the same detour inside its twenty-four-yard obstacle");
}

static void NoncombatIdleRouteSafety()
{
    using namespace akilzon;
    World w; w.FirstTwoDead();
    w.collector.x=30; w.ranged.x=30; w.ranged.y=20;
    Creature idle; w.Setup(idle,9300,NPC_PROTECTOR); idle.x=55; idle.y=20; idle.attackDistance=7.25f;
    w.map.nearby.push_back(&idle); sPlayerbotAIConfig.combatMoveSafetyMargin=1.75f;
    auto obstacles=pullback::LiveObstacles(&w.ranged);
    Expect(!w.ranged.IsInCombat() && obstacles.size()==1 && std::abs(obstacles[0].radius-8.25f)<0.001f,
        "noncombat gauntlet ranged scan retains native aggro distance plus tactical one-yard margin");
    pullback::admittedTarget=&idle;
    Expect(HasObstacle(pullback::LiveObstacles(&w.ranged),idle.guid), "ordinary admitted attack target cannot exempt a ranged idle-add route");
    partypos::Slot slot{w.ranged.guid,w.ranged.role,80,20,0};
    pullback::FailureDetails failure;
    std::vector<pullback::Point> checked{{999,999,999}};
    Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked,&failure) && checked.empty()
        && failure.reason && std::strcmp(failure.reason,"idle-route")==0 && failure.sourceGuid==idle.guid,
        "safe endpoint across an idle creature is refused by the production full-path gate");
    pullback::admittedTarget=nullptr; pullback::stateOwner=&w.collector;
    pullback::cached.scanned=1; pullback::cached.routesKnown=true; pullback::cached.obstacles.clear();
    Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked,&failure) && checked.empty()
        && failure.reason && std::strcmp(failure.reason,"idle-route")==0 && failure.sourceGuid==idle.guid,
        "active owner with an empty old cache cannot hide a fresh idle add from ranged live route checks");
    pullback::stateOwner=nullptr;
    pullback::checkedRoute={{30,20,0},{30,35,0},{80,35,0},{80,20,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot,&checked) && checked.size()==4,
        "checked detour outside native idle aggro circle remains usable");
    pullback::checkedRoute.clear();
    Expect(pullback::MoveAllowed(&w.ranged,80,20,0,&checked,false,&idle), "explicit permitted target keeps its existing targeted pull exception");
    idle.combat=true;
    Expect(pullback::LiveObstacles(&w.ranged).empty(), "already fighting creature is not classified as an idle add");
    w.ranged.role=partypos::ROLE_MELEE;
    GauntletMemory(&w.ranged).entered.insert(w.ranged.guid);
    idle.combat=false; pullback::admittedTarget=nullptr;
    Expect(pullback::LiveObstacles(&w.ranged).empty(), "ordinary noncombat melee keeps original scan behavior");
    w.ranged.role=partypos::ROLE_RANGED; sPlayerbotAIConfig.combatMoveSafetyEnabled=false;
    Expect(HasObstacle(pullback::LiveObstacles(&w.ranged),idle.guid), "gauntlet ranged idle checks cannot be disabled by ordinary combat movement configuration");
}

static void TempestFixedPositions()
{
    using namespace akilzon;
    World w; w.ThirdDead();
    partypos::Slot slot;
    Expect(GauntletStage(&w.ranged)==4 && GauntletRangedPosition(&w.ranged)
        && GauntletCasterSlot(&w.ranged,&w.collector,slot)
        && std::abs(std::hypot(slot.x-223,slot.y-1357)-2)<0.001f,
        "fourth pair handoff keeps R circle at two yards");
    w.DeliverFourth();
    Expect(GauntletFourthDelivered(&w.ranged) && GauntletCasterSlot(&w.ranged,&w.collector,slot)
        && std::abs(std::hypot(slot.x-223,slot.y-1357)-1)<0.001f,
        "secured fourth handoff contracts support circle to one yard");
    w.tempest.combat=w.tempest.engaged=true; w.tempest.victim=&w.puller;
    w.tempest.threat.threats[&w.puller]=5000; w.collector.attackers.insert(&w.tempest);
    Expect(GauntletSlot(&w.ranged,slot) && GauntletRangedPosition(&w.ranged)
        && std::abs(std::hypot(slot.x-223,slot.y-1357)-1)<0.001f,
        "Tempest-only combat preserves fixed R positioning without radial fallback");
    sObjectMgr.data[GauntletTempest]={568,259,1375,49.32108f};
    w.puller.combinedCombatReach=12;
    Expect(w.Slot(&w.puller,243,1375,49.32108f) && w.puller.combinedReachCalls==1,
        "Tempest melee stop offsets fixed B by half combined combat reach");
    w.puller.combinedCombatReach=20;
    Expect(w.Slot(&w.puller,239,1375,49.32108f), "bear model reach moves stop point so mob still reaches B");
    partypos::terrainSafe=false;
    Expect(!GauntletAdvanceSlot(&w.puller,slot), "Tempest stop point retains terrain gate");
}

static void RangedExecutorUsesCheckedPath()
{
    World w; w.FirstTwoDead(); w.collector.x=30; w.ranged.x=30; w.ranged.y=20;
    partypos::Slot slot{w.ranged.guid,w.ranged.role,60,20,0};
    pullback::checkedRoute={{30,20,0},{40,30,0},{60,20,0}};
    pullback::admissionCalls=0; encounterposition::mechanics::launches=0;
    Expect(ExecuteMechanic(&w.ranged,&w.ranged.ai,slot) && w.ranged.motion.pathMoves==1,
        "ranged mechanic launches exactly one native MovePath");
    Expect(w.ranged.motion.movedPath.size()==3 && w.ranged.motion.movedPath[1].x==40
        && w.ranged.motion.movedPath[1].y==30 && encounterposition::mechanics::launches==0,
        "executor runs the admitted bend without generic MoveToPoint rewriting");
    Expect(w.ranged.motion.movedPath.size()==pullback::checkedRoute.size()
        && std::equal(w.ranged.motion.movedPath.begin(),w.ranged.motion.movedPath.end(),pullback::checkedRoute.begin(),
            [](G3D::Vector3 const& a,pullback::Point const& b) { return a.x==b.x && a.y==b.y && a.z==b.z; })
        && w.ranged.motion.forcedMode==FORCED_MOVEMENT_RUN,
        "every executed coordinate equals the admitted path and keeps native run mode");
    Expect(ExecuteMechanic(&w.ranged,&w.ranged.ai,slot) && w.ranged.motion.pathMoves==1,
        "continuing ranged spline is not launched a second time");
    w.ranged.movespline->finalized=true; w.ranged.ai.canMove=false;
    unsigned const calls=pullback::admissionCalls;
    Expect(!ExecuteMechanic(&w.ranged,&w.ranged.ai,slot) && pullback::admissionCalls==calls,
        "controlled ranged cannot request a checked move");
    w.ranged.ai.canMove=true; w.ranged.casting=true;
    Expect(!ExecuteMechanic(&w.ranged,&w.ranged.ai,slot) && pullback::admissionCalls==calls && w.ranged.ai.interrupts==0,
        "ordinary ranged cast keeps its movement gate and is not interrupted");
    w.ranged.ai.interruptAllowed=true;
    Expect(ExecuteMechanic(&w.ranged,&w.ranged.ai,slot) && w.ranged.motion.pathMoves==2 && w.ranged.ai.interrupts==1,
        "permitted mechanic cast interruption occurs only after the checked path launches");
    w.ranged.movespline->finalized=true; w.ranged.casting=false; w.ranged.auras.insert(29768);
    unsigned const beforeFloor=pullback::admissionCalls;
    Expect(!ExecuteMechanic(&w.ranged,&w.ranged.ai,slot) && pullback::admissionCalls==beforeFloor,
        "existing floor owner aura prevents the ranged executor from starting");
    w.ranged.auras.clear(); w.ranged.x=slot.x; w.ranged.y=slot.y;
    Expect(!ExecuteMechanic(&w.ranged,&w.ranged.ai,slot) && w.ranged.motion.holds==1,
        "arrived ranged holds its position without submitting a movement path");
}

static void MovementDoesNotConsumeThreatTick()
{
    using namespace encounterposition::mechanics;
    World w; w.FirstTwoDead();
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
    World healer; healer.collector.ai.route = false;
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
    OpeningBurstOnly();
    RunInAndMemory();
    HalfBacklogRelease();
    RealRouteSafety();
    HumanLeaderAutomaticEntry();
    HumanLeaderFollowAndRelease();
    HumanLeaderUnknownSpawnAndValidity();
    BlizzardGroundPoint();
    DefaultMarginKeepsNativeAggro();
    NoncombatIdleRouteSafety();
    TempestFixedPositions();
    RangedExecutorUsesCheckedPath();
    MovementDoesNotConsumeThreatTick();
    std::cout << "Eagle gauntlet stages: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
