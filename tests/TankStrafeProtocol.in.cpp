#include "Common.h"
#include <iostream>
#include "Util/ByteBuffer.h"
#include "Movement/MoveSpline.h"
#include "Movement/packet_builder.h"
void ByteBufferException::PrintPosError() const {}
// INSERT_OPCODES
class WorldPacket : public ByteBuffer
{
public:
    Opcodes opcode;
    explicit WorldPacket(Opcodes value, size_t reserve = 200): ByteBuffer(reserve), opcode(value) {}
    void SetOpcode(Opcodes value) { opcode = value; }
};
struct PackedGuid { uint64 value; };
inline ByteBuffer& operator<<(ByteBuffer& buf, PackedGuid guid) { buf.appendPackGUID(guid.value); return buf; }
struct ObjectGuid
{
    uint64 value = 0;
    PackedGuid WriteAsPacked() const { return {value}; }
};
inline ByteBuffer& operator<<(ByteBuffer& buf, ObjectGuid guid) { return buf << guid.value; }
// INSERT_DECLARATIONS
inline ByteBuffer& operator<<(ByteBuffer& buf, MovementInfo const& movement) { movement.Write(buf); return buf; }
class GenericTransport
{
public:
    float offsetX = 100.f;
    PackedGuid GetPackGUID() const { return {99}; }
    void CalculatePassengerOffset(float& x, float&, float&, float*) { x -= offsetX; }
    void CalculatePassengerOrientation(float&) {}
};
class TransportInfo
{
public:
    ObjectGuid GetTransportGuid() const { return {}; }
    void GetLocalPosition(float&, float&, float&, float&) {}
};
class World { public: static inline uint32 now = 0; static uint32 GetCurrentMSTime() { return now; } };
struct Timer
{
    int left = 400;
    void Update(uint32 diff) { left -= diff; }
    bool Passed() const { return left <= 0; }
    void Reset(uint32 delay) { left = delay; }
};
struct MotionMaster
{
    bool IsBotKnockback() const { return false; }
    bool empty() const { return true; }
    int GetCurrentMovementGeneratorType() const { return 0; }
    void MoveFall() {}
};
class Unit; class Creature;
struct Map
{
    void CreatureRelocation(Creature*, float, float, float, float) {}
    uint32 GetCurrentClockTime() const { return World::now; }
};
struct Terrain { bool IsInWater(float, float, float) const { return false; } };
enum { TYPEID_UNIT = 3, TYPEID_PLAYER = 4, FALL_MOTION_TYPE = 1, UPDATEFLAG_LIVING = 0x20 };
constexpr float MAX_FALL_DISTANCE = 250;
class Unit
{
public:
    Position pos;
    MovementInfo m_movementInfo;
    Movement::MoveSpline spline;
    Movement::MoveSpline* movespline = &spline;
    Timer m_movesplineTimer;
    MotionMaster i_motionMaster;
    uint32 m_lastMoveTime = 0;
    bool player = true, controlled = false;
    bool groundSettle = false;
    float groundFloor = -12.428153f;
    GenericTransport* transport = nullptr;
    std::vector<WorldPacket> packets;
    Map map;
    Terrain terrain;
    float GetPositionX() const { return pos.x; }
    float GetPositionY() const { return pos.y; }
    float GetPositionZ() const { return pos.z; }
    float GetOrientation() const { return pos.o; }
    bool IsPlayer() const { return player; }
    int GetTypeId() const { return player ? TYPEID_PLAYER : TYPEID_UNIT; }
    bool IsAlive() const { return true; }
    bool IsInWorld() const { return true; }
    bool IsClientControlled() const { return controlled; }
    bool IsFlying() const { return false; }
    bool IsInWater() const { return false; }
    bool IsLevitating() const { return false; }
    bool IsHovering() const { return false; }
    GenericTransport* GetTransport() const { return transport; }
    TransportInfo* GetTransportInfo() const { return nullptr; }
    PackedGuid GetPackGUID() const { return {1}; }
    Map* GetMap() { return &map; }
    Terrain* GetTerrain() { return &terrain; }
    MotionMaster* GetMotionMaster() { return &i_motionMaster; }
    std::string GetGuidStr() const { return "fixture"; }
    float runSpeed = 7.f;
    float GetSpeed(UnitMoveType type) const { return type == MOVE_RUN_BACK ? 4.5f : runSpeed; }
    float GetXYFlagBasedSpeed() const { return GetXYFlagBasedSpeed(m_movementInfo.GetMovementFlags()); }
    float GetXYFlagBasedSpeed(uint32 moveFlags) const;
    void SetPosition(float x, float y, float z, float orientation) { pos = Position(x,y,z,orientation); }
    // World relocation is a test double; ground correction/dispatch is extracted production code.
    void UpdateSplinePosition();
    void SendMessageToAllWhoSeeMeMove(WorldPacket const& packet, ObjectGuid) { packets.push_back(packet); }
    void SendHeartBeat() { WorldPacket p(MSG_MOVE_HEARTBEAT); p << GetPackGUID() << m_movementInfo; packets.push_back(p); }
    void UpdateSplineMovement(uint32 diff);
    void DisableSpline();
    void EndSpline();
    void SetFacingTo(float ori);
    void BuildCreate(ByteBuffer* data, uint8 updateFlags) const;
};
class Player : public Unit
{
public:
    void HandleFall(MovementInfo const&) {}
    void SetFallInformation(uint32, float) {}
};
class Creature : public Unit {};
namespace Movement
{
    static uint32 splineCounter = 1;
    bool blocked = false;
    float wall = std::numeric_limits<float>::infinity();
    bool IsServerDrivenMover(Unit const& unit) { return !unit.controlled; }
    // Production bot-movement diagnostic callback (wired out in this fixture).
    void BotMoveTrace(Unit&, char const*, char const*, uint32, uint32, uint32, unsigned long,
        float, float, float, float, float, float) {}
    bool GroundBotMaySettle(Unit const& unit) { return unit.groundSettle; }
    bool GroundBotFloorZ(Unit const&,float,float,float,float,float&) { return false; }
    bool GroundBotRaisedFloorZ(Unit const& unit,float,float,float z,float& floor)
    {
        if (!unit.groundSettle || unit.groundFloor <= z) return false;
        floor = unit.groundFloor;
        return true;
    }
    bool GroundBotStopZ(Unit const&,float,float,float&) { return false; }
    bool ChecksMovementCollision(Unit const&) { return true; }
    float MovementSegmentFraction(Unit const&, Vector3 const& from, Vector3 const& to, bool = false)
    {
        if (blocked) return 0.f;
        if (to.y <= wall) return 1.f;
        return std::max(0.f, std::min(1.f, (wall-from.y)/(to.y-from.y)));
    }
    float computeFallTime(float, bool) { return 0; }
    float computeFallElevation(float, bool, float) { return 0; }
    float computeFallElevation(float) { return 0; }
    class MoveSplineInit
    {
    public:
        Unit& unit;
        MoveSplineInitArgs args;
        MoveSpline& move_spline;
        TransportInfo* transportInfo;
        GenericTransport* transport;
        explicit MoveSplineInit(Unit& value): unit(value), move_spline(*value.movespline), transportInfo(nullptr), transport(nullptr) {}
        void MoveTo(Vector3 const& p) { args.path = {p,p}; }
        void Stop(bool forceSend = false);
        int32 LaunchWire();
        int32 Launch() { return LaunchWire(); }
        void SetFacing(float angle) { args.facing.angle=angle; args.flags.EnableFacingAngle(); }
        void SetNativeMovement() { args.nativeMovement=true;args.playerMovement=false; }
        static void SendPlayerMovement(Unit& unit, bool stop = false, bool sendHeartbeat = true);
        static MovementFlags PlayerMovementDirection(Vector3 const& from, Vector3 const& to, float facing);
        static float PlayerMovementFacing(Vector3 const& from, Vector3 const& to, float preferred);
    };
    // INSERT_COLLISION
}
// INSERT_SPLINE
// INSERT_PACKETS
// INSERT_PRODUCTION
void Unit::BuildCreate(ByteBuffer* data, uint8 updateFlags) const
{
    // INSERT_CREATE
}
int failures = 0, checks = 0;
void check(bool good, char const* name)
{
    ++checks;
    if (!good) { ++failures; std::cout << "FAIL " << name << '\n'; }
}
struct Wire
{
    Opcodes opcode;
    uint32 flags,time;
    float x,y,z,o;
};
Wire decode(WorldPacket packet)
{
    uint8 mask = 0, extra = 0;
    uint32 fall = 0;
    packet >> mask;
    for (unsigned i=0;i<8;++i) if (mask & (1 << i)) { uint8 byte; packet >> byte; }
    Wire wire{packet.opcode,0,0,0,0,0,0};
    packet >> wire.flags >> extra >> wire.time >> wire.x >> wire.y >> wire.z >> wire.o >> fall;
    check(packet.rpos() == packet.size(), "player packet has complete 2.4.3 MovementInfo layout");
    return wire;
}
bool near(float a,float b) { return std::fabs(a-b)<0.002f; }
G3D::Vector3 monsterStop(WorldPacket packet,bool transport=false)
{
    auto skipGuid=[&] { uint8 mask=0;packet>>mask;for(unsigned i=0;i<8;++i)if(mask&(1<<i)){uint8 b;packet>>b;} };
    skipGuid(); if(transport)skipGuid();
    G3D::Vector3 p;uint32 id;uint8 kind;packet>>p.x>>p.y>>p.z>>id>>kind;
    check(kind==Movement::MonsterMoveStop&&packet.rpos()==packet.size(),"monster stop has complete packet layout");
    return p;
}
struct MonsterRoute
{
    Movement::PointsArray points;
    float facing=0;
    uint32 duration=0;
};
MonsterRoute decodeMonsterRoute(WorldPacket packet)
{
    if(packet.opcode!=SMSG_MONSTER_MOVE)
    {
        check(false,"native route retains monster-move dispatch");
        return {};
    }
    uint8 mask=0;
    packet>>mask;
    for(unsigned i=0;i<8;++i) if(mask&(1<<i)){uint8 byte;packet>>byte;}
    G3D::Vector3 start,end;
    uint32 id=0,flags=0,count=0;
    uint8 kind=0;
    MonsterRoute route;
    packet>>start.x>>start.y>>start.z>>id>>kind;
    check(packet.opcode==SMSG_MONSTER_MOVE&&id&&kind==Movement::MonsterMoveFacingAngle,"ordinary carry emits a facing monster spline");
    packet>>route.facing>>flags>>route.duration>>count>>end.x>>end.y>>end.z;
    check((flags&Movement::MoveSplineFlag::Runmode)&&count>0,"ordinary carry packet includes run mode and route points");
    route.points.push_back(start);
    G3D::Vector3 const middle=(start+end)/2.f;
    auto unpack=[](uint32 packed,unsigned shift,unsigned width)
    {
        int value=int((packed>>shift)&((1u<<width)-1));
        if(value&(1<<(width-1))) value-=1<<width;
        return float(value)*0.25f;
    };
    for(uint32 i=1;i<count;++i)
    {
        uint32 packed=0;packet>>packed;
        route.points.push_back(middle-G3D::Vector3(unpack(packed,0,11),unpack(packed,11,11),unpack(packed,22,10)));
    }
    route.points.push_back(end);
    check(packet.rpos()==packet.size(),"ordinary carry consumes every waypoint in the monster packet");
    return route;
}
bool launch(Player& bot, Movement::PointsArray path, float facing, bool playerProtocol = true, float speed = 5)
{
    Movement::MoveSplineInit init(bot);
    init.args.path = path;
    init.args.facing.angle = facing;
    init.args.flags.EnableFacingAngle();
    init.args.flags.runmode = true;
    init.args.velocity = speed;
    init.args.playerMovement = playerProtocol;
    if (!playerProtocol) init.SetNativeMovement();
    return init.LaunchWire() > 0;
}
void tick(Player& bot,uint32 diff)
{
    World::now += diff;
    bot.UpdateSplineMovement(diff);
}
int main()
{
    using Movement::Vector3;
    for(auto const& segment : {Vector3(-0.0005f,0,0),Vector3(0,0,0.5f)})
    {
        Player shortLeg;
        check(launch(shortLeg,{{0,0,0},segment,{5,0,0}},segment.x ? 0.f : M_PI_F),"short or vertical initial leg launches");
        for(auto const& packet : shortLeg.packets)
        {
            auto wire=decode(packet);
            check(!(wire.flags&MOVEFLAG_BACKWARD) && wire.opcode!=MSG_MOVE_START_BACKWARD,
                "zero-duration short/vertical leg never emits a backward start");
        }
    }
    Player automatic;
    Movement::MoveSplineInit autoInit(automatic);
    autoInit.args.path={{0,0,0},{4,0,0},{4,4,0}};
    autoInit.args.flags.runmode=true;
    check(autoInit.Launch()>0 && automatic.movespline->UsesPlayerMovement(),
        "production ground promotion selects direction packets without forcing final facing");
    auto automaticStart=decode(automatic.packets.back());
    check(automaticStart.flags==MOVEFLAG_FORWARD && near(automaticStart.o,0),
        "ordinary push/pull starts facing the first leg, not the final leg");
    tick(automatic,600);
    auto automaticTurn=decode(automatic.packets.back());
    check(automaticTurn.flags==MOVEFLAG_FORWARD && near(automaticTurn.o,M_PI_F/2),
        "unfaced route turns forward along the next checked leg");

    Player petFollow;
    check(launch(petFollow,{{0,0,0},{20,0,0}},0,false,7), "native follow launches");
    for(unsigned poll=1;poll<=6;++poll)
    {
        tick(petFollow,400);
        check(launch(petFollow,{{0,0,0},{20+2.8f*poll,0,0}},0,false,7), "native follow route extends with moving leader");
        check(petFollow.packets.back().opcode==SMSG_MONSTER_MOVE && !petFollow.movespline->UsesPlayerMovement(),
            "explicit follow keeps native route packets through production ground promotion");
    }
    check(std::all_of(petFollow.packets.begin(),petFollow.packets.end(),[](WorldPacket const& p){return p.opcode==SMSG_MONSTER_MOVE;})
        && std::fabs(petFollow.movespline->ComputePosition().x-16.8f)<0.02f,
        "native follow replans continuously at advertised run speed without direction/stop packets");
    ByteBuffer nativeCreate;
    petFollow.BuildCreate(&nativeCreate,UPDATEFLAG_LIVING);
    check(nativeCreate.size()>61 && petFollow.m_movementInfo.HasMovementFlag(MOVEFLAG_SPLINE_ENABLED),
        "new observers receive the active native follow spline");

    // A fixed preferred orientation cannot face every leg of a U-shaped route.
    // Compare the wire direction vector to the server leg on every update.
    Player uTurn;
    check(launch(uTurn,{{0,0,0},{2,0,0},{2,2,0},{-2,2,0}},0), "U-shaped pullback launches");
    std::size_t checkedPackets=0;
    while(!uTurn.movespline->Finalized())
    {
        tick(uTurn,50);
        while(checkedPackets<uTurn.packets.size())
        {
            auto wire=decode(uTurn.packets[checkedPackets++]);
            check(!(wire.flags&MOVEFLAG_BACKWARD) && wire.opcode!=MSG_MOVE_START_BACKWARD,
                "every pullback leg excludes backward flags and opcodes");
            if(!(wire.flags&(MOVEFLAG_FORWARD|MOVEFLAG_STRAFE_LEFT|MOVEFLAG_STRAFE_RIGHT)))continue;
            float localX=(wire.flags&MOVEFLAG_FORWARD)?1.f:0.f;
            float localY=(wire.flags&MOVEFLAG_STRAFE_LEFT)?1.f:((wire.flags&MOVEFLAG_STRAFE_RIGHT)?-1.f:0.f);
            float wireHeading=wire.o+std::atan2(localY,localX);
            auto target=uTurn.movespline->CurrentDestination();
            float legHeading=std::atan2(target.y-wire.y,target.x-wire.x);
            check(std::fabs(std::remainder(wireHeading-legHeading,2*M_PI_F))<0.002f,
                "direction and facing extrapolate along the active admitted leg");
        }
        check(near(uTurn.movespline->Speed(),7.f),"U-shaped route retains the same advertised run speed");
    }
    Player direct;
    check(launch(direct,{{0,0,0},{0,10,0}},0,false,7), "direct Idle-style route launches");
    auto const routeId=direct.movespline->GetId();
    auto const packetCount=direct.packets.size();
    direct.SetFacingTo(1.5f);
    check(!direct.movespline->Finalized()&&direct.movespline->GetId()==routeId
        &&direct.packets.size()==packetCount,"production facing leaves the active route and packets intact");
    tick(direct,400);
    check(direct.GetPositionY()>2.7f,"preserved direct route keeps advancing at run speed");
    tick(direct,2000);
    direct.SetFacingTo(1.5f);
    check(direct.movespline->Finalized()&&direct.movespline->GetId()!=routeId
        &&direct.movespline->isFacingAngle()&&near(direct.movespline->GetFacing().angle,1.5f),
        "stationary bot can still issue a facing spline after arrival");
    Player left;
    check(launch(left,{{0,0,0},{0,5,0}},0), "left carry launches");
    auto start = decode(left.packets.back());
    check(start.opcode==MSG_MOVE_START_STRAFE_LEFT && start.flags==MOVEFLAG_STRAFE_LEFT && near(start.o,0), "launch broadcasts visible left strafe facing enemy");
    check(!left.m_movementInfo.HasMovementFlag(MOVEFLAG_SPLINE_ENABLED), "server spline is absent from client movement flags");
    ByteBuffer create;
    left.BuildCreate(&create,UPDATEFLAG_LIVING);
    check(create.size()==61, "new observer gets MovementInfo and eight speeds without embedded spline");
    uint32 createFlags = 0;
    create >> createFlags;
    check(createFlags==MOVEFLAG_STRAFE_LEFT, "new observer receives strafe direction");
    size_t initial = left.packets.size();
    tick(left,400);
    check(left.packets.size()==initial, "position broadcast waits for 500 ms");
    tick(left,100);
    auto moving = decode(left.packets.back());
    check(moving.opcode==MSG_MOVE_HEARTBEAT && moving.y>2.4f && near(moving.y,left.movespline->ComputePosition().y)
        && near(moving.o,0) && moving.time==World::now, "500 ms heartbeat sends actual spline position and preserved facing");
    for (unsigned i=0;i<10;++i) tick(left,100);
    auto arrived = decode(left.packets.back());
    check(arrived.opcode==MSG_MOVE_STOP && !arrived.flags && near(arrived.y,5) && near(arrived.o,0), "arrival stops client at final position");
    check(!left.movespline->UsesPlayerMovement(), "arrival clears protocol mode");
    initial=left.packets.size(); tick(left,1000);
    check(left.packets.size()==initial, "arrival does not leave ongoing direction broadcasts");

    Player replanned;
    launch(replanned,{{0,0,0},{0,5,0}},0);
    tick(replanned,300);
    initial=replanned.packets.size();
    check(launch(replanned,{{0,1.5f,0},{0,5,0}},0), "same-direction carry route replans");
    check(replanned.packets.size()==initial, "same-direction replan avoids a client stop or redundant heartbeat");
    tick(replanned,200);
    auto replannedHeartbeat=decode(replanned.packets.back());
    check(replanned.packets.size()==initial+1 && replannedHeartbeat.opcode==MSG_MOVE_HEARTBEAT
        && replannedHeartbeat.y>2.4f && near(replannedHeartbeat.y,replanned.movespline->ComputePosition().y),
        "route replacement preserves the 500 ms correction deadline");

    Player following;
    launch(following,{{0,0,0},{10,0,0}},0,true,7);
    for (unsigned poll=1;poll<=6;++poll)
    {
        tick(following,400);
        size_t const beforeRepath=following.packets.size();
        check(launch(following,{{0,0,0},{10+2.8f*poll,0,0}},0,true,7),
            "moving leader extends the follow route by 2.8 yards");
        check(following.packets.size()==beforeRepath,
            "moving follow endpoint does not interrupt or restart the client animation");
    }
    unsigned followStops=0,followStarts=0;
    for (auto const& packet:following.packets)
    {
        followStops+=packet.opcode==MSG_MOVE_STOP;
        followStarts+=packet.opcode==MSG_MOVE_START_FORWARD;
    }
    std::cout << "follow starts=" << followStarts << " stops=" << followStops
        << " distance=" << following.movespline->ComputePosition().x << '\n';
    check(followStops==0 && followStarts==1 && std::fabs(following.movespline->ComputePosition().x-16.8f)<0.02f,
        "six follow polls retain one forward start and continuous advertised run speed");

    // Simulate the navmesh/floor mismatch from the outdoor packet capture. Follow
    // polls relocate every 100 ms, before the player protocol's 500 ms deadline.
    float const navZ=-12.7454f;
    Player grounded;
    grounded.groundSettle=true;
    grounded.SetPosition(0,0,navZ,0);
    check(launch(grounded,{{0,0,navZ},{-20,0,navZ}},0), "ground-corrected pullback route launches");
    size_t const groundStartPackets=grounded.packets.size();
    uint32 const groundStartTime=grounded.m_movementInfo.stime;
    for (unsigned poll=0;poll<4;++poll)
    {
        tick(grounded,100);
        grounded.UpdateSplinePosition();
    }
    check(grounded.packets.size()==groundStartPackets && near(grounded.GetPositionZ(),grounded.groundFloor)
        && near(grounded.movespline->ComputePosition().z,navZ),
        "player ground correction keeps the floor position without bypass heartbeats before deadline");
    tick(grounded,100);
    auto groundHeartbeat=decode(grounded.packets.back());
    check(grounded.packets.size()==groundStartPackets+1 && groundHeartbeat.opcode==MSG_MOVE_HEARTBEAT
        && !(groundHeartbeat.flags&MOVEFLAG_BACKWARD) && near(groundHeartbeat.x,-3.5f)
        && near(groundHeartbeat.z,grounded.groundFloor) && groundHeartbeat.time==World::now
        && groundHeartbeat.time>groundStartTime,
        "deadline heartbeat publishes corrected floor Z and a new timestamp through player dispatch");
    grounded.UpdateSplinePosition();
    check(grounded.packets.size()==groundStartPackets+1,
        "player floor relocation after deadline does not append a stale-timestamp heartbeat");
    for (unsigned poll=0;poll<5;++poll)
    {
        tick(grounded,100);
        grounded.UpdateSplinePosition();
    }
    auto nextGroundHeartbeat=decode(grounded.packets.back());
    check(grounded.packets.size()==groundStartPackets+2 && nextGroundHeartbeat.opcode==MSG_MOVE_HEARTBEAT
        && nextGroundHeartbeat.time-groundHeartbeat.time==500 && near(nextGroundHeartbeat.z,grounded.groundFloor),
        "repeated floor corrections preserve one fresh heartbeat per player sync deadline");

    Player nativeGround;
    nativeGround.groundSettle=true;
    nativeGround.SetPosition(0,0,navZ,0);
    check(launch(nativeGround,{{0,0,navZ},{-20,0,navZ}},0,false,4.5f), "native ground-corrected route launches");
    tick(nativeGround,100);
    size_t const nativeBeforeCorrection=nativeGround.packets.size();
    nativeGround.UpdateSplinePosition();
    auto nativeGroundHeartbeat=decode(nativeGround.packets.back());
    check(!nativeGround.movespline->UsesPlayerMovement() && nativeGround.packets.size()==nativeBeforeCorrection+1
        && nativeGroundHeartbeat.opcode==MSG_MOVE_HEARTBEAT && near(nativeGroundHeartbeat.z,nativeGround.groundFloor),
        "native spline keeps its existing floor-correction heartbeat");

    Player replannedTurn;
    launch(replannedTurn,{{0,0,0},{0,5,0}},0);
    tick(replannedTurn,300);
    check(launch(replannedTurn,{{0,1.5f,0},{-3,1.5f,0},{0,5,0}},0), "same-endpoint carry route replans through a new direction");
    auto replannedDirection=decode(replannedTurn.packets.back());
    check(!(replannedDirection.flags&MOVEFLAG_BACKWARD) && replannedTurn.movespline->Speed()==7.f,
        "same-endpoint replan turns without changing to backward movement or speed");

    Player right;
    launch(right,{{0,0,0},{0,-5,0}},0);
    check(decode(right.packets.back()).opcode==MSG_MOVE_START_STRAFE_RIGHT, "negative lateral direction starts right strafe");
    tick(right,100);
    Movement::MoveSplineInit explicitStop(right); explicitStop.Stop();
    auto stopped=decode(right.packets.back());
    check(stopped.opcode==MSG_MOVE_STOP && !stopped.flags && near(stopped.y,-0.7f) && near(stopped.o,0), "explicit stop clears strafe at actual position");
    check(right.movespline->Finalized() && !right.movespline->UsesPlayerMovement(), "explicit stop resets spline protocol mode");

    Player slowed;
    launch(slowed,{{0,0,0},{0,20,0}},0);
    tick(slowed,500);
    check(near(slowed.GetPositionY(),3.5f), "strafe starts at advertised run speed");
    slowed.runSpeed=3.5f;
    tick(slowed,500);
    check(near(slowed.GetPositionY(),5.25f), "active strafe follows a live slow without replanning");
    slowed.runSpeed=10.5f;
    tick(slowed,500);
    check(std::fabs(slowed.GetPositionY()-10.5f)<0.01f, "active strafe follows a live speed increase");

    Player backward;
    launch(backward,{{0,0,0},{-5,0,0}},0);
    auto back=decode(backward.packets.back());
    check(back.opcode!=MSG_MOVE_START_BACKWARD && !(back.flags&MOVEFLAG_BACKWARD), "pullback uses forward or sideways movement");
    check(near(backward.movespline->Speed(),backward.GetSpeed(MOVE_RUN)),
        "pullback animation and server spline use the advertised run speed");
    tick(backward,200); backward.DisableSpline();
    auto interrupted=decode(backward.packets.back());
    check(interrupted.opcode==MSG_MOVE_STOP && !interrupted.flags && near(interrupted.x,-1.4f), "DisableSpline interruption stops current client position");
    check(!backward.movespline->UsesPlayerMovement(), "DisableSpline clears protocol mode");

    Player corner;
    launch(corner,{{0,0,0},{0,1,0},{-4,1,0}},0);
    tick(corner,300);
    auto turn=decode(corner.packets.back());
    check(!(turn.flags&MOVEFLAG_BACKWARD) && near(corner.movespline->Speed(),7.f), "route bend turns forward/sideways at the same run speed");
    Movement::wall=1.5f;
    Player collision;
    launch(collision,{{0,0,0},{0,5,0}},0);
    uint32 const collisionId=collision.movespline->GetId();
    tick(collision,100); tick(collision,100); tick(collision,100); tick(collision,100);
    auto collisionStop=decode(collision.packets.back());
    check(collisionStop.opcode==MSG_MOVE_STOP && !collisionStop.flags && near(collisionStop.y,1.5f) && near(collisionStop.o,0), "collision stop broadcasts last safe position and facing");
    check(!collision.movespline->UsesPlayerMovement() && collision.movespline->GetId()!=collisionId, "collision resets protocol mode and replaces interrupted spline");
    Movement::wall=std::numeric_limits<float>::infinity();

    Player replacement;
    launch(replacement,{{0,0,0},{0,5,0}},0); tick(replacement,100);
    check(launch(replacement,{{0,0.5f,0},{5,0.5f,0}},0,false), "ordinary spline can replace carry");
    check(replacement.packets.back().opcode==SMSG_MONSTER_MOVE &&
        replacement.m_movementInfo.GetMovementFlags()==(MOVEFLAG_FORWARD|MOVEFLAG_SPLINE_ENABLED), "replacement restores ordinary forward spline and clears carry direction");
    Player ordinary;
    check(launch(ordinary,{{0,0,0},{0,5,0}},0,false), "default spline launches");
    check(ordinary.packets.back().opcode==SMSG_MONSTER_MOVE, "ordinary spline retains monster-move dispatch");
    initial=ordinary.packets.size(); tick(ordinary,100);
    check(ordinary.packets.size()==initial, "ordinary spline does not acquire player heartbeats");
    Player ordinaryCarry;
    Movement::PointsArray const checkedCarry{{0,0,0},{0,1,0},{-3,1,0}};
    float const carryFacing=0.35f;
    check(launch(ordinaryCarry,checkedCarry,carryFacing,false,ordinaryCarry.GetSpeed(MOVE_RUN_BACK)),"ordinary carry route launches with explicit backpedal speed");
    auto carryWire=decodeMonsterRoute(ordinaryCarry.packets.back());
    bool complete=carryWire.points.size()==checkedCarry.size();
    for(std::size_t i=0;complete&&i<checkedCarry.size();++i)
        complete=near(carryWire.points[i].x,checkedCarry[i].x)&&near(carryWire.points[i].y,checkedCarry[i].y)&&near(carryWire.points[i].z,checkedCarry[i].z);
    check(complete,"monster spline sends the checked start, corner and endpoint to observers");
    check(!ordinaryCarry.movespline->UsesPlayerMovement()&&near(carryWire.facing,carryFacing)
        &&near(ordinaryCarry.movespline->Speed(),4.5f)&&carryWire.duration==ordinaryCarry.movespline->Duration(),
        "ordinary carry preserves facing and explicit velocity in the complete route duration");
    uint32 const cornerTime=ordinaryCarry.movespline->ComputeTimeToIndex(ordinaryCarry.movespline->_Spline().first()+1);
    tick(ordinaryCarry,cornerTime);
    auto carryAt=ordinaryCarry.movespline->ComputePosition();
    check(near(carryAt.x,0)&&near(carryAt.y,1),"server carry reaches the admitted corner before turning");
    tick(ordinaryCarry,100);
    carryAt=ordinaryCarry.movespline->ComputePosition();
    check(carryAt.x<0&&near(carryAt.y,1),"server carry follows the next leg instead of cutting across the bend");
    Player finalized;
    launch(finalized,{{0,0,0},{0,5,0}},0); tick(finalized,100); finalized.EndSpline();
    auto finalizedStop=decode(finalized.packets.back());
    check(finalizedStop.opcode==MSG_MOVE_STOP && !finalizedStop.flags && near(finalizedStop.y,5) &&
        !finalized.movespline->UsesPlayerMovement(), "EndSpline finalizes position and clears protocol mode");
    uint32 const expected[] = { MOVEFLAG_FORWARD, MOVEFLAG_FORWARD|MOVEFLAG_STRAFE_LEFT, MOVEFLAG_STRAFE_LEFT,
        MOVEFLAG_STRAFE_LEFT, MOVEFLAG_STRAFE_LEFT, MOVEFLAG_STRAFE_RIGHT,
        MOVEFLAG_STRAFE_RIGHT, MOVEFLAG_FORWARD|MOVEFLAG_STRAFE_RIGHT };
    for (unsigned i=0;i<8;++i)
    {
        Player direction;
        float const facing=0.75f,angle=facing+i*M_PI_F/4.f;
        launch(direction,{{0,0,0},{5*std::cos(angle),5*std::sin(angle),0}},facing);
        auto wire=decode(direction.packets.back());
        check((wire.flags==expected[i] || (i==4 && wire.flags==MOVEFLAG_STRAFE_RIGHT))
            && !(wire.flags&MOVEFLAG_BACKWARD), "eight route headings choose legal forward/sideways movement");
        float const relative=std::remainder(angle-wire.o,2*M_PI_F);
        check(near(relative,std::round(relative/(M_PI_F/4))*(M_PI_F/4)),
            "wire facing and direction reproduce the exact route heading");
    }
    Player invalid;
    invalid.controlled=true;
    check(!launch(invalid,{{0,0,0},{0,5,0}},0), "opt-in rejects real controlled players");
    Player npc; npc.player=false;
    check(!launch(npc,{{0,0,0},{0,5,0}},0), "opt-in rejects NPCs");
    Player directNpc; directNpc.player=false;
    launch(directNpc,{{0,0,0},{100,0,0}},0,false);tick(directNpc,300);
    Movement::MoveSplineInit directNpcStop(directNpc);directNpcStop.Stop(true);
    auto npcWire=monsterStop(directNpc.packets.back());
    check(near(directNpc.GetPositionX(),npcWire.x)&&near(npcWire.x,1.5f),"ordinary stop relocates between 400 ms samples");
    check(near(directNpc.m_movementInfo.pos.x,npcWire.x),"ordinary stop synchronizes MovementInfo for new observers");
    tick(directNpc,5000);
    check(near(directNpc.GetPositionX(),npcWire.x),"ordinary stop does not retain a persistent server/client gap");
    ByteBuffer stoppedCreate;directNpc.BuildCreate(&stoppedCreate,UPDATEFLAG_LIVING);stoppedCreate.rpos(9);
    float stoppedCreateX=0;stoppedCreate>>stoppedCreateX;
    check(near(stoppedCreateX,npcWire.x),"stopped Create and old observer share the same position");
    Player interruptedNpc;interruptedNpc.player=false;
    launch(interruptedNpc,{{0,0,0},{100,0,0}},0,false);tick(interruptedNpc,300);
    // InterruptMoving performs relocateOnly before finalizing the spline.
    auto interruptedPosition=interruptedNpc.spline.ComputePosition();
    interruptedNpc.SetPosition(interruptedPosition.x,interruptedPosition.y,interruptedPosition.z,interruptedPosition.orientation);
    interruptedNpc.spline._Interrupt();
    Movement::MoveSplineInit interruptedNpcStop(interruptedNpc);interruptedNpcStop.Stop(true);
    auto interruptedNpcWire=monsterStop(interruptedNpc.packets.back());
    check(near(interruptedNpc.m_movementInfo.pos.x,interruptedNpcWire.x),"already interrupted stop synchronizes MovementInfo");
    Player transportedNpc;transportedNpc.player=false;GenericTransport transport;
    transportedNpc.transport=&transport;transportedNpc.SetPosition(100,0,0,0);
    launch(transportedNpc,{{0,0,0},{100,0,0}},0,false);transportedNpc.spline.updateState(300);
    Movement::MoveSplineInit transportedStop(transportedNpc);transportedStop.Stop(true);
    auto localStop=monsterStop(transportedNpc.packets.back(),true);
    check(near(localStop.x,1.5f)&&near(transportedNpc.GetPositionX(),101.5f)&&
        near(transportedNpc.m_movementInfo.pos.x,101.5f),"transport stop keeps packet local and authoritative position global");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures?1:0;
}
