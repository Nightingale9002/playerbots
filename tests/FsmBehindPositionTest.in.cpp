// Production functions replace the five marked regions verbatim at test time.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <list>
#include <string>
#include <vector>
using uint32 = uint32_t;
using uint64 = uint64_t;
enum { CLASS_WARRIOR = 1, CLASS_PALADIN = 2, CLASS_ROGUE = 4, CLASS_SHAMAN = 7,
       CLASS_MAGE = 8, CLASS_DRUID = 11, FORM_CAT = 1, FORCED_MOVEMENT_RUN = 1,
       DIST_CALC_NONE = 0, PATHFIND_NOPATH = 1, PATHFIND_INCOMPLETE = 2 };
enum class MovementOwner { Combat };
enum class Spec { Other, Assassination };
namespace G3D {
struct Vector3 {
    float x = 0, y = 0, z = 0;
    Vector3() = default;
    Vector3(float a, float b, float c) : x(a), y(b), z(c) {}
    Vector3 operator-(Vector3 b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vector3 operator+(Vector3 b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vector3 operator*(float scale) const { return {x*scale, y*scale, z*scale}; }
    float squaredLength() const { return x*x+y*y+z*z; }
    float length() const { return std::sqrt(squaredLength()); }
};
}
namespace env {
bool canMove = true, higherOwner = false, tank = false, healer = false, melee = true, threatWait = false;
bool cover = false, aura = false, cone = false, front = false, pointSafe = true, pathSafe = true;
bool walkable = true, navmesh = true, terrain = true, los = true, idle = true, allowed = true, curator = false;
int pathProbes = 0, navCalls = 0;
}
struct Map {} world;
struct Spline {
    bool finalized = true;
    G3D::Vector3 end;
    bool Finalized() const { return finalized; }
    G3D::Vector3 FinalDestination() const { return end; }
};
struct MotionMaster {
    struct MovementScope { MovementScope(MotionMaster&, MovementOwner) {} };
    int moves = 0;
    G3D::Vector3 destination;
    bool CanChangeMovement() const { return !env::higherOwner; }
    void MovePoint(uint32, float x, float y, float z, int) { ++moves; destination = {x,y,z}; }
};
struct PlayerbotAI;
struct Unit {
    float x = 0, y = 0, z = 0, orientation = 0;
    Unit* victim = nullptr;
    uint32 map = 1, entry = 0;
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }
    float GetOrientation() const { return orientation; }
    Unit* GetVictim() const { return victim; }
    uint32 GetEntry() const { return entry; }
    uint32 GetMapId() const { return map; }
    uint32 GetInstanceId() const { return 1; }
    uint32 GetGUIDLow() const { return 1; }
    Map* GetMap() const { return &world; }
    bool IsInMap(Unit const* other) const { return other && map == other->map; }
    float GetDistance(float a, float b, float c, int = 0) const {
        return std::sqrt((x-a)*(x-a)+(y-b)*(y-b)+(z-c)*(z-c));
    }
};
struct Player : Unit {
    int klass = CLASS_WARRIOR, form = 0;
    bool petrified = false, transport = false;
    PlayerbotAI* ai = nullptr;
    MotionMaster motion;
    Spline spline;
    Spline* movespline = &spline;
    MotionMaster* GetMotionMaster() { return &motion; }
    PlayerbotAI* GetPlayerbotAI() const { return ai; }
    bool HasAura(int) const { return petrified; }
    int getClass() const { return klass; }
    int GetShapeshiftForm() const { return form; }
    float GetCombinedCombatReach(Unit*, bool) const { return 5; }
    void* GetTransport() const { return transport ? (void*)this : nullptr; }
};
struct PlayerbotAI {
    bool CanMove() const { return env::canMove; }
    static bool IsTank(Player*) { return env::tank; }
    static bool IsHeal(Player*) { return env::healer; }
    bool IsMelee(Player*) const { return env::melee; }
};
struct BotMem { Spec spec = Spec::Other; };
struct Snapshot { Player* bot; Unit* target; float dist = 3; };
struct Log { template<class... Args> void outError(char const*, Args...) {} } sLog;
struct PathFinder {
    Player* member;
    std::vector<G3D::Vector3> path;
    explicit PathFinder(Player* p) : member(p) {}
    bool calculate(float x, float y, float z) {
        ++env::navCalls; path = {{member->x,member->y,member->z},{x,y,z}}; return env::navmesh;
    }
    int getPathType() const { return env::navmesh ? 0 : PATHFIND_NOPATH; }
    auto const& getPath() const { return path; }
};
namespace ai {
namespace pullback {
struct Point { float x = 0, y = 0, z = 0; };
struct FailureDetails {
    char const* reason = nullptr;
    float radius = 0, distance = 0;
    uint64 sourceGuid = 0;
    uint32 sourceEntry = 0;
    Point obstacle, probe;
};
bool CombatPositionDiagnosticDue(Player*, bool = false) { return false; }
bool MoveAllowed(Player*, float, float, float, void* = nullptr, bool = false,
                 void* = nullptr, FailureDetails* = nullptr) { return env::allowed; }
}
namespace dpsfsm { namespace policy { bool IsCuratorFlare(uint32) { return env::curator; } } }
}
namespace threatwait { bool Active(PlayerbotAI*) { return env::threatWait; } }
namespace aurahazard { bool Active(Player*) { return env::aura; } }
namespace partypos {
struct CombatPositionDiagnostic {
    enum Check { Range, Behind, Terrain, Los, Idle, Hazard, Move, Walk, DetourBudget, Navmesh, Endpoint };
    bool idleObserved = false, storedObserved = false, moveObserved = false;
    unsigned rejected[11] = {}, first = 0;
    ai::pullback::Point firstProbe, idleProbe, storedA, storedB, moveProbe;
    ai::pullback::FailureDetails obstacle;
    char const* moveFailure = nullptr;
    bool Reject(Check, float, float, float) { return false; }
    void NoteIdle(float, float, float) {}
    void NoteStored(float, float, float, float) {}
    void NoteMove(float, float, float) {}
    template<class... Args> void IdleObstacle(Args...) {}
    template<class... Args> void StoredSegmentObstacle(Args...) {}
};
bool CastCoverActive(Player*) { return env::cover; }
bool TrackedConeEnemy(Player*) { return env::cone; }
std::list<Unit*> ScanHostiles(Player*, float) { return {}; }
float Dist2d(float x, float y, float a, float b) { return std::hypot(x-a,y-b); }
bool MeleeFrontUnsafe(Player*, Unit* target, float x, float) { return env::front && x > target->x + .1f; }
bool SafeFromHazards(Player*, float, float) { return env::pointSafe; }
bool PathSafeFromHazards(Player*, float, float, float, float, float, float) { ++env::pathProbes; return env::pathSafe; }
bool TerrainOK(Map*, float, float, float, float& ground, bool = false) { ground = 0; return env::terrain; }
bool SlotHasLosTo(Unit*, Map*, float, float, float) { return env::los; }
bool PathLooksWalkable(Map*, float, float, float, float, float, float, bool = false) { return env::walkable; }
bool SafeFromIdleHostiles(Player*, float, float, std::list<Unit*> const&) { return env::idle; }
bool EpochBreathUnsafe(Unit*, float, float) { return false; }
void EnforceSectors(float, float, float, int, float&, float&) {}
int AvoidMaskFor(uint32) { return 0; }
@IS_BEHIND@
bool FindCombatPositionAroundTarget(Player*, Unit*, float, float, float&, float&, float&,
    bool, bool, bool, bool, bool, CombatPositionDiagnostic*, std::function<bool(float,float,float)> const&);
@NEAREST@
@AROUND@
}
namespace ai::dpsfsm {
@NEEDS_BEHIND@
@GET_BEHIND@
}
int checks = 0, failures = 0;
std::string scenario;
void check(bool value, char const* message) {
    ++checks; if (!value) { ++failures; std::cerr << "FAIL " << scenario << ": " << message << '\n'; }
}
struct Scene {
    Player bot;
    Unit target, tank;
    PlayerbotAI ai;
    BotMem memory;
    Snapshot snapshot{&bot,&target,3};
    Scene(char const* label) {
        scenario = label;
        env::canMove = env::melee = env::pointSafe = env::pathSafe = env::walkable = true;
        env::navmesh = env::terrain = env::los = env::idle = env::allowed = true;
        env::higherOwner = env::tank = env::healer = env::threatWait = false;
        env::cover = env::aura = env::cone = env::front = env::curator = false;
        env::pathProbes = env::navCalls = 0;
        bot.ai = &ai; bot.y = 3; target.victim = &tank;
    }
    bool move() { return ai::dpsfsm::GetBehind(&ai, &memory, snapshot); }
    bool behindDestination() { return partypos::IsBehindTarget(&target,bot.motion.destination.x,bot.motion.destination.y); }
};
int main() {
    for (int klass : {CLASS_WARRIOR, CLASS_PALADIN, CLASS_SHAMAN}) {
        Scene s("ordinary physical melee safe side"); s.bot.klass = klass;
        check(ai::dpsfsm::NeedsBehind(&s.bot), "original physical class policy requests behind");
        check(s.move() && s.bot.motion.moves == 1 && s.behindDestination(), "safe side repositions to a real behind point");
    }
    for (int klass : {CLASS_ROGUE, CLASS_DRUID}) {
        Scene s("back skill positioning"); s.bot.klass = klass; s.memory.spec = Spec::Assassination; s.bot.form = FORM_CAT;
        check(s.move() && s.bot.motion.moves == 1 && s.behindDestination(), "back-required skill keeps behind positioning");
    }
    for (int klass : {CLASS_WARRIOR, CLASS_PALADIN, CLASS_SHAMAN}) {
        Scene s("target attacking self"); s.bot.klass = klass; s.target.victim = &s.bot;
        check(!s.move() && s.bot.motion.moves == 0 && !env::navCalls, "safe side is retained when target attacks this bot");
    }
    { Scene s("already behind"); s.bot.x = -2; s.bot.y = 1;
      check(!s.move() && s.bot.motion.moves == 0 && !env::navCalls, "existing behind position does not reissue movement"); }
    { Scene s("in-flight safe behind route"); s.bot.spline.finalized = false; s.bot.spline.end = {-2,0,0};
      check(s.move() && s.bot.motion.moves == 0, "valid existing behind spline retains ownership without reissuing"); }
    { Scene s("all paths cross hazards"); env::pathSafe = false;
      check(!s.move() && s.bot.motion.moves == 0 && env::pathProbes > 0, "production candidate and detour safety reject hazardous paths"); }
    { Scene s("points hazardous"); env::pointSafe = false;
      check(!s.move() && s.bot.motion.moves == 0, "hazardous behind candidates do not launch"); }
    { Scene s("navigation blocked"); env::walkable = env::navmesh = false;
      check(!s.move() && s.bot.motion.moves == 0 && env::navCalls > 0, "blocked straight and navmesh routes do not launch"); }
    { Scene s("cannot move"); env::canMove = false;
      check(!s.move() && s.bot.motion.moves == 0 && !env::navCalls, "CanMove rejection does not launch or plan a new route"); }
    { Scene s("higher position owner"); env::higherOwner = true;
      check(!s.move() && s.bot.motion.moves == 0 && !env::navCalls, "movement priority rejection preserves higher position owner"); }
    { Scene s("front danger when target attacks self"); s.target.victim = &s.bot; s.bot.x = 3; s.bot.y = 0; env::front = true;
      check(s.move() && s.bot.motion.moves == 1 && s.bot.motion.destination.x <= .1f, "self victim still escapes an unsafe front"); }
    { Scene s("movement gate denied"); env::allowed = false;
      check(!s.move() && s.bot.motion.moves == 0, "final movement permission denial prevents launch"); }
    { Scene s("tank policy"); env::tank = true;
      check(!ai::dpsfsm::NeedsBehind(&s.bot) && !s.move() && !s.bot.motion.moves, "tank is not sent behind"); }
    { Scene s("heal policy"); env::healer = true;
      check(!ai::dpsfsm::NeedsBehind(&s.bot) && !s.move() && !s.bot.motion.moves, "healer keeps existing side"); }
    { Scene s("ranged policy"); env::melee = false;
      check(!ai::dpsfsm::NeedsBehind(&s.bot) && !s.move() && !s.bot.motion.moves, "ranged member is not sent behind"); }
    { Scene s("threat wait policy"); env::threatWait = true;
      check(!ai::dpsfsm::NeedsBehind(&s.bot) && !s.move() && !s.bot.motion.moves, "ordinary threat wait does not force behind"); }
    for (int hold = 0; hold < 3; ++hold) {
        Scene s("encounter hold policy");
        if (hold == 0) env::cover = true;
        if (hold == 1) env::aura = true;
        if (hold == 2) env::cone = true;
        check(!s.move() && !s.bot.motion.moves, "encounter cover, aura or tracked cone retains position");
    }
    { Scene s("Curator flare policy"); s.bot.map = 532; env::curator = true;
      check(!s.move() && !s.bot.motion.moves, "Curator flare target preserves existing position"); }
    std::cout << "checks=" << checks << " failures=" << failures
              << "; production GetBehind/NeedsBehind/facing geometry and complete candidate solvers; explicit World/path/motion doubles\n";
    return failures ? 1 : 0;
}
