#pragma once
#include "Common.h"
#include "Movement/MoveSpline.h"

constexpr int MOVE_RUN = 1, DIST_CALC_NONE = 0, UNIT_STAT_NO_FREE_MOVE = 1, EVENT_JUMP = 1;
enum class MovementOwner { Native };
struct MotionMaster;
struct Map { uint32 GetCurrentUpdateDiff() const { return 100; } };
struct Unit
{
    G3D::Vector3 pos{0, 0, 0};
    Movement::MoveSpline spline;
    Movement::MoveSpline* movespline = &spline;
    Unit* victim = nullptr;
    MotionMaster* motion = nullptr;
    float speed = 7;
    uint32 entry = 24136;
    float GetPositionX() const { return pos.x; }
    float GetPositionY() const { return pos.y; }
    float GetPositionZ() const { return pos.z; }
    uint32 GetEntry() const { return entry; }
    Unit* GetVictim() const { return victim; }
    float GetSpeed(int) const { return speed; }
    float GetDistance(Unit* other, bool, int) const { return (pos - other->pos).squaredLength(); }
    bool hasUnitState(int) const { return false; }
    MotionMaster* GetMotionMaster() const { return motion; }
    std::string GetGuidStr() const { return "vortex-fixture"; }
};
struct Creature : Unit {};
struct Player : Unit
{
    bool eagle = true, soaks = true;
    Map map;
    Map* GetMap() { return &map; }
    float GetObjectBoundingRadius() const { return 0.5f; }
};
struct PathFinder
{
    static inline unsigned calls = 0;
    Movement::PointsArray path;
    PathFinder(Unit*, bool) {}
    void calculate(G3D::Vector3 from, G3D::Vector3 to, bool)
    { ++calls; to.y = std::min(4.0f, to.y); to.z = 44.769f; path = {from, to}; }
    bool IsPathExecutable() const { return true; }
    bool IsPathComplete() const { return false; }
    Movement::PointsArray const& getPath() const { return path; }
};
namespace Movement
{
inline bool GroundBotMaySettle(Unit const&) { return true; }
class MoveSplineInit
{
public:
    Unit& unit;
    MoveSplineInitArgs args;
    bool m_pathRejected = false;
    explicit MoveSplineInit(Unit& value) : unit(value) {}
    void SetWalk(bool) {}
    void SetVelocity(float value) { args.velocity = value; }
    void MovebyPath(PointsArray const&, int32 path_offset = 0);
    void MovebyPath(PointsArray const&, PathOrigin, bool, int32 path_offset = 0);
    int Launch()
    {
        auto trace = [](char const*) {};
        bool const pathEmpty = args.path.empty();
@GROUND_ADMISSION@
        unit.movespline->Initialize(args);
        return unit.movespline->Duration();
    }
};
@MOVE_BY_PATH@
}
struct KnockbackAirMovement
{
    Movement::MoveSplineInit& init;
    KnockbackAirMovement(Movement::MoveSplineInit& i, int, G3D::Vector3 const&, bool) : init(i) {}
};
struct MotionMaster
{
    Unit* m_owner;
    bool airborne = false;
    struct MovementScope { MovementScope(MotionMaster&, MovementOwner) {} };
    bool IsBotKnockback() const { return airborne; }
    bool CanChangeMovement() const { return true; } // Exercise default/native callers too.
    void MovementExpired(bool) { airborne = false; }
    void Mutate(KnockbackAirMovement* movement) { movement->init.Launch(); airborne = true; delete movement; }
    bool MoveBotKnockback(std::vector<G3D::Vector3> const&, float, bool);
};
namespace navobs { inline void OnServerJump(Unit*, float, float, float, float, float, float) {} }
struct PlayerbotAI
{
    Player* bot;
    unsigned stops = 0;
    bool CanMove();
    void StopMoving();
};
namespace ai::encounterlock { inline bool Active(Player*) { return false; } }
namespace ai::zuljin
{
inline std::vector<Creature*> winds;
inline bool Eagle(Player* bot) { return bot->eagle; }
inline bool EagleSoaks(Player* bot) { return bot->soaks; }
inline float VortexRadius() { return 4.0f; }
inline std::vector<Creature*> Vortexes(Player*) { return winds; }
inline bool CastFits(float distance, float radius, float speed, uint32 castMs, uint32 margin)
{ return distance > radius + speed * float(castMs + margin) / 1000; }
@VortexPathNear@
@EagleReturnSafe@
@CastWindow@
}
namespace hazard
{
struct Hazard { uint32 spell = 43120; };
inline uint8 VortexDodgeRoles(Player* bot, Unit* source, Hazard const& value)
{
    uint8 const roles = 15;
@DODGE_ROLE@
    return roles;
}
}
// END_API
#include <iostream>
@KNOCKBACK@
@CAN_MOVE@
@STOP@
namespace Movement
{
float computeFallTime(float, bool) { throw std::runtime_error("unexpected falling path"); }
float computeFallElevation(float, bool, float) { throw std::runtime_error("unexpected falling path"); }
float computeFallElevation(float) { throw std::runtime_error("unexpected falling path"); }
}
unsigned checks = 0, failures = 0;
void Check(bool value, char const* label)
{
    ++checks;
    if (!value) { ++failures; std::cout << "FAIL " << label << '\n'; }
}
void Chase(Creature& wind, Movement::PointsArray const& path, float speed)
{
    wind.pos = path.front();
    Movement::MoveSplineInitArgs args;
    args.path = path;
    args.pathOrigin = Movement::PathOrigin::Navmesh;
    args.velocity = speed;
    wind.spline.Initialize(args);
}
int main()
{
    using namespace ai::zuljin;
    Creature wind;
    Chase(wind, {{0,0,0}, {20,0,0}, {20,20,0}}, 10);
    Check(VortexPathNear(&wind, 8,0,1,1000), "crossing upcoming wind route is dangerous");
    Check(!VortexPathNear(&wind, 15,0,1,1000), "lookahead stops at native arrival time");
    Check(!VortexPathNear(&wind, 10,10,1,4000), "native corner is preserved instead of diagonal shortcut");
    Check(VortexPathNear(&wind, 20,8,1,3000), "native future corner leg is included");
    Check(VortexPathNear(&wind, 0,0,1,0), "current area remains unsafe at zero horizon");
    Check(!VortexPathNear(&wind, 8,0,1,0), "zero horizon does not forecast movement");
    wind.spline.updateState(2500); wind.pos = wind.spline.ComputePosition();
    Check(!VortexPathNear(&wind, 5,0,1,4000), "past route is not treated as upcoming");
    Check(VortexPathNear(&wind, 20,9,1,500), "prediction starts from current interpolation time");
    wind.spline.updateState(5000); wind.pos = wind.spline.ComputePosition();
    Check(!VortexPathNear(&wind, 8,0,1,5000), "finalized movement does not replay old route");
    Check(VortexPathNear(&wind, 20,20,1,5000), "finalized wind still has its damage circle");

    Player bot, other;
    MotionMaster motion{&bot}; bot.motion = &motion;
    PlayerbotAI ai{&bot};
    wind.victim = &other;
    Check(hazard::VortexDodgeRoles(&bot, &wind, {}) != 0, "ranged dodges a wind chasing another player");
    wind.victim = &bot;
    Check(hazard::VortexDodgeRoles(&bot, &wind, {}) == 0, "own chase retains spread and soak policy");
    bot.soaks = false;
    Check(hazard::VortexDodgeRoles(&bot, &wind, {}) != 0, "melee and HoT healers dodge own chase too");
    bot.soaks = true;
    wind.victim = &other;
    Chase(wind, {{-20,0,0}, {20,0,0}}, 10);
    winds = {&wind}; bot.pos = {0,0,0};
    Check(!CastWindow(&bot, 2000), "ranged healer cannot cast across a passing vortex route");
    bot.pos = {0,12,0};
    Check(CastWindow(&bot, 2000), "safe separated healer retains casting window");
    bot.pos = {0,0,0}; wind.victim = &bot;
    Check(CastWindow(&bot, 2000), "own targeted soak does not become general kiting");

    Chase(wind, {{0,0,0}, {0,0.01f,0}}, 0.01f);
    Movement::PointsArray crossing{{-10,0,0}, {10,0,0}};
    Check(EagleReturnSafe(&bot, crossing), "safe destination admits a route crossing a vortex");
    Check(!EagleReturnSafe(&bot, {{-10,0,0}, {0,0,0}}), "seat inside own chasing wind is refused");
    Check(EagleReturnSafe(&bot, {{-10,0,0}, {-10,8,0}, {10,8,0}, {10,0,0}}), "native detour around wind can return");
    Check(EagleReturnSafe(&bot, {{1,0,0},{10,0,0}}), "return may leave a wind already touching its start");
    Check(EagleReturnSafe(&bot, {{1,0,0},{0,0,0},{10,0,0}}), "return admits an unsafe intermediate point before a safe endpoint");
    Check(!EagleReturnSafe(&bot, {{1,0,0},{10,0,0},{1,0,0}}), "return cannot reenter after escape");
    Check(!EagleReturnSafe(&bot, {{1,0,0},{2,0,0}}), "return must finish outside the wind");
    Chase(wind, {{0,-10,0}, {0,10,0}}, 10);
    Check(EagleReturnSafe(&bot, crossing), "wind entering transit does not veto a clear endpoint");
    winds.clear();
    Check(EagleReturnSafe(&bot, crossing), "cleared route permits return");
    bot.eagle = false;
    Check(EagleReturnSafe(&bot, {}), "other phases are unaffected");

    Movement::PointsArray arc{{0,0,45.111f}, {0,2,45.5f}, {0,4,45.7f}, {0,6,45.5f}, {0,9,45.111f}};
    Check(motion.MoveBotKnockback(arc, 20, true), "production knockback launches a native spline");
    Check(PathFinder::calls == 0, "knockback never enters ground navmesh conversion");
    Check((bot.spline.FinalDestination() - arc.back()).length() < 0.0001f, "full knockback landing is preserved");
    Check(!bot.spline.HasNavmeshPath(), "physical knockback is not mislabeled as a navmesh route");
    bot.spline.updateState(bot.spline.Duration() / 2);
    Check(bot.spline.ComputePosition().z > 45.5f, "real spline retains airborne arc height");
    Check(!ai.CanMove(), "AI cannot move while knockback owns motion");
    ai.StopMoving(); Check(ai.stops == 0, "AI cannot stop forced motion even under native ownership");
    motion.airborne = false;
    Check(ai.CanMove(), "voluntary movement resumes after forced motion ends");
    ai.StopMoving(); Check(ai.stops == 1, "ordinary stop works after landing");
    Unit control;
    Movement::MoveSplineInit init(control);
    init.SetVelocity(20); init.MovebyPath(arc); init.Launch();
    Check(PathFinder::calls > 0 && control.spline.FinalDestination().y == 2,
        "unverified ordinary paths still use ground navigation (negative control)");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
