// Production functions are injected verbatim by test_eagle_gauntlet_stages.py.
// Stubs control world state, native spawn lookup, roster, threat and grid search.
#include "playerbot/TargetRulePolicy.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <functional>
#include <optional>
#include <list>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using uint8 = std::uint8_t;
using uint32 = std::uint32_t;
using uint64 = std::uint64_t;
using int32 = std::int32_t;
constexpr uint32 CLASS_WARRIOR = 1, CLASS_PALADIN = 2, CLASS_DRUID = 11;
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
constexpr uint32 SPELL_AURA_MOUNTED = 78;
constexpr int DIST_CALC_NONE = 0;
enum class BotState { BOT_STATE_COMBAT };
constexpr uint32 MAX_EFFECT_INDEX = 3;
enum SpellModOp { SPELLMOD_RANGE = 5, SPELLMOD_RADIUS = 6 };
// Only fields used by the extracted helper; names and element types match
// DBCStructure.h. DBC 10 and 27085 use range 4 (30) and radius 14 (8).
struct SpellEntry
{
    uint32 Id = 0, rangeIndex = 0, EffectRadiusIndex[MAX_EFFECT_INDEX] = {};
    uint32 EffectApplyAuraName[MAX_EFFECT_INDEX] = {};
};
enum CurrentSpellTypes
{
    CURRENT_MELEE_SPELL,
    CURRENT_GENERIC_SPELL,
    CURRENT_CHANNELED_SPELL,
    CURRENT_AUTOREPEAT_SPELL
};
struct Spell { SpellEntry* m_spellInfo = nullptr; };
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
    uint32 GetNextSpellInChain(uint32 id) const { return id == 26573 ? 27173 : 0; }
} sSpellMgr;
namespace WorldTimer { uint32 getMSTime() { return 10000; } uint32 getMSTimeDiff(uint32 a,uint32 b) { return b-a; } }
enum class MovementOwner { Mechanic, BossMechanic, Formation };
constexpr uint32 UNIT_STAT_PROPELLED = 1, UNIT_STAT_CHASE = 2, UNIT_STAT_FOLLOW = 4;
constexpr uint32 UNIT_STAT_CHASE_MOVE = 8, UNIT_STAT_FOLLOW_MOVE = 16;
constexpr uint32 IDLE_MOTION_TYPE = 0, MOVE_RUN = 0, MOVE_RUN_BACK = 1;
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
        Vector3 operator+(Vector3 const& rhs) const { return {x+rhs.x, y+rhs.y, z+rhs.z}; }
        Vector3 operator*(float value) const { return {x*value, y*value, z*value}; }
        float length() const { return std::sqrt(squaredLength()); }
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
    MovementOwner requested = MovementOwner::Formation;
    bool canChange = true, reserveAllowed = true, launchAllowed = true;
    unsigned splineLaunches = 0;
    bool navmesh = false, complete = false;
    MovementOwner RequestedBotMovementOwner() const { return requested; }
    bool CanChangeMovement() const { return canChange; }
    bool ReserveBotMovement(MovementOwner) const { return reserveAllowed; }
    uint32 GetCurrentMovementGeneratorType() const { return IDLE_MOTION_TYPE; }
    void Clear(bool, bool) {}
    void MoveIdle() {}
    void AdoptBotSpline() { owned = true; }
    struct MovementScope
    {
        MotionMaster& motion;
        MovementOwner previous;
        MovementScope(MotionMaster& m, MovementOwner owner) : motion(m), previous(m.requested) { m.requested = owner; }
        ~MovementScope() { motion.requested = previous; }
    };
    unsigned holds = 0, stops = 0, pathMoves = 0, nativePathMoves = 0;
    uint32 forcedMode = 0;
    Spline* spline = nullptr;
    std::vector<G3D::Vector3> movedPath;
    void MovePath(std::vector<G3D::Vector3> const& path, uint32 forced, bool, bool)
    {
        ++pathMoves; ++nativePathMoves; movedPath = path; forcedMode = forced;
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
    Spline unitSpline;
    Spline* movespline = &unitSpline;
    uint32 guid = 0, entry = 0;
    bool player = false, alive = true, world = true, combat = false;
    bool cc = false, breakable = false, root = false, admitted = true, engaged = false, star = false;
    unsigned ignoreMode = 0;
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
    Spell* currentSpells[4] = {};
    Spell* GetCurrentSpell(CurrentSpellTypes slot) { return currentSpells[slot]; }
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
    bool IsWithinDistInMap(Unit const* other, float range) const { return GetDistance(other) <= range; }
    float GetDistance(float px, float py, float pz, int = DIST_CALC_NONE) const
    { return (x-px)*(x-px)+(y-py)*(y-py)+(z-pz)*(z-pz); }
    float GetPositionZ() const { return z; }
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    bool IsWithinDist3d(float px, float py, float pz, float range) const
    { return (x-px)*(x-px)+(y-py)*(y-py)+(z-pz)*(z-pz) <= range*range; }
    float GetAttackDistance(Player*) const { return attackDistance; }
};
namespace ai
{
    struct PossibleAttackTargetsValue
    {
        static bool ProtectStar(Unit* unit, Player*) { return unit->star; }
        static bool ProtectBreakableCC(Unit* unit, Player*) { return unit->breakable; }
        static targetpolicy::IgnoreMode IgnoreModeOf(Unit* unit)
        { return unit ? targetpolicy::FromStorage(unit->ignoreMode) : targetpolicy::IgnoreMode::None; }
    };
}
struct Pet : Unit {};
using WorldObject = Unit;
struct Creature : Unit
{
    struct CombatManager { bool IsInEvadeMode() const { return evading; } bool evading = false; } combatManager;
    CombatManager const& GetCombatManager() const { return combatManager; }
    bool elite = true;
    uint32 GetDbGuid() const { return guid; }
    bool IsElite() const { return elite; }
};
struct DynamicObject : Unit
{
    float radius = 8;
    uint32 duration = 8000;
    float GetRadius() const { return radius; }
    uint32 GetDuration() const { return duration; }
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
    ObjectGuid leaderGuid, mainTankGuid, skull;
    ObjectGuid GetMainTankGuid() const { return mainTankGuid; }
    ObjectGuid GetTargetIcon(int) { return skull; }
    ObjectGuid const& GetLeaderGuid() const { return leaderGuid; }
    std::array<GroupReference, 4> refs;
    GroupReference* GetFirstMember() { return &refs[0]; }
    uint32 GetId() const { return id; }
    bool IsMember(ObjectGuid guid);
};
struct PlayerbotAI
{
    Player* controlled = nullptr;
    unsigned mountRequests = 0;
    std::function<bool()> mountAction;
    Player* GetBot() const { return controlled; }
    template<class E> bool DoSpecificAction(char const*, E const&, bool)
    { ++mountRequests; return mountAction ? mountAction() : false; }
    void Unmount();
    struct Context
    {
        template<class T> struct Value { void Set(T const&) {} void Reset() {} };
        template<class T> Value<T>* GetValue(char const*) { static Value<T> value; return &value; }
    } context;
    Context* GetAiObjectContext() { return &context; }
    bool route = true, canMove = true, interruptAllowed = false, jumping = false;
    unsigned interrupts = 0;
    static bool IsTank(Player* player);
    static bool IsHeal(Player* player);
    bool HasStrategy(char const*, BotState) const { return route; }
    bool IsMelee(Player*) const;
    bool CanMove() const { return canMove; }
    bool IsJumping() const { return jumping; }
};
struct Player : Unit
{
    Player() { player = true; motion.spline = &spline; ai.controlled = this; }
    bool hasUnitState(uint32) const { return false; }
    void clearUnitState(uint32) {}
    void* GetTransport() const { return nullptr; }
    bool IsFlying() const { return false; }
    bool IsLevitating() const { return false; }
    bool IsHovering() const { return false; }
    float GetSpeed(uint32) const { return 7; }
    void SetFacingToObject(WorldObject*) {}
    bool IsGameMaster() const { return gm; }
    bool gm = false, mounted = false;
    bool IsMounted() const { return mounted; }
    bool IsMoving() const { return !movespline->Finalized(); }
    bool tank = false, teleport = false, casting = false, botControlled = true;
    uint32 classId = 1, instanceId = 0, role = 1;
    Group* group = nullptr;
    PlayerbotAI ai;
    Pet* pet = nullptr;
    std::map<uint32, DynamicObject*> dynamicObjects;
    DynamicObject* GetDynObject(uint32 rank)
    {
        auto const found = dynamicObjects.find(rank);
        return found == dynamicObjects.end() ? nullptr : found->second;
    }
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
    bool isRealPlayer() const { return !botControlled; }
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
void PlayerbotAI::Unmount() { controlled->mounted = false; }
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
    bool HasAkilzonRain() const { return false; }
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
    unsigned creatureReads = 0;
    Creature* GetCreature(uint32 guid)
    { ++creatureReads; auto const it = loaded.find(guid); return it == loaded.end() ? nullptr : it->second; }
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
    std::list<Unit*> patrols;
    unsigned patrolQueries = 0;
    std::list<Unit*> ScanHostiles(Player*, float) { ++patrolQueries; return patrols; }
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
    bool SafeFromHazards(Player*, float, float) { return hazardSafe; }
}
bool PlayerbotAI::IsHeal(Player* p) { return p->role == partypos::ROLE_HEALER; }
bool Map::IsInLineOfSight(float x1,float y1,float z1,float x2,float y2,float z2,bool ignoreM2Model)
{
    losProbes.push_back({x1,y1,z1,x2,y2,z2,ignoreM2Model});
    return (ignoreM2Model ? nativeLineOfSight : legacyLineOfSight)
        && partypos::lineOfSight && (!partypos::losAt || partypos::losAt(x1,y1,z1));
}
bool gauntletNavmeshSnap = false;
bool gauntletNavmeshSnapOk = true;
float gauntletNavmeshSnapX = 0, gauntletNavmeshSnapY = 0, gauntletNavmeshSnapZ = 0;
struct WorldPosition
{
    uint32 mapId; float x, y, z;
    WorldPosition(uint32 id, float px, float py, float pz)
        : mapId(id), x(px), y(py), z(pz) {}
    bool ClosestCorrectPoint(float, float, uint32)
    {
        if (!gauntletNavmeshSnapOk) return false;
        if (gauntletNavmeshSnap)
        {
            x = gauntletNavmeshSnapX;
            y = gauntletNavmeshSnapY;
            z = gauntletNavmeshSnapZ;
        }
        return true;
    }
    float getX() const { return x; }
    float getY() const { return y; }
    float getZ() const { return z; }
};
namespace akilzon
{
    bool GauntletSpawnDead(Player*,uint32);
    bool GauntletFinished(Player*);
    inline std::set<Unit*> GauntletEnemies(Player* bot);
    DynamicObject* GauntletConsecration(Player*, Player* = nullptr);
    inline bool GauntletTankAdvance(Player*);
    // INSERT_GAUNTLET_RIDE_TYPE
    GauntletRide GauntletRideOf(Player*);
    Player* GauntletTank(Player*);
    inline bool GauntletRangedPosition(Player*);
    inline bool GauntletPermitsPull(Player*, Unit*);
    inline bool GauntletPermitsApproach(Player*, Unit*);
}
namespace botmove { struct MoveOptions { float tolerance = 1.0f; }; }
namespace ai { namespace botmove { using ::botmove::MoveOptions; } }
namespace Movement
{
    enum class PathOrigin { Unverified, Navmesh };
    using PointsArray = std::vector<G3D::Vector3>;
    struct MoveSplineInit
    {
        Player& bot;
        PointsArray path;
        PathOrigin origin = PathOrigin::Unverified;
        bool complete = false;
        explicit MoveSplineInit(Player& player) : bot(player) {}
        void MovebyPath(PointsArray const& points, PathOrigin source, bool whole)
        { path = points; origin = source; complete = whole; }
        void SetFacing(float) {}
        void SetFacing(WorldObject*) {}
        void SetWalk(bool) {}
        void SetVelocity(float) {}
        void SetPlayerMovement() {}
        bool Launch()
        {
            if (!bot.motion.launchAllowed) return false;
            ++bot.motion.splineLaunches;
            ++bot.motion.pathMoves;
            bot.motion.navmesh = origin == PathOrigin::Navmesh;
            bot.motion.complete = complete;
            bot.motion.movedPath = path;
            bot.motion.forcedMode = FORCED_MOVEMENT_RUN;
            bot.movespline->destination = path.back();
            bot.movespline->finalized = false;
            return true;
        }
    };
}
namespace botmove
{
    // INSERT_PATH_OPTIONS
    // INSERT_EXECUTE_PATH
}
namespace ai::botmove { using ::botmove::PathOptions; using ::botmove::ExecutePath; }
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
namespace nightbane { bool IsSummonedSkeleton(Player*, Unit*) { return false; } }
namespace kargath { bool Active(Player*) { return false; } }
struct { bool combatMoveSafetyEnabled = true; float combatMoveSafetyMargin = 1; } sPlayerbotAIConfig;
namespace bossarena { struct Bounds {}; bool Inside(Bounds const&, float, float) { return true; } }
namespace kargath { std::optional<bossarena::Bounds> OccupiedBounds(Player*) { return {}; } }
namespace pullback
{
    using ai::PossibleAttackTargetsValue;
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
    bool NeedsAggroClearance(Unit* unit)
    { return !ai::targetpolicy::IgnoresAdd(ai::PossibleAttackTargetsValue::IgnoreModeOf(unit)); }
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
    bool AdmittedEncounterApproach(Player*, Unit*);
    // The production hazard engine is an explicit boundary stub. Production
    // MoveAllowed must still propagate a failed hazard gate and clear its output.
    bool LiveHazardRouteSafe(Player*, Movement::PointsArray const& path, FailureDetails* failure = nullptr)
    {
        (void)path;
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
    Creature* GauntletFocusedWalker(Player*);
    bool GauntletPairPulled(Player*,size_t);
    bool GauntletPermitsApproach(Player*,Unit*);
    using ai::PossibleAttackTargetsValue;
    namespace targetpolicy = ai::targetpolicy;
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
namespace hazard
{
    enum class HazardKind { PlayerAura, Other };
    struct Hazard { HazardKind kind = HazardKind::Other; uint32 spell = 0; };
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
        bool deferTouch = false;
        bool MurmurDefersTouch(Player*) { return deferTouch; }
        // INSERT_REQUIRED_HAZARD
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

struct Event { explicit Event(char const* = "") {} };
constexpr uint32 NPC_AKILZON = 23574;
namespace partypos
{
    Slot suppliedSlot;
    bool slotAvailable = true, mechanicActive = true;
    bool Active(Player*) { return mechanicActive; }
    using MechanicActiveFn = bool (*)(Player*);
    MechanicActiveFn MechanicActiveProvider() { return &Active; }
    bool SlotFor(Player*, Slot& slot, char const**) { slot = suppliedSlot; return slotAvailable; }
    bool MechanicOwnsPosition(Player*) { return true; }
    bool TankWallAssigned(Player*) { return false; }
    bool TacticalSpreadAssigned(Player*) { return false; }
    bool SafeFromIdleHostiles(Player*, float, float, std::list<Unit*> const&) { return true; }
}
namespace ai::spread
{
    bool Route(Player*, Point const&, Movement::PointsArray&, float&, float) { return false; }
}
namespace castavoid
{
    bool RemainingPathSafe(Player*, Movement::PointsArray const&, void*, std::list<Unit*>*) { return true; }
}
namespace encounterposition
{
    MovementOwner MechanicMovementOwner(Player*) { return MovementOwner::Mechanic; }
    bool ExecuteSeatMove(PlayerbotAI*, Player*, MovementOwner) { return false; }
    namespace mechanics
    {
        struct Fight { Creature* boss = nullptr; instance_zulaman* instance = nullptr; };
        Fight FindZulAmanFight(Player*) { return {}; }
        Player* AkilzonStormTarget(Creature*) { return nullptr; }
        bool MurmurActive(Player*) { return false; }
        bool ZulAmanSlot(Player*, Fight const&, partypos::Slot&, char const**) { return false; }
    }
}
void TraceMurmurMove(Player*, char const*) {}
enum class PartySlotMoveResult { NotOwned, ContinueRotation, HoldRotation };
struct MoveToPartySlotAction
{
    PlayerbotAI* ai;
    Player* bot;
    bool positionReserved = false;
    explicit MoveToPartySlotAction(PlayerbotAI* value) : ai(value), bot(value->GetBot()) {}
    bool Execute(Event& event);
    PartySlotMoveResult ExecuteForFsm(Event& event, bool)
    {
        bool const held = Execute(event);
        return !positionReserved ? PartySlotMoveResult::NotOwned
            : held ? PartySlotMoveResult::HoldRotation : PartySlotMoveResult::ContinueRotation;
    }
};
// The complete production action runs against controlled provider/native interfaces.
// INSERT_FULL_EXECUTE
struct BotMem
{
    bool insideFsm = false, positionSlotAttempted = false;
    bool positionSlotOwned = false, positionSlotConsumed = false;
};
struct GuidPosition {};
struct Snapshot {};
void BuildSnapshot(PlayerbotAI*, BotMem*, Snapshot&) {}
bool PalConsecrate(PlayerbotAI*, BotMem*, Snapshot&) { return false; }
bool PartyInCombat(Player* bot, bool)
{
    for (auto const& ref : bot->group->refs)
        if (ref.member && ref.member->combat) return true;
    return false;
}
// INSERT_RIDE_TICK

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
        partypos::patrols.clear(); partypos::patrolQueries = 0;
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
        outsider.botControlled = false; outsider.gm = true; outsider.group = &group;
        group.leaderGuid = outsider.GetObjectGuid();
        collector.classId = CLASS_PALADIN;
        puller.classId = CLASS_DRUID;
        outsider.map = &map; outsider.guid = 200;
        group.leaderGuid = outsider.GetObjectGuid(); map.players[200] = &outsider;
        for (Player* member : members) { member->x = 225; member->y = 1351; member->z = 49.72111f; }
        akilzon::GauntletBeginFrame(&collector);
        for (size_t i = 0; i < walkers.size(); ++i)
        {
            Setup(walkers[i], akilzon::GauntletWalkers[i], NPC_WIND_WALKER);
            Setup(protectors[i], akilzon::GauntletProtectors[i], NPC_PROTECTOR);
            sObjectMgr.data[walkers[i].guid] = {568, float(10 * (i+1)), 0, 0};
            sObjectMgr.data[protectors[i].guid] = {568, float(10 * (i+1)), 0, 0};
        }
        // These cases start after the mounted arrival. RideLifecycle below
        // resets this shared state and tests the actual event-to-camp transition.
        auto& progress = akilzon::GauntletMemory(&collector);
        for (Player* member : members) progress.rideArrived.insert(member->guid);
        Setup(tempest, akilzon::GauntletTempest, NPC_TEMPEST);
        sObjectMgr.data[tempest.guid] = {568, 50, 0, 0};
    }
    void Setup(Creature& creature, uint32 guid, uint32 entry)
    {
        creature.guid = guid; creature.entry = entry; creature.map = &map; creature.threat.owner = &creature;
        map.loaded[guid] = &creature;
    }
    void FirstTwoDead() { walkers[0].alive = walkers[1].alive = protectors[0].alive = protectors[1].alive = false; akilzon::GauntletBeginFrame(&collector); }
    void ThirdDead() { FirstTwoDead(); walkers[2].alive = protectors[2].alive = false; }
    void DeliverFourth()
    {
        ground.map = &map; ground.x = collector.x; ground.y = collector.y; ground.z = collector.z;
        collector.dynamicObjects[27173] = &ground;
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


static void RideLifecycle()
{
    using namespace akilzon;
    World unmountedTank;
    GauntletMemory(&unmountedTank.collector).rideArrived.clear();
    Expect(!GauntletOnFoot(&unmountedTank.collector),
        "an unstarted rideable tank is not treated as walking before combat");
    unmountedTank.collector.combat=true;
    Expect(GauntletOnFoot(&unmountedTank.collector),
        "an unstarted rideable tank switches to foot threat mode after entering combat");
    World w; auto& p=GauntletMemory(&w.collector); p={};
    std::array<Player*,4> members{{&w.collector,&w.puller,&w.healer,&w.ranged}};
    for(Player* m:members){m->x=225;m->y=1400;m->z=42;}
    w.map.instance.phase=NOT_STARTED;
    Expect(GauntletRideOf(&w.collector)==GauntletRide::None,"no ride before native event trigger");
    w.map.instance.phase=IN_PROGRESS;GauntletBeginFrame(&w.collector);
    Expect(GauntletWantsMount(&w.collector),"native event requests mounting");
    w.collector.mounted=true;
    w.healer.y=1600;
    Expect(GauntletRideOf(&w.collector)==GauntletRide::Riding,"carrier starts without waiting for an unmounted laggard");
    GauntletBeginFrame(&w.collector);w.map.creatureReads=0;
    for(unsigned i=0;i<2000;++i) GauntletWantsMount(&w.collector);
    Expect(w.map.creatureReads<=5,"2000 same-frame ride admissions reuse opening spawn snapshot");
    Expect(w.Slot(&w.collector,219,1382,44.62169f),"ride uses checked side corner instead of pull goal");
    Expect(!GauntletPermitsPull(&w.collector,&w.walkers[0]),"mounted carrier never requests an opening attack");
    Expect(GauntletDamageHeld(&w.collector,&w.walkers[0]),"tank damage cannot dismount carrier en route");
    Expect(GauntletWantsMount(&w.puller) && GauntletWantsMount(&w.healer),"bear and backline ride with the lead");
    Expect(GauntletPermitsApproach(&w.healer,&w.walkers[1]),"riding followers may approach the opening second pack");
    Expect(!GauntletPermitsApproach(&w.healer,&w.walkers[2]),"idle third pack blocks followers");
    Expect(pullback::AdmittedEncounterApproach(&w.collector,&w.walkers[1]),"lead can body-pull both opening packs");
    Expect(!pullback::AdmittedEncounterApproach(&w.healer,&w.walkers[2]),"idle third pack stays an idle hazard");
    w.walkers[1].cc=true;
    Expect(!pullback::AdmittedEncounterApproach(&w.collector,&w.walkers[1]),"controlled scheduled pack is not admitted");
    w.walkers[1].cc=false;
    Expect(w.Slot(&w.collector,219,1382,44.62169f),"carrier route is independent of lagging riders");
    w.collector.x=219;w.collector.y=1382;w.collector.z=44.62169f;
    Expect(w.Slot(&w.collector,219.76008606f,1378.07287598f,46.55988312f),
        "reaching the wall advances only to the first ramp point");
    w.collector.x=219.76008606f;w.collector.y=1378.07287598f;w.collector.z=46.55988312f;
    Expect(w.Slot(&w.collector,220.52017212f,1374.14575195f,48.50544357f),
        "reaching a ramp point advances to the next point in order");
    w.collector.x=225;w.collector.y=1400;w.collector.z=42;
    GauntletMemory(&w.collector).wallPassed.clear();
    partypos::Slot rideSlot;
    Expect(GauntletRideSlot(&w.collector,rideSlot),"mounted carrier has a route goal");
    float snapX = 700.25f, snapY = 1700.5f, snapZ = 90.75f;
    gauntletNavmeshSnap = true;
    gauntletNavmeshSnapX = 218.75f; gauntletNavmeshSnapY = 1381.5f; gauntletNavmeshSnapZ = 44.8f;
    Expect(GauntletSnapTargetToNavmesh(&w.collector, snapX, snapY, snapZ)
        && std::abs(snapX - 218.75f) < 0.001f
        && std::abs(snapY - 1381.5f) < 0.001f
        && std::abs(snapZ - 44.8f) < 0.001f,
        "navmesh projection maps an off-mesh target to its native point");
    gauntletNavmeshSnap = false;
    pullback::checkedRoute = {{w.collector.x, w.collector.y, w.collector.z}, {225, 1390, 0}};
    partypos::Slot fallbackSlot;
    Expect(GauntletSlot(&w.collector, fallbackSlot)
        && std::abs(fallbackSlot.y - 1390.0f) < 0.001f,
        "ride holds fall back to the checked executable native endpoint");
    pullback::checkedRoute.clear();
    Expect(w.Slot(&w.puller,225,1402,42) && w.Slot(&w.healer,225,1402,42),"bear and backline follow behind the lead");
    partypos::terrainSafe = false;
    Expect(GauntletSlot(&w.puller, rideSlot) && rideSlot.y == w.puller.y,
        "an invalid follow route holds the bear's current position");
    partypos::terrainSafe = true;
    Expect(GauntletRideSlot(&w.collector,rideSlot),"carrier keeps its own route goal");
    unsigned const oldFacing=pullback::facingCalls;
    Expect(ExecuteMechanic(&w.collector,&w.collector.ai,rideSlot)
        && w.collector.motion.pathMoves==1 && pullback::facingCalls==oldFacing
        && w.collector.motion.forcedMode==FORCED_MOVEMENT_RUN,"mounted carrier uses checked forward path, not backpedal");
    w.collector.movespline->finalized=true;pullback::navFlags=PATHFIND_NOPATH;
    Expect(!ExecuteMechanic(&w.collector,&w.collector.ai,rideSlot)
        && w.collector.motion.pathMoves==1,"mounted ride cannot bypass failed navigation");
    pullback::navFlags=PATHFIND_NORMAL;
    w.collector.combat=true;w.collector.mounted=false;w.walkers[0].engaged=true;
    Expect(GauntletRideSlot(&w.collector,rideSlot),"unmounted carrier keeps its route goal");
    Expect(!ExecuteMechanic(&w.collector,&w.collector.ai,rideSlot) && w.collector.motion.pathMoves==2,
        "on-foot carrier advances while allowing its normal combat decision");
    w.collector.movespline->finalized=true;w.collector.casting=true;
    Expect(!ExecuteMechanic(&w.collector,&w.collector.ai,rideSlot) && w.collector.motion.pathMoves==2,
        "on-foot rally movement lets the active cast finish");
    w.collector.casting=false;
    w.healer.combat=true;
    Expect(!GauntletDamageHeld(&w.healer,&w.walkers[0]) && GauntletDamageHeld(&w.healer,&w.walkers[1]),
        "unmounted combat bot may help with already engaged enemies");
    Expect(!GauntletBurstTarget(&w.healer,&w.walkers[0]),"on-foot defense retains ordinary threat checks");
    p.rampNext[w.collector.guid]=GauntletRampCount;
    w.collector.x=CampX+1.01f;w.collector.y=CampY;w.collector.z=CampZ;
    Expect(GauntletRideOf(&w.collector)==GauntletRide::Riding,"outside public tolerance is still travelling");
    w.collector.x=CampX;
    Expect(GauntletRideOf(&w.collector)==GauntletRide::Arrived,"actual camp arrival ends carrier ride");
    Expect(GauntletCampOpening(&w.collector),"camp arrival requires first Consecration");
    Expect(!GauntletCampOpening(&w.puller),"bear never owns paladin camp opener");
    Expect(!GauntletWantsMount(&w.collector),"camp arrival cannot remount");
    Expect(!GauntletTravelHeld(&w.collector),"arrival releases this bot without waiting for the roster");
    GauntletCampConsecrated(&w.collector);
    Expect(!GauntletCampOpening(&w.collector),"successful native cast acknowledges opener once");
    w.healer.x=225;w.healer.y=1600;w.healer.z=42;
    Expect(GauntletRideOf(&w.healer)==GauntletRide::Riding && GauntletTravelHeld(&w.healer)
        && GauntletRideOf(&w.ranged)==GauntletRide::Riding && GauntletTravelHeld(&w.ranged),
        "bot followers keep riding the ramp until they personally reach camp");
    w.healer.x=CampX;w.healer.y=CampY;w.healer.z=CampZ;
    w.ranged.x=CampX;w.ranged.y=CampY;w.ranged.z=CampZ;
    p.rampNext[w.healer.guid]=GauntletRampCount;
    p.rampNext[w.ranged.guid]=GauntletRampCount;
    Expect(GauntletRideOf(&w.healer)==GauntletRide::Arrived && !GauntletTravelHeld(&w.healer)
        && GauntletRideOf(&w.ranged)==GauntletRide::Arrived && !GauntletTravelHeld(&w.ranged),
        "a bot follower releases only after all ramp points and the camp point");
    p.campConsecrated=false;
    Expect(!GauntletTravelHeld(&w.healer),"camp Consecration does not hold other bots at the rally point");
    p.campConsecrated=true;
    w.collector.x+=5;
    Expect(GauntletRideOf(&w.collector)==GauntletRide::Arrived,"rescue excursion cannot restart mounting");

    World followerRoute;
    auto& followerProgress=GauntletMemory(&followerRoute.collector);
    followerProgress={};
    followerProgress.followersReleased=true;
    followerProgress.wallPassed.insert(followerRoute.collector.guid);
    followerProgress.wallPassed.insert(followerRoute.puller.guid);
    followerProgress.rampNext[followerRoute.collector.guid]=2;
    followerProgress.rampNext[followerRoute.puller.guid]=0;
    followerRoute.map.instance.phase=IN_PROGRESS;
    followerRoute.collector.x=GauntletCampRamp[1].x;
    followerRoute.collector.y=GauntletCampRamp[1].y;
    followerRoute.collector.z=GauntletCampRamp[1].z;
    followerRoute.puller.x=WallX; followerRoute.puller.y=WallY; followerRoute.puller.z=WallZ;
    GauntletBeginFrame(&followerRoute.collector);
    partypos::Slot followerSlot;
    Expect(GauntletRideSlot(&followerRoute.puller,followerSlot)
        && followerSlot.x==GauntletCampRamp[0].x && followerSlot.y==GauntletCampRamp[0].y,
        "a follower's next point is its own first ramp point, even when the lead is ahead");
    followerRoute.puller.x=GauntletCampRamp[0].x;
    followerRoute.puller.y=GauntletCampRamp[0].y;
    followerRoute.puller.z=GauntletCampRamp[0].z;
    Expect(GauntletRideSlot(&followerRoute.puller,followerSlot)
        && followerSlot.x==GauntletCampRamp[1].x && followerSlot.y==GauntletCampRamp[1].y,
        "the follower advances one point only after reaching the current one");
    followerRoute.puller.x=GauntletCampRamp[1].x;
    followerRoute.puller.y=GauntletCampRamp[1].y;
    followerRoute.puller.z=GauntletCampRamp[1].z;
    Expect(GauntletRideSlot(&followerRoute.puller,followerSlot)
        && followerSlot.x==GauntletCampRamp[1].x && followerSlot.y==GauntletCampRamp[1].y,
        "the follower waits at its last reached point until the lead advances");
    followerRoute.puller.x=GauntletCampRamp[3].x;
    followerRoute.puller.y=GauntletCampRamp[3].y;
    followerRoute.puller.z=GauntletCampRamp[3].z;
    followerProgress.rampNext[followerRoute.puller.guid]=0;
    Expect(GauntletRideSlot(&followerRoute.puller,followerSlot)
        && followerSlot.x==GauntletCampRamp[0].x && followerSlot.y==GauntletCampRamp[0].y,
        "being displaced past later points cannot skip the sequence");
    followerRoute.puller.x=209.70f; followerRoute.puller.y=1377.77f; followerRoute.puller.z=16.19f;
    followerProgress.wallPassed.erase(followerRoute.puller.guid);
    followerProgress.rampNext[followerRoute.puller.guid]=0;
    Expect(GauntletRideSlot(&followerRoute.puller,followerSlot)
        && followerSlot.x==WallX && followerSlot.y==WallY && followerSlot.z==WallZ
        && followerProgress.rampNext[followerRoute.puller.guid]==0,
        "a lower-level Y position does not count as wall or ramp progress");
    followerRoute.puller.x=WallX; followerRoute.puller.y=WallY; followerRoute.puller.z=WallZ;
    followerProgress.wallPassed.insert(followerRoute.puller.guid);
    Expect(GauntletRideSlot(&followerRoute.puller,followerSlot)
        && followerSlot.x==GauntletCampRamp[0].x && followerSlot.y==GauntletCampRamp[0].y,
        "reaching the wall starts the follower at the first ramp point");
    followerRoute.puller.mounted=true;
    Expect(ExecuteMechanic(&followerRoute.puller,&followerRoute.puller.ai,followerSlot)
        && followerRoute.puller.motion.pathMoves==1
        && followerRoute.puller.movespline->FinalDestination().y==followerSlot.y,
        "the executor sends the follower's own next point in sequence");

    World humanCarrier;
    auto& humanProgress=GauntletMemory(&humanCarrier.collector);humanProgress={};
    humanCarrier.map.instance.phase=IN_PROGRESS;
    humanCarrier.ranged.botControlled=false;
    humanCarrier.ranged.classId=CLASS_PALADIN;
    humanCarrier.ranged.tank=true;
    humanCarrier.group.mainTankGuid=humanCarrier.collector.GetObjectGuid();
    humanCarrier.ranged.x=225;humanCarrier.ranged.y=1400;humanCarrier.ranged.z=42;
    humanCarrier.collector.x=225;humanCarrier.collector.y=1400;humanCarrier.collector.z=42;
    humanCarrier.outsider.world=false;
    Expect(GauntletTank(&humanCarrier.collector)==&humanCarrier.ranged && !GauntletWantsMount(&humanCarrier.ranged),
        "human protection paladin leads even with a different marked main tank and party leader");
    Expect(GauntletRideOf(&humanCarrier.collector)==GauntletRide::Riding,"ride starts without the human leader or mount status");
    partypos::Slot humanSlot;
    Expect(GauntletRideSlot(&humanCarrier.collector,humanSlot)
        && humanSlot.x==humanCarrier.ranged.x && humanSlot.y==humanCarrier.ranged.y+2.0f,
        "bot follows the human carrier's live position");
    humanCarrier.ranged.x=CampX;humanCarrier.ranged.y=CampY+6.0f;humanCarrier.ranged.z=CampZ;
    humanCarrier.healer.x=CampX;humanCarrier.healer.y=CampY;humanCarrier.healer.z=CampZ;
    GauntletBeginFrame(&humanCarrier.collector);
    Expect(GauntletRideOf(&humanCarrier.healer)==GauntletRide::Riding && !humanProgress.firstPairsEngaged,
        "a human reaching camp does not release the bots before the two packs");
    humanCarrier.ranged.y=1410;
    humanCarrier.collector.x=219;humanCarrier.collector.y=1382;humanCarrier.collector.z=44.62169f;
    humanCarrier.walkers[0].engaged=humanCarrier.walkers[0].combat=true;
    humanCarrier.protectors[0].alive=false;
    humanCarrier.walkers[1].engaged=humanCarrier.walkers[1].combat=true;
    humanCarrier.protectors[1].combat=true;
    GauntletBeginFrame(&humanCarrier.collector);
    Expect(GauntletRideSlot(&humanCarrier.collector,humanSlot) && humanSlot.y==1412,
        "the remaining protector fighting outsiders does not release the camp route");
    humanCarrier.protectors[1].engaged=true;
    GauntletBeginFrame(&humanCarrier.collector);
    Expect(GauntletRideSlot(&humanCarrier.collector,humanSlot)
        && humanSlot.x==CampX && humanSlot.y==CampY,
        "the two opening packs release the camp route while the human is outside camp");
    Expect(humanProgress.firstPairsEngaged && !humanProgress.followersReleased,
        "opening engagement is the human-led release condition");
    humanCarrier.collector.x=CampX;humanCarrier.collector.y=CampY;humanCarrier.collector.z=CampZ;
    humanCarrier.healer.classId=CLASS_MAGE;
    humanCarrier.healer.role=partypos::ROLE_RANGED;
    Expect(!GauntletTravelHeld(&humanCarrier.healer) && !GauntletDamageHeld(&humanCarrier.healer,&humanCarrier.walkers[0]),
        "bot at camp can attack a held pack during the human carrier's rescue excursion");
    Expect(GauntletAoeTargetAllowed(&humanCarrier.healer,&humanCarrier.walkers[0])
        && !GauntletAoeTargetAllowed(&humanCarrier.healer,&humanCarrier.walkers[2]),
        "without Consecration a caster may use the normal damage gate on the engaged pack");
    humanCarrier.ranged.y=CampY;
    humanCarrier.ground.map=&humanCarrier.map;
    humanCarrier.ground.x=CampX;humanCarrier.ground.y=CampY;humanCarrier.ground.z=CampZ;
    humanCarrier.ranged.dynamicObjects[27173]=&humanCarrier.ground;
    Expect(GauntletConsecration(&humanCarrier.healer)==&humanCarrier.ground,
        "recognize the actual Consecration from a human tank");
    humanCarrier.healer.y=1400;
    humanCarrier.puller.x=219;humanCarrier.puller.y=1382;humanCarrier.puller.z=44.62169f;
    humanCarrier.FirstTwoDead();
    Expect(GauntletStage(&humanCarrier.healer)==3 && GauntletRideOf(&humanCarrier.healer)==GauntletRide::Arrived,
        "the arrived bot keeps its completed approach through opening cleanup");
    Expect(GauntletRideSlot(&humanCarrier.puller,humanSlot) && humanSlot.x==CampX && humanSlot.y==CampY,
        "the last opening group being dead still lets an en-route follower finish at camp");
    World tankArrival;
    auto& tankArrivalProgress=GauntletMemory(&tankArrival.collector);
    tankArrivalProgress={};
    tankArrivalProgress.rallyReleased=tankArrivalProgress.followersReleased=true;
    tankArrival.map.instance.phase=IN_PROGRESS;
    tankArrival.collector.x=225; tankArrival.collector.y=1400; tankArrival.collector.z=42;
    tankArrival.ranged.x=225; tankArrival.ranged.y=1600; tankArrival.ranged.z=42;
    partypos::Slot side;
    Expect(GauntletBacklinePoint(&tankArrival.healer,false,side),"healer side slot is valid for the tank-arrival case");
    tankArrival.healer.x=side.x; tankArrival.healer.y=side.y; tankArrival.healer.z=side.z;
    tankArrivalProgress.rampNext[tankArrival.collector.guid]=GauntletRampCount;
    tankArrivalProgress.rampNext[tankArrival.healer.guid]=GauntletRampCount;
    tankArrivalProgress.rampNext[tankArrival.ranged.guid]=GauntletRampCount;
    tankArrival.collector.mounted=true;
    GauntletBeginFrame(&tankArrival.collector);
    Expect(GauntletRideOf(&tankArrival.healer)==GauntletRide::Riding
        && GauntletTravelHeld(&tankArrival.healer),
        "a bot follower waits on the lead tank, not on its own point");
    tankArrival.collector.x=CampX; tankArrival.collector.y=CampY; tankArrival.collector.z=CampZ;
    Expect(GauntletRideOf(&tankArrival.collector)==GauntletRide::Arrived
        && GauntletTravelHeld(&tankArrival.collector) && GauntletTravelHeld(&tankArrival.healer)
        && GauntletRideOf(&tankArrival.ranged)==GauntletRide::Riding,
        "tank reaching camp while mounted still keeps bot followers on the lead");
    tankArrival.collector.mounted=false;
    Expect(!GauntletTravelHeld(&tankArrival.collector)
        && GauntletRideOf(&tankArrival.healer)==GauntletRide::Riding
        && GauntletTravelHeld(&tankArrival.ranged)
        && GauntletRideOf(&tankArrival.ranged)==GauntletRide::Riding,
        "tank dismount does not release a follower outside the camp coordinate");
    tankArrival.healer.x=CampX; tankArrival.healer.y=CampY; tankArrival.healer.z=CampZ;
    Expect(GauntletRideOf(&tankArrival.healer)==GauntletRide::Arrived
        && !GauntletTravelHeld(&tankArrival.healer),
        "a follower releases only at the camp coordinate after its full ramp sequence");

    w.map.instance.phase=NOT_STARTED;GauntletBeginFrame(&w.collector);
    Expect(GauntletRideOf(&w.collector)==GauntletRide::None&&!p.rallyReleased&&!p.followersReleased&&p.rideArrived.empty(),"evade clears ride generation");
    Expect(!GauntletTravelHeld(&w.collector),"inactive event releases ordinary actions");
}
static void CampAndDuties()
{
    using namespace akilzon;
    World w;
    Expect(GauntletStage(&w.collector)==1 && GauntletTankAdvance(&w.collector), "walk begins with both full packs alive");
    Expect(!GauntletTravelHeld(&w.ranged),"an arrived bot can start the normal rotation before both opening packs are pulled");
    Expect(!GauntletDamageHeld(&w.collector,&w.walkers[0]),"tank threat remains available during carry");
    Expect(!GauntletPermitsPull(&w.collector,&w.walkers[2]),"third remains closed during opening carry");
    Expect(GauntletPermitsApproach(&w.collector,&w.walkers[1]),"opening carrier route may cross both scheduled idle packs");
    Expect(!GauntletPermitsApproach(&w.collector,&w.walkers[2]),"opening route still avoids third pack");
    for(Creature* mob:{&w.walkers[0],&w.protectors[0]}) mob->engaged=mob->combat=true;
    Expect(GauntletPermitsPull(&w.collector,&w.walkers[1]),"paladin collects second while first alive");
    Expect(!GauntletPermitsPull(&w.puller,&w.walkers[1]),"bear cannot open second");
    w.healer.y+=20;Expect(!GauntletPermitsPull(&w.collector,&w.walkers[1]),"paladin waits for lagging raid before next pull");w.healer.y-=20;
    for(Creature* mob:{&w.walkers[1],&w.protectors[1]}) mob->engaged=mob->combat=true;
    Expect(w.Slot(&w.collector,CampX,CampY,CampZ),"carry both live pairs to side camp");
    w.collector.x=225;w.collector.y=1380;w.collector.z=45.38220f;
    for(Player* member:{&w.puller,&w.healer,&w.ranged})
    {member->x=225;member->y=1380;member->z=45.38220f;}
    GauntletMemory(&w.collector).wallPassed.clear();
    Expect(w.Slot(&w.collector,CampX,CampY,CampZ),"arrived tank cannot return to old second-pack approach");
    w.collector.x=219;w.collector.y=1382;w.collector.z=44.62169f;
    Expect(w.Slot(&w.collector,CampX,CampY,CampZ),"wall arrival releases camp leg");
    w.collector.x=CampX;w.collector.y=CampY;w.collector.z=CampZ;
    for(Player* member:{&w.puller,&w.healer,&w.ranged})
    {member->x=CampX;member->y=CampY;member->z=CampZ;}
    Expect(!GauntletDamageHeld(&w.ranged,&w.walkers[0]),"opening damage releases at camp with both pairs engaged");
    w.ranged.victim=&w.walkers[0];
    Expect(GauntletAssignedTank(&w.collector,&w.walkers[0])==&w.puller,"bear receives currently focused walker");
    w.collector.x=225;w.collector.y=1390;w.collector.z=43;
    Expect(!GauntletDamageHeld(&w.ranged,&w.walkers[0]),"an arrived bot remains free to fight when the tank leaves to rescue");
    Expect(w.Slot(&w.puller,CampX,CampY,CampZ),"arrived bear keeps camp while paladin rescues");
    partypos::Slot follow;Expect(GauntletSlot(&w.healer,follow)&&follow.y<1352,"an arrived healer uses the ordinary side camp slot");
    w.collector.x=CampX;w.collector.y=CampY;w.collector.z=CampZ;
    w.FirstTwoDead();w.protectors[1].alive=true;GauntletBeginFrame(&w.collector);
    Expect(GauntletStage(&w.collector)==1,"living protector blocks release");w.protectors[1].alive=false;
    Creature add;w.Setup(add,900,GauntletWarrior);add.combat=add.engaged=true;add.victim=&w.collector;
    w.collector.attackers.insert(&add);GauntletBeginFrame(&w.collector);
    Expect(!GauntletDamageHeld(&w.ranged,&add),"engaged reinforcements are never held by opening carry gate");
    Expect(GauntletStage(&w.collector)==3,"engaged reinforcement blocks third pull");add.alive=false;GauntletBeginFrame(&w.collector);
    w.ranged.botControlled=false;w.ranged.x=500;
    Expect(GauntletStage(&w.collector)==4,"full cleanup releases third alone");
    Expect(GauntletPermitsPull(&w.puller,&w.walkers[2])&&!GauntletPermitsPull(&w.collector,&w.walkers[2]),"bear alone opens third");
    std::vector<Unit*> pulls;
    for (Creature* mob : {&w.walkers[2],&w.protectors[2]}) { mob->x=CampX+15; mob->y=CampY; mob->z=CampZ; }
    GauntletAppendPullTargets(&w.collector,30,pulls);
    Expect(pulls.empty(),"only the assigned tank can put idle third-pack creatures in its pickup list");
    GauntletAppendPullTargets(&w.puller,30,pulls);
    Expect(pulls==std::vector<Unit*>({&w.walkers[2],&w.protectors[2]}),"both native third-pack units can be opened before either has entered combat");
    Expect(!GauntletPermitsPull(&w.collector,&w.walkers[3])&&!GauntletPermitsPull(&w.puller,&w.tempest),"fourth and Tempest wait for third death");
    for(Creature* mob:{&w.walkers[2],&w.protectors[2]}) mob->engaged=mob->combat=true;
    Expect(w.Slot(&w.puller,CampX,CampY,CampZ),"bear brings third back to camp");
    w.ThirdDead();GauntletBeginFrame(&w.collector);
    Expect(GauntletStage(&w.collector)==5,"third dead releases joint staging");
    w.puller.x=FourthStageX;w.puller.y=FourthStageY;w.puller.z=FourthStageZ;
    w.healer.x=w.ranged.x=LateRaidX;w.healer.y=w.ranged.y=LateRaidY;
    GauntletBeginFrame(&w.puller);
    Expect(GauntletStage(&w.puller)==5,"bot tanks stage before joint dispatch");
    w.collector.botControlled=false;
    GauntletBeginFrame(&w.puller);
    Expect(GauntletStage(&w.puller)==6,"a human tank outside the fixed slot does not delay bot dispatch");
    Expect(GauntletPermitsPull(&w.puller,&w.walkers[3])&&GauntletPermitsPull(&w.collector,&w.tempest),"fourth and Tempest open in same dispatch");
    Expect(!GauntletPermitsPull(&w.collector,&w.walkers[3])&&!GauntletPermitsPull(&w.puller,&w.tempest),"final openers keep their planned roles");
    Expect(GauntletPermitsApproach(&w.collector,&w.walkers[3]),"paladin may approach Tempest through its natively linked fourth pack");
    w.ranged.victim=&w.walkers[3];w.walkers[3].engaged=true;w.walkers[3].victim=&w.collector;
    Expect(GauntletAssignedTank(&w.puller,&w.walkers[3])==&w.puller,"bear handles fourth even when focused or wrongly held");
    Expect(GauntletAssignedTank(&w.collector,&w.tempest)==&w.collector,"human protection paladin is preferred for Tempest");
    w.tempest.victim=&w.healer;
    Expect(GauntletAssignedTank(&w.puller,&w.tempest)==&w.puller,"bot can rescue the backline from a loose Tempest assigned to a human");
    w.tempest.victim=&w.puller;
    Expect(GauntletAssignedTank(&w.puller,&w.tempest)==&w.collector,"an off-tank holding Tempest can hand it to the paladin");
    w.tempest.victim=&w.collector;w.protectors[3].engaged=true;
    Expect(w.Slot(&w.puller,w.collector.x,w.collector.y,w.collector.z),"bear carries fourth to the actual Tempest tank");
    Expect(w.Slot(&w.collector,TempestHoldX,TempestHoldY,TempestHoldZ),"Tempest is assigned the checked side point");
    add.alive=true;GauntletBeginFrame(&w.collector);Expect(GauntletStage(&w.collector)==6,"late add does not recall dispatched tanks");
    w.map.instance.phase=NOT_STARTED;GauntletBeginFrame(&w.collector);
    Expect(!GauntletStage(&w.collector)&&!GauntletMemory(&w.collector).released,"evade clears progress");
}
static void TankCombinations()
{
    using namespace akilzon;
    for (auto const& combination : std::array<std::array<uint32, 2>, 3>{{
        {{CLASS_PALADIN, CLASS_WARRIOR}}, {{CLASS_PALADIN, CLASS_DRUID}}, {{CLASS_WARRIOR, CLASS_DRUID}}}})
    {
        World w;
        // The lower-GUID member is deliberately the less preferred class.
        Player* lead = &w.puller;
        Player* second = &w.collector;
        lead->classId = combination[0];
        second->classId = combination[1];
        GauntletMemory(lead) = {};
        for (Player* tank : {lead, second}) { tank->x = 225; tank->y = 1400; tank->z = 42; }
        Expect(GauntletTank(lead) == lead && GauntletPullTank(lead) == second, "tank priority follows class order");
        Expect(GauntletWantsMount(lead), "paladin or warrior lead may mount");
Expect(GauntletWantsMount(second), "second tanks may mount too");
        Expect(w.Slot(lead,219,1382,44.62169f) && w.Slot(second,225,1402,42), "both tanks get their proper opening path");
        Expect(GauntletPermitsApproach(second,&w.protectors[0]), "riding second tank may approach the opening pack");
        w.ThirdDead();
        GauntletMemory(lead).released = true;
        Player* tempest = lead->classId == CLASS_PALADIN ? lead : second;
        Player* fourth = tempest == lead ? second : lead;
        for (Player* back : {&w.ranged, &w.healer}) { back->x = LateRaidX; back->y = LateRaidY; }
        tempest->x = TempestStageX; tempest->y = TempestStageY; tempest->z = TempestStageZ;
        fourth->x = FourthStageX; fourth->y = FourthStageY; fourth->z = FourthStageZ;
        GauntletBeginFrame(lead);
        Expect(GauntletStage(lead) == 6, "each pair can dispatch from its final positions");
        Expect(GauntletAssignedTank(lead, &w.tempest) == tempest
            && GauntletAssignedTank(lead, &w.walkers[3]) == fourth, "each pair has one assigned tank for each final target");
        Expect(GauntletPermitsPull(tempest,&w.tempest) && GauntletPermitsPull(fourth,&w.walkers[3]), "pull permissions match the assignments");
        std::vector<Unit*> idle;
        w.tempest.x = TempestStageX; w.tempest.y = TempestStageY; w.tempest.z = TempestStageZ;
        for (Creature* mob : {&w.walkers[3], &w.protectors[3]})
        { mob->x = FourthStageX; mob->y = FourthStageY; mob->z = FourthStageZ; }
        GauntletAppendPullTargets(tempest, 30, idle);
        Expect(idle == std::vector<Unit*>({&w.tempest}), "idle pickup candidates include the assigned Tempest only");
        idle.clear();
        w.protectors[3].combatManager.evading = true;
        GauntletAppendPullTargets(fourth, 30, idle);
        Expect(idle == std::vector<Unit*>({&w.walkers[3]}), "the other tank can open its scheduled fourth pack while evading units are skipped");
    }
    World bearOnly;
    bearOnly.collector.tank = false;
    Player* bear = &bearOnly.puller;
    GauntletMemory(bear) = {};
    bear->x = 225; bear->y = 1400; bear->z = 42;
    Expect(GauntletTank(bear) == bear && !GauntletWantsMount(bear) && bearOnly.Slot(bear,219,1382,44.62169f),
"a lone bear leads the climb on foot when no one else carries the pull");
    bear->y = CampY; bear->z = CampZ;
    GauntletMemory(bear).rampNext[bear->guid] = GauntletRampCount;
    Expect(GauntletRideOf(bear) == GauntletRide::Arrived && !GauntletCampOpening(bear), "bear arrives without trying Consecration");
    bearOnly.ThirdDead();
    GauntletMemory(bear).released = true;
    bear->x = TempestStageX; bear->y = TempestStageY; bear->z = TempestStageZ;
    for (Player* back : {&bearOnly.collector, &bearOnly.ranged, &bearOnly.healer}) { back->x = LateRaidX; back->y = LateRaidY; }
    GauntletBeginFrame(bear);
    Expect(GauntletStage(bear) == 6 && GauntletPermitsPull(bear, &bearOnly.tempest)
        && GauntletPermitsPull(bear, &bearOnly.walkers[3]), "one tank can dispatch without occupying two different slots");
}
static void PatrolWindow()
{
    using namespace akilzon;World w;
    Creature idle;w.Setup(idle,901,GauntletWarrior);idle.x=225;idle.y=1352;idle.z=49;idle.attackDistance=18;
    partypos::patrols={&idle};GauntletBeginFrame(&w.collector);
    Expect(!GauntletPermitsPull(&w.collector,&w.walkers[0]),"idle reinforcement blocks pull despite engage flag");
    partypos::Slot slot{w.collector.guid,0,235,1353,49};
    Expect(!GauntletRouteAllowed(&w.collector,slot),"native checked route also checks patrol window");
    Expect(partypos::patrolQueries==1,"pull and route share bounded query within decision");
    idle.x=300;idle.y=1400;GauntletBeginFrame(&w.collector);
    Expect(GauntletPermitsPull(&w.collector,&w.walkers[0]),"actual patrol gap releases next pull");
    idle.combat=idle.engaged=true;idle.x=225;idle.y=1352;GauntletBeginFrame(&w.collector);
    Expect(GauntletRouteAllowed(&w.collector,slot),"engaged adds use normal rescue instead of idle clearance");
}
static void OpeningPatrolRoute()
{
    using namespace akilzon;
    for (uint32 entry : {GauntletEagle, GauntletWarrior})
    {
        World w;
        w.collector.x = 219; w.collector.y = 1454; w.collector.z = 29;
        w.collector.mounted = entry == GauntletEagle;
        if (!w.collector.mounted) w.collector.classId = CLASS_DRUID;
        w.puller.x = 219; w.puller.y = 1457; w.puller.z = 29;
        GauntletMemory(&w.collector).rideArrived.clear();

        Creature idle;
        w.Setup(idle, 901, entry);
        idle.x = 219; idle.y = 1420; idle.z = 37; idle.attackDistance = 18;
        idle.ignoreMode = entry == GauntletEagle ? 528 : 512;
        partypos::patrols = {&idle};
        w.map.nearby = {&idle};
        GauntletBeginFrame(&w.collector);

        partypos::Slot slot;
        Expect(GauntletRideSlot(&w.collector, slot) && slot.y == 1382, "opening carrier's next point is the wall corner");
        std::vector<pullback::Point> checked;
        Expect(GauntletRouteAllowed(&w.collector, slot, &checked) && !checked.empty(),
            "opening tank crosses idle patrols on its native camp route");
        idle.x=280;
        partypos::Slot planned;
        Expect(GauntletSlot(&w.collector, planned) && planned.y == slot.y,
            "route planning keeps the wall corner instead of falling back to the carrier's position");
        idle.x=219;
        GauntletMemory(&w.puller).followersReleased = false;
        GauntletMemory(&w.puller).rallyReleased = false;
        Expect(GauntletRouteAllowed(&w.puller, slot), "riding follower route admission ignores release and patrol gates");
        GauntletMemory(&w.puller).rideArrived.clear();
        GauntletMemory(&w.puller).followersReleased = true;
        Expect(GauntletRouteAllowed(&w.puller,slot),"released followers continue through patrols to camp");
        idle.x=280;
        partypos::Slot followerPlan;
        w.puller.mounted = true;
        Expect(GauntletSlot(&w.puller, followerPlan) && followerPlan.y > w.collector.y,
            "the follower trails the lead before the wall");
        w.collector.y = 1381;
        w.collector.z = 44;
        w.protectors[1].x=224; w.protectors[1].y=1394; w.protectors[1].z=40;
        w.map.nearby = {&idle, &w.protectors[1]};
        w.protectors[1].admitted = false;
        w.protectors[1].star = true;
        GauntletBeginFrame(&w.puller);
        Expect(GauntletRouteAllowed(&w.puller,slot),"opening travel crosses a protected target without changing attack admission");
        w.protectors[1].star = false;
        Expect(!targetadmission::AllowsAttack(&w.puller,&w.protectors[1]),"follower cannot attack the idle pack");
        GauntletBeginFrame(&w.puller);
        Expect(GauntletSlot(&w.puller, followerPlan) && followerPlan.y == slot.y
            && ExecuteMechanic(&w.puller,&w.puller.ai,followerPlan)
            && w.puller.motion.pathMoves==1 && w.puller.movespline->FinalDestination().y==slot.y,
            "opening second pack allows movement after patrol clears");
        idle.x=219;
        w.protectors[2].x=224; w.protectors[2].y=1394; w.protectors[2].z=40;
        w.map.nearby = {&w.protectors[2]};
        GauntletBeginFrame(&w.puller);
        Expect(GauntletRouteAllowed(&w.puller,slot),"opening travel remains independent of idle pack admission");
        w.map.nearby = {&idle};
        w.collector.y=1454; w.collector.z=29;
        GauntletBeginFrame(&w.collector);
        Expect(!GauntletPermitsPull(&w.collector, &idle), "route admission does not allow an attack on an idle patrol");

        idle.cc = true;
        Expect(GauntletRouteAllowed(&w.collector, slot), "opening route crosses a controlled patrol");
        idle.cc = false;
        idle.admitted = false;
        Expect(GauntletRouteAllowed(&w.collector, slot), "target protection does not stop opening travel");
        idle.admitted = true;
        Creature other;
        w.Setup(other, 902, entry);
        other.x = idle.x; other.y = idle.y - 4; other.z = idle.z;
        partypos::patrols.push_back(&other);
        // Keep the second patrol outside the generic scan to exercise the patrol layer.
        GauntletBeginFrame(&w.collector);
        Expect(GauntletRouteAllowed(&w.collector, slot), "opening route crosses multiple patrols");
        partypos::patrols.pop_back();
        GauntletBeginFrame(&w.collector);

        unsigned const marked = idle.ignoreMode;
        idle.ignoreMode = 0;
        Expect(GauntletRouteAllowed(&w.collector, slot), "opening route does not depend on reinforcement flags");
        idle.ignoreMode = marked;
        GauntletMemory(&w.collector).rideArrived.insert(w.collector.guid);
        Expect(!GauntletRouteAllowed(&w.collector, slot), "arrival restores the patrol check for marked reinforcements");
    }
}
static void RoutesAndFrame()
{
    using namespace akilzon;
    World w;w.FirstTwoDead();
    Creature add;w.Setup(add,999,GauntletEagle);add.combat=add.engaged=true;w.collector.attackers.insert(&add);
    GauntletBeginFrame(&w.ranged);w.map.creatureReads=0;
    for(unsigned i=0;i<2000;++i)GauntletStage(&w.ranged);
    Expect(w.map.creatureReads<=5,"2000 same-frame stage queries reuse one stage snapshot");
    unsigned reads=w.map.creatureReads;GauntletBeginFrame(&w.ranged);GauntletStage(&w.ranged);
    Expect(w.map.creatureReads>reads,"next decision recomputes stage");
    add.alive=false;GauntletBeginFrame(&w.ranged);
    Expect(GauntletStage(&w.ranged)==4,"next frame observes dead reinforcement");
    w.ranged.x=224;w.ranged.y=1349;w.ranged.z=47.56617f;
    partypos::Slot slot;Expect(GauntletCasterSlot(&w.ranged,&w.collector,slot),"side support seat is admitted");
    partypos::Slot healerSeat;
    Expect(GauntletBacklinePoint(&w.healer,false,healerSeat) && healerSeat.x==slot.x && healerSeat.y==slot.y
        && std::hypot(slot.x-CampX,slot.y-CampY)>12 && slot.x==RaidX && slot.y==RaidY,
        "support seat clears the opening tank stack");
    slot.x=w.ranged.x; slot.y=w.ranged.y; slot.z=w.ranged.z;
    Expect(!GauntletNeedsMove(&w.ranged,slot),"a reserved hold point keeps the cast");
    slot.x+=1;
    Expect(!GauntletNeedsMove(&w.ranged,slot),"arrival boundary keeps the cast");
    slot.x+=0.1f;
    Expect(GauntletNeedsMove(&w.ranged,slot),"a real reposition can preempt casting");
    partypos::terrainSafe=false;Expect(!GauntletCasterSlot(&w.ranged,&w.collector,slot),"invalid terrain still rejects seat");partypos::terrainSafe=true;
    pullback::admittedRoute=false;Expect(!GauntletRouteAllowed(&w.ranged,slot),"public route admission remains authoritative");pullback::admittedRoute=true;
    pullback::emptyPath=true;Expect(!GauntletRouteAllowed(&w.ranged,slot),"empty native route rejected");pullback::emptyPath=false;

}
static void MovementDoesNotConsumeThreatTick()
{
    using namespace encounterposition::mechanics;
    {
        using namespace akilzon;
        World ramp;
        auto& progress=GauntletMemory(&ramp.collector);
        progress.rideArrived.clear();
        progress.rallyReleased=progress.followersReleased=true;
        progress.wallPassed.insert(ramp.collector.guid);
        progress.wallPassed.insert(ramp.ranged.guid);
        progress.rampNext[ramp.collector.guid]=GauntletRampCount;
        progress.rampNext[ramp.ranged.guid]=3;
        ramp.collector.y=1352; ramp.collector.mounted=true;
        ramp.ranged.x=221; ramp.ranged.y=1370; ramp.ranged.z=48;
        ramp.ranged.mounted=true;
        GauntletBeginFrame(&ramp.ranged);
        partypos::Slot side;
        Expect(GauntletSlot(&ramp.ranged,side) && GauntletNeedsMove(&ramp.ranged,side)
            && ExecuteMechanic(&ramp.ranged,&ramp.ranged.ai,side) && ramp.ranged.motion.pathMoves==1
            && ramp.ranged.movespline->FinalDestination().x==side.x,
            "camp entry launches the direct planned ramp leg");
        ramp.ranged.movespline->finalized=true;
        Expect(GauntletSlot(&ramp.ranged,side) && side.x==GauntletCampRamp[3].x && side.y==GauntletCampRamp[3].y
            && ExecuteMechanic(&ramp.ranged,&ramp.ranged.ai,side) && ramp.ranged.motion.pathMoves==2
            && ramp.ranged.movespline->FinalDestination().x==side.x,"camp entry keeps the native ramp point on the next action");
    }
    World w; w.FirstTwoDead();
    w.collector.x=w.collector.y=w.collector.z=0;
    for (Player* p : {&w.puller,&w.healer,&w.ranged}) p->x=p->y=p->z=0;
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
    w.collector.movespline->finalized = true; w.map.instance.phase=NOT_STARTED; akilzon::GauntletBeginFrame(&w.collector);
    Expect(ExecuteMechanic(&w.collector, &w.collector.ai, slot), "inactive gauntlet restores ordinary mechanism tick consumption");
    w.map.instance.phase=IN_PROGRESS;akilzon::GauntletBeginFrame(&w.collector);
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
    pullback::checkedRoute={{30,2,0},{30,21.01f,0}}; checked={{999,999,999}};
    Expect(!GauntletRouteAllowed(&w.ranged,slot,&checked) && checked.empty(), "wrong navigation endpoint clears caller output");
    pullback::checkedRoute={{30,2,0},{30,21.0f,0}};
    Expect(GauntletRouteAllowed(&w.ranged,slot,&checked) && checked.back().y==21.0f, "public one-yard endpoint tolerance preserves actual checked endpoint");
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
static void FullActionAndMountTicks()
{
    using namespace akilzon;
    using encounterposition::mechanics::RequiredMechanicRouteHazard;
    auto prepare = [](World& world)
    {
        GauntletMemory(&world.collector) = {};
        for (Player* member : {&world.collector, &world.puller, &world.healer, &world.ranged})
        { member->x = 225; member->y = 1400; member->z = 42; }
        GauntletBeginFrame(&world.ranged);
        partypos::slotAvailable = true;
        partypos::mechanicActive = true;
    };
    auto tick = [](World& world, BotMem& memory)
    {
        memory = {};
        GauntletBeginFrame(&world.ranged);
        GauntletSlot(&world.ranged, partypos::suppliedSlot);
        return TickGauntletRide(&world.ranged.ai, &memory, &world.ranged);
    };
    {
        World world;
        prepare(world);
        BotMem memory;
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 1
            && !GauntletMemory(&world.ranged).mountingResolved.count(world.ranged.guid)
            && memory.positionSlotAttempted && memory.positionSlotOwned && !memory.positionSlotConsumed
            && world.ranged.motion.splineLaunches == 1 && !memory.insideFsm,
            "failed mount action without a cast leaves retry available and executes walking action in the same tick");
        world.ranged.ai.mountAction = [&]() { world.ranged.mounted = true; return true; };
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 2
            && world.ranged.mounted && GauntletMemory(&world.ranged).mountingResolved.count(world.ranged.guid),
            "next tick retries a rejected mount action and acknowledges native mounted state");
        world.ranged.mounted = false;
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 2 && memory.positionSlotAttempted,
            "unexpected dismount after acknowledged success continues walking without another mount request");
    }
    {
        World world;
        prepare(world);
        BotMem memory;
        world.ranged.ai.mountAction = [&]() { world.ranged.casting = true; return true; };
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 1 && !memory.positionSlotAttempted
            && !GauntletMemory(&world.ranged).mountingResolved.count(world.ranged.guid),
            "accepted mount cast stays unresolved until mounted state exists");
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 1 && !memory.positionSlotAttempted,
            "active mount cast is allowed to finish without duplicate requests");
        world.ranged.casting = false;
        world.ranged.mounted = true;
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 1 && memory.positionSlotAttempted
            && GauntletMemory(&world.ranged).mountingResolved.count(world.ranged.guid),
            "completed cast mounted state resolves mounting and starts travel");
    }
    for (bool ownCombat : {false, true})
    {
        World world;
        prepare(world);
        BotMem memory;
        (ownCombat ? world.ranged : world.healer).combat = true;
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 0 && memory.positionSlotAttempted
            && GauntletMemory(&world.ranged).mountingResolved.count(world.ranged.guid)
            && world.ranged.motion.splineLaunches == 1,
            "self or party combat terminates mounting immediately and launches walking travel");
        world.ranged.combat = world.healer.combat = false;
        Expect(tick(world, memory) && world.ranged.ai.mountRequests == 0,
            "leaving combat does not restart an already resolved mount phase");
    }
    {
        World world;
        prepare(world);
        BotMem memory;
        world.healer.y = 1800;
        for (unsigned attempt = 1; attempt <= 3; ++attempt)
            Expect(tick(world, memory) && world.ranged.ai.mountRequests == attempt && memory.positionSlotAttempted,
                "repeated native refusal keeps movement available without a roster-readiness gate");
    }
    {
        World world;
        prepare(world);
        world.ranged.mounted = true;
        GauntletSlot(&world.ranged, partypos::suppliedSlot);
        auto const goal = partypos::suppliedSlot;
        pullback::checkedRoute = {{225,1400,42}, {229,1395,43}, {goal.x,goal.y,goal.z}};
        MoveToPartySlotAction action(&world.ranged.ai);
        Event event;
        unsigned const admissions = pullback::admissionCalls;
        Expect(action.Execute(event) && action.positionReserved && world.ranged.motion.splineLaunches == 1
            && world.ranged.motion.nativePathMoves == 0 && world.ranged.motion.navmesh && world.ranged.motion.complete
            && world.ranged.motion.movedPath.size() == 3 && world.ranged.motion.movedPath[1].x == 229
            && pullback::admissionCalls == admissions + 1,
            "complete production Execute preserves checked bent navmesh path through production ExecutePath");
        world.ranged.movespline->finalized = true;
        world.ranged.motion.launchAllowed = false;
        Expect(!action.Execute(event) && world.ranged.motion.splineLaunches == 1 && world.ranged.motion.nativePathMoves == 0,
            "native spline launch refusal propagates without MovePath fallback");
        world.ranged.motion.launchAllowed = true;
        world.ranged.motion.canChange = false;
        Expect(!action.Execute(event) && world.ranged.motion.splineLaunches == 1,
            "ExecutePath movement ownership rejection prevents launch");
        world.ranged.motion.canChange = true;
        world.ranged.motion.reserveAllowed = false;
        Expect(!action.Execute(event) && !action.positionReserved && world.ranged.motion.splineLaunches == 1,
            "full action reservation failure prevents launch");
        hazard::Hazard zone;
        for (auto owner : {MovementOwner::BossMechanic, MovementOwner::Formation, MovementOwner::Mechanic})
        {
            world.ranged.motion.requested = owner;
            Expect(RequiredMechanicRouteHazard(&world.ranged, zone) == (owner != MovementOwner::BossMechanic),
                "riding hazard filter applies only to BossMechanic requested ownership");
        }
        world.ranged.motion.requested = MovementOwner::BossMechanic;
        for (auto kind : {hazard::HazardKind::Other, hazard::HazardKind::PlayerAura})
        {
            zone.kind = kind;
            zone.spell = 33711;
            Expect(!RequiredMechanicRouteHazard(&world.ranged, zone), "riding ignores both ordinary and aura hazards");
        }
        GauntletMemory(&world.ranged).rideArrived.insert(world.ranged.guid);
        Expect(RequiredMechanicRouteHazard(&world.ranged, zone), "arrival restores ordinary hazard admission");
        encounterposition::mechanics::deferTouch = true;
        Expect(!RequiredMechanicRouteHazard(&world.ranged, zone), "existing Murmur deferred-touch exception is preserved");
        encounterposition::mechanics::deferTouch = false;
        Expect(RequiredMechanicRouteHazard(nullptr, zone), "null bot retains ordinary hazard filtering");
    }
}
int main()
{
    RideLifecycle(); CampAndDuties(); TankCombinations(); PatrolWindow(); OpeningPatrolRoute();
    RoutesAndFrame(); MovementDoesNotConsumeThreatTick(); RealRouteSafety(); FullActionAndMountTicks();
    std::cout<<checks<<" checks, "<<failures<<" failures\n";
    return failures?1:0;
}
