#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <mutex>
#include <utility>
#include <vector>
using uint32 = uint32_t;
using ObjectGuid = uint32;
struct SpellAuraHolder { uint32 GetAuraApplyTime() const { return 1; } } form;
struct Group { uint32 id = 1; uint32 GetId() const { return id; } } group;
struct Creature {
    bool eagle = true;
    ObjectGuid GetObjectGuid() const { return 1; }
    SpellAuraHolder* GetSpellAuraHolder(uint32) { return eagle ? &form : nullptr; }
    float GetPositionX() const { return 0; }
    float GetPositionY() const { return 700; }
    float GetPositionZ() const { return 45; }
} boss;
struct Player {
    uint32 guid;
    bool tank = false, healer = false, soak = true;
    float range = 30, x = 0, y = 700;
    uint32 GetGUIDLow() const { return guid; }
    uint32 GetInstanceId() const { return 1; }
    Group* GetGroup() const { return &group; }
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetCombinedCombatReach(Creature*, bool) const { return 5; }
};
struct PlayerbotAI {
    static bool IsTank(Player* p) { return p->tank; }
    static bool IsHeal(Player* p) { return p->healer; }
};
struct Logger { template<class... T> void outError(T...) {} } sLog;
namespace zuljin {
constexpr uint32 EagleForm = 42606;
bool EagleSoaks(Player* p) { return !p->tank && p->soak; }
float VortexRadius() { return 4; }
}
namespace partypos { struct Slot { uint32 guid = 0; float x = 0, y = 0, z = 0; }; }
struct PathFinder {
    explicit PathFinder(Player*) {}
    bool calculate(float, float, float) { return true; }
    bool IsPathComplete() const { return true; }
};
std::vector<Player*> members;
bool concave = false, cramped = false;
std::vector<Player*> ZulAmanMembers(Player*) { return members; }
float ZuljinEagleRange(Player* p, Creature*) { return p->range; }
bool ZulAmanGround(Player* p, Creature*, float x, float y, float z, partypos::Slot& s) {
    s = {p->guid, x, y, z}; return true;
}
float ZuljinEagleKnockbackRoom(Player*, Creature*) { return 13.856f; }
bool ZuljinEagleRoom(Player*, partypos::Slot const& s, float room = 13.856f) {
    return room > 13 && (!cramped || std::hypot(s.x - 20, s.y - 700) < 1)
        && (!concave || !(s.x > 12 && s.y > 705));
}
struct ZuljinEaglePlan {
    ObjectGuid boss = 0;
    uint32 wave = 0;
    std::map<uint32, partypos::Slot> slots;
};
@PLANNER@
unsigned checks = 0, failures = 0;
void check(bool value, char const* why) {
    ++checks;
    if (!value) { ++failures; if (failures <= 12) std::cerr << why << '\n'; }
}
int main() {
    // Two tanks must leave their previous outer seats even though they do not
    // soak their own vortex. Planning them must not allocate a ranged seat.
    Player bear{1, true, false, false, 0, -30, 700};
    Player paladin{2, true, false, false, 0, 30, 700};
    Player healer{3, false, true, false};
    Player melee{4, false, false, false};
    std::vector<Player> damage;
    for (uint32 i = 0; i < 5; ++i) damage.push_back({10 + i});
    members = {&bear, &paladin, &healer, &melee};
    for (auto& p : damage) members.push_back(&p);
    partypos::Slot slot;
    for (auto* p : {&bear, &paladin}) {
        check(ZuljinEagleSlot(p, &boss, slot), "tank gets an Eagle melee seat");
        check(std::hypot(slot.x, slot.y - 700) < 5, "tank is in melee, not idle outside");
    }
    for (auto& p : damage) {
        check(ZuljinEagleSlot(&p, &boss, slot), "ranged DPS gets a seat");
        check(std::abs(std::hypot(slot.x, slot.y - 700) - p.range) < 0.01f,
            "roomy outer ring is preferred to extra separation in midfield");
    }
    check(!ZuljinEagleSlot(&melee, &boss, slot), "melee DPS retains temporary wind dodging");
    check(ZuljinEagleSlot(&healer, &boss, slot) && std::hypot(slot.x, slot.y - 700) <= 12.01f,
        "healers stay close to the raid");

    // Role ordering, heterogeneous ranges and concave terrain admissions remain
    // deterministic. No assertion claims the fixture is the real arena mesh.
    for (unsigned variant = 0; variant < 24; ++variant) {
        ++group.id;
        concave = variant % 2;
        std::rotate(members.begin(), members.begin() + 1, members.end());
        for (auto& p : damage) p.range = 20 + 5 * ((p.guid + variant) % 3);
        for (auto* p : members) {
            bool const assigned = ZuljinEagleSlot(p, &boss, slot);
            if (p == &melee) { check(!assigned, "melee is not assigned a ranged seat"); continue; }
            check(assigned, "all assigned roles find seats in fixture");
            if (!assigned || p->tank) continue;
            check(ZuljinEagleRoom(p, slot), "seat honors concave room predicate");
            check(std::hypot(slot.x, slot.y - 700) <= (p->healer ? 12 : p->range) + 0.01f,
                "seat remains inside that member's range");
        }
    }
    ++group.id;concave=false;cramped=true;
    Player first{90}, second{91};first.range=second.range=20;
    members={&first,&second};
    check(ZuljinEagleSlot(&first,&boss,slot), "first member can use the only open pocket");
    check(!ZuljinEagleSlot(&second,&boss,slot), "never assign overlapping seats when spread cannot fit");
    boss.eagle = false;
    check(!ZuljinEagleSlot(&bear, &boss, slot), "tank assignment ends with Eagle form");
    check(!ZuljinEagleSlot(&damage[0], &boss, slot), "ranged assignment ends with Eagle form");
    std::cout << "checks=" << checks << " failures=" << failures << '\n';
    return failures ? 1 : 0;
}
