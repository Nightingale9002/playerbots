#include "Common.h"
#include <iostream>
#include <utility>
#include "Util/ByteBuffer.h"
void ByteBufferException::PrintPosError() const {}
// INSERT_DECLARATIONS
class WorldPacket : public ByteBuffer
{
public:
    Opcodes opcode;
    explicit WorldPacket(Opcodes value, size_t reserve = 200): ByteBuffer(reserve), opcode(value) {}
    Opcodes GetOpcode() const { return opcode; }
};
struct PackedGuid { uint64 value; };
inline ByteBuffer& operator<<(ByteBuffer& data, PackedGuid guid)
{
    data.appendPackGUID(guid.value);
    return data;
}
struct Anticheat
{
    std::vector<std::pair<Opcodes, uint32>> orders;
    std::vector<std::pair<uint32, float>> serverSpeeds;
    void OrderSent(Opcodes op, uint32 counter) { orders.emplace_back(op, counter); }
    void ServerSpeedChange(uint32 type, float speed) { serverSpeeds.emplace_back(type, speed); }
};
struct Session
{
    uint32 counter = 41;
    std::vector<WorldPacket> privatePackets;
    Anticheat anticheat;
    uint32 GetOrderCounter() const { return counter; }
    void IncrementOrderCounter() { ++counter; }
    void SendPacket(WorldPacket const& packet) { privatePackets.push_back(packet); }
    Anticheat* GetAnticheat() { return &anticheat; }
};
enum { TYPEID_UNIT = 3, TYPEID_PLAYER = 4 };
class Player;
class Unit
{
public:
    bool player = false, clientControlled = false;
    uint64 guid = 59;
    Player* controller = nullptr;
    float m_speed_rate[MAX_MOVE_TYPE];
    std::vector<WorldPacket> observerPackets;
    std::vector<Unit*> children;
    uint32 propagated = 0, controlledCalls = 0, controlledMask = 0;
    uint32 updateCalls = 0;
    UnitMoveType lastUpdateType = MOVE_WALK;
    bool lastUpdateForced = false;
    Unit() { std::fill(m_speed_rate, m_speed_rate + MAX_MOVE_TYPE, 1.f); }
    bool IsPlayer() const { return player; }
    uint8 GetTypeId() const { return player ? TYPEID_PLAYER : TYPEID_UNIT; }
    bool IsClientControlled() const { return clientControlled; }
    Player const* GetControllingPlayer() const { return controller; }
    PackedGuid GetPackGUID() const { return {guid}; }
    float GetSpeed(UnitMoveType type) const;
    void SetSpeedRate(UnitMoveType type, float rate, bool forced);
    void propagateSpeedChange() { ++propagated; }
    void SendMessageToSet(WorldPacket const& packet, bool) { observerPackets.push_back(packet); }
    void UpdateSpeed(UnitMoveType type, bool forced)
    {
        ++updateCalls; lastUpdateType = type; lastUpdateForced = forced;
    }
    template<class F> void CallForAllControlledUnits(F const& fun, uint32 mask)
    {
        ++controlledCalls; controlledMask = mask;
        for (Unit* child : children) fun(child);
    }
};
class Player : public Unit
{
public:
    bool real = false;
    uint32 m_forced_speed_changes[MAX_MOVE_TYPE] = {};
    Session session;
    Player() { player = true; clientControlled = true; controller = this; }
    bool isRealPlayer() { return real; }
    Session* GetSession() { return &session; }
};
namespace Movement
{
// INSERT_CLASSIFIER
}
// INSERT_PRODUCTION
static unsigned checks = 0, failures = 0;
static void check(bool ok, char const* text)
{
    ++checks;
    if (!ok) { ++failures; std::cout << "FAIL " << text << '\n'; }
}
static bool near(float a, float b) { return std::abs(a - b) < .00001f; }
static uint64 readGuid(ByteBuffer& data)
{
    uint8 mask = data.read<uint8>(); uint64 value = 0;
    for (unsigned i = 0; i < 8; ++i)
        if (mask & (1 << i)) value |= uint64(data.read<uint8>()) << (i * 8);
    return value;
}
static void broadcast(Unit const& unit, float speed, char const* message)
{
    check(unit.observerPackets.size() == 1, message);
    if (unit.observerPackets.size() != 1) return;
    WorldPacket packet = unit.observerPackets.front();
    check(packet.GetOpcode() == SMSG_SPLINE_SET_RUN_SPEED, "observer receives native RUN speed opcode");
    check(readGuid(packet) == unit.guid, "observer speed payload names the changed mover");
    check(near(packet.read<float>(), speed), "observer speed payload carries actual absolute RUN speed");
    check(packet.rpos() == packet.size(), "observer speed packet has exact production wire size");
}
static void forcedOrder(Player& owner, uint64 mover, float speed)
{
    check(owner.session.privatePackets.size() == 1, "real controller receives one forced speed order");
    if (owner.session.privatePackets.size() != 1) return;
    WorldPacket packet = owner.session.privatePackets.front();
    check(packet.GetOpcode() == SMSG_FORCE_RUN_SPEED_CHANGE, "real controller retains forced RUN opcode");
    check(readGuid(packet) == mover, "forced order names the changed mover");
    check(packet.read<uint32>() == 41, "forced order retains current ACK counter");
    check(packet.read<uint8>() == 0, "forced RUN retains client tracking byte");
    check(near(packet.read<float>(), speed), "forced order carries actual absolute RUN speed");
    check(packet.rpos() == packet.size(), "forced order retains exact production wire size");
    check(owner.session.counter == 42, "forced handshake increments order counter");
    check(owner.session.anticheat.orders.size() == 1 &&
          owner.session.anticheat.orders.front() == std::make_pair(SMSG_FORCE_RUN_SPEED_CHANGE, uint32(41)),
          "forced handshake records expected anticheat ACK order");
    check(owner.session.anticheat.serverSpeeds.empty(), "forced handshake does not substitute server-speed notice");
}
int main()
{
    Player bot;
    Unit pet;
    bot.children.push_back(&pet);
    bot.m_speed_rate[MOVE_RUN] = 2.f;
    check(Movement::IsServerDrivenMover(bot), "non-real player is classified by production server-driven helper");
    check(near(bot.GetSpeed(MOVE_RUN), 14.f), "bot starts with actual mounted RUN 14");
    bot.SetSpeedRate(MOVE_RUN, 1.08f, true);
    check(near(bot.GetSpeed(MOVE_RUN), 7.56f), "forced bot dismount changes server RUN to 7.56");
    broadcast(bot, 7.56f, "forced bot dismount reaches observers without a client ACK");
    check(bot.session.privatePackets.empty(), "server-driven bot receives no private forced speed order");
    check(bot.m_forced_speed_changes[MOVE_RUN] == 0 && bot.session.counter == 41,
          "server-driven bot does not accumulate impossible ACKs");
    check(bot.session.anticheat.orders.empty(), "server-driven bot records no impossible anticheat ACK");
    check(bot.session.anticheat.serverSpeeds.size() == 1 &&
          bot.session.anticheat.serverSpeeds.front().first == MOVE_RUN &&
          near(bot.session.anticheat.serverSpeeds.front().second, 7.56f),
          "server-driven bot updates anticheat through existing server-speed path");
    check(bot.propagated == 1, "bot speed propagation still runs on actual change");
    check(pet.updateCalls == 1 && pet.lastUpdateType == MOVE_RUN && pet.lastUpdateForced,
          "controlled units still receive the original speed update request");
    check(bot.controlledMask == (CONTROLLED_PET | CONTROLLED_GUARDIANS | CONTROLLED_CHARM | CONTROLLED_MINIPET),
          "controlled-unit propagation mask is preserved");
    bot.SetSpeedRate(MOVE_RUN, 1.08f, true);
    check(bot.observerPackets.size() == 1 && bot.session.privatePackets.empty(),
          "unchanged bot speed does not send duplicate observer or forced packets");
    check(bot.propagated == 1 && bot.session.anticheat.serverSpeeds.size() == 1,
          "unchanged speed does not re-propagate a server-speed change");
    check(pet.updateCalls == 2, "unchanged parent retains existing controlled-unit update semantics");

    Player human;
    human.real = true; human.guid = 14792;
    check(!Movement::IsServerDrivenMover(human), "real player stays outside server-driven speed routing");
    human.SetSpeedRate(MOVE_RUN, 1.08f, true);
    check(human.observerPackets.empty(), "real player forced speed waits for existing ACK broadcast");
    check(human.m_forced_speed_changes[MOVE_RUN] == 1, "real player forced ACK accounting is preserved");
    forcedOrder(human, human.guid, 7.56f);

    Player npcController;
    npcController.real = true;
    Unit controlledCreature;
    controlledCreature.clientControlled = true;
    controlledCreature.controller = &npcController;
    controlledCreature.guid = 7001;
    check(!Movement::IsServerDrivenMover(controlledCreature), "client-controlled creature retains native classification");
    controlledCreature.SetSpeedRate(MOVE_RUN, 1.08f, true);
    check(controlledCreature.observerPackets.empty(), "real controlled creature retains ACK-based observer update");
    check(npcController.m_forced_speed_changes[MOVE_RUN] == 1, "controlled creature accounts ACK on its real controller");
    forcedOrder(npcController, controlledCreature.guid, 7.56f);

    Player unforcedHuman;
    unforcedHuman.real = true;
    unforcedHuman.SetSpeedRate(MOVE_RUN, 1.08f, false);
    broadcast(unforcedHuman, 7.56f, "unforced real-player update still broadcasts directly");
    check(unforcedHuman.session.privatePackets.empty() && unforcedHuman.m_forced_speed_changes[MOVE_RUN] == 0,
          "unforced real-player update does not acquire a forced ACK");
    check(unforcedHuman.session.anticheat.serverSpeeds.size() == 1,
          "unforced real-player anticheat server-speed path is preserved");

    Player unforcedBot;
    unforcedBot.SetSpeedRate(MOVE_RUN, 1.08f, false);
    broadcast(unforcedBot, 7.56f, "unforced bot update preserves existing observer routing");
    check(unforcedBot.session.privatePackets.empty() && unforcedBot.session.anticheat.serverSpeeds.size() == 1,
          "unforced bot update preserves existing ACK-free anticheat routing");

    Unit npc;
    npc.SetSpeedRate(MOVE_RUN, 1.08f, true);
    broadcast(npc, 7.56f, "uncontrolled creature forced update keeps existing broadcast branch");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
