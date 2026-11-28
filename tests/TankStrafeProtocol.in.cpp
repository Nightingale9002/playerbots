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
    bool IsLevitating() const { return false; }
    bool IsHovering() const { return false; }
    GenericTransport* GetTransport() const { return transport; }
    TransportInfo* GetTransportInfo() const { return nullptr; }
    PackedGuid GetPackGUID() const { return {1}; }
    Map* GetMap() { return &map; }
    Terrain* GetTerrain() { return &terrain; }
    std::string GetGuidStr() const { return "fixture"; }
    float GetSpeed(UnitMoveType type) const { return type == MOVE_RUN_BACK ? 4.5f : 7.f; }
    void SetPosition(float x, float y, float z, float orientation) { pos = Position(x,y,z,orientation); }
    // World relocation is a test double; interpolation and facing are production MoveSpline.
    void UpdateSplinePosition()
    {
        auto p = spline.ComputePosition();
        if (transport) p.x += transport->offsetX;
        SetPosition(p.x,p.y,p.z,p.orientation);
        if (!player) m_movementInfo.ChangePosition(p.x,p.y,p.z,p.orientation);
    }
    void SendMessageToAllWhoSeeMeMove(WorldPacket const& packet, ObjectGuid) { packets.push_back(packet); }
    void SendHeartBeat() { WorldPacket p(MSG_MOVE_HEARTBEAT); p << GetPackGUID() << m_movementInfo; packets.push_back(p); }
    void UpdateSplineMovement(uint32 diff);
    void DisableSpline();
    void EndSpline();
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
    bool GroundBotMaySettle(Unit const&) { return false; }
    bool GroundBotFloorZ(Unit const&,float,float,float,float,float&) { return false; }
    bool GroundBotStopZ(Unit const&,float,float,float&) { return false; }
    bool ChecksMovementCollision(Unit const&) { return true; }
    bool MovementSegmentClear(Unit const&, Vector3 const&, Vector3 const& to) { return !blocked && to.y <= wall; }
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
        static void SendPlayerMovement(Unit& unit, bool stop = false);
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
bool launch(Player& bot, Movement::PointsArray path, float facing, bool playerProtocol = true)
{
    Movement::MoveSplineInit init(bot);
    init.args.path = path;
    init.args.facing.angle = facing;
    init.args.flags.EnableFacingAngle();
    init.args.flags.runmode = true;
    init.args.velocity = 5;
    init.args.playerMovement = playerProtocol;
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
    tick(left,50);
    check(left.packets.size()==initial, "position broadcast waits for 100 ms");
    tick(left,50);
    auto moving = decode(left.packets.back());
    check(moving.opcode==MSG_MOVE_HEARTBEAT && near(moving.y,0.5f) && near(moving.o,0) && moving.time==World::now, "100 ms heartbeat sends actual spline position and preserved facing");
    for (unsigned i=0;i<10;++i) tick(left,100);
    auto arrived = decode(left.packets.back());
    check(arrived.opcode==MSG_MOVE_STOP && !arrived.flags && near(arrived.y,5) && near(arrived.o,0), "arrival stops client at final position");
    check(!left.movespline->UsesPlayerMovement(), "arrival clears protocol mode");
    initial=left.packets.size(); tick(left,1000);
    check(left.packets.size()==initial, "arrival does not leave ongoing direction broadcasts");

    Player right;
    launch(right,{{0,0,0},{0,-5,0}},0);
    check(decode(right.packets.back()).opcode==MSG_MOVE_START_STRAFE_RIGHT, "negative lateral direction starts right strafe");
    tick(right,100);
    Movement::MoveSplineInit explicitStop(right); explicitStop.Stop();
    auto stopped=decode(right.packets.back());
    check(stopped.opcode==MSG_MOVE_STOP && !stopped.flags && near(stopped.y,-0.5f) && near(stopped.o,0), "explicit stop clears strafe at actual position");
    check(right.movespline->Finalized() && !right.movespline->UsesPlayerMovement(), "explicit stop resets spline protocol mode");

    Player backward;
    launch(backward,{{0,0,0},{-5,0,0}},0);
    auto back=decode(backward.packets.back());
    check(back.opcode==MSG_MOVE_START_BACKWARD && back.flags==MOVEFLAG_BACKWARD, "backpedal broadcasts backward without forward");
    tick(backward,200); backward.DisableSpline();
    auto interrupted=decode(backward.packets.back());
    check(interrupted.opcode==MSG_MOVE_STOP && !interrupted.flags && near(interrupted.x,-1), "DisableSpline interruption stops current client position");
    check(!backward.movespline->UsesPlayerMovement(), "DisableSpline clears protocol mode");

    Player corner;
    launch(corner,{{0,0,0},{0,1,0},{-4,1,0}},0);
    tick(corner,300);
    auto turn=decode(corner.packets.back());
    check(turn.opcode==MSG_MOVE_START_BACKWARD && turn.flags==MOVEFLAG_BACKWARD && near(turn.o,0), "route bend changes strafe to backward while keeping facing");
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
    Player finalized;
    launch(finalized,{{0,0,0},{0,5,0}},0); tick(finalized,100); finalized.EndSpline();
    auto finalizedStop=decode(finalized.packets.back());
    check(finalizedStop.opcode==MSG_MOVE_STOP && !finalizedStop.flags && near(finalizedStop.y,5) &&
        !finalized.movespline->UsesPlayerMovement(), "EndSpline finalizes position and clears protocol mode");
    uint32 const expected[] = { MOVEFLAG_FORWARD, MOVEFLAG_FORWARD|MOVEFLAG_STRAFE_LEFT, MOVEFLAG_STRAFE_LEFT,
        MOVEFLAG_BACKWARD|MOVEFLAG_STRAFE_LEFT, MOVEFLAG_BACKWARD, MOVEFLAG_BACKWARD|MOVEFLAG_STRAFE_RIGHT,
        MOVEFLAG_STRAFE_RIGHT, MOVEFLAG_FORWARD|MOVEFLAG_STRAFE_RIGHT };
    for (unsigned i=0;i<8;++i)
    {
        Player direction;
        float const facing=0.75f,angle=facing+i*M_PI_F/4.f;
        launch(direction,{{0,0,0},{5*std::cos(angle),5*std::sin(angle),0}},facing);
        auto wire=decode(direction.packets.back());
        check(wire.flags==expected[i] && near(wire.o,facing), "eight directions rotate with fixed facing");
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
