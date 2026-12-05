// Explicit fixtures for the verbatim function bodies inserted by the runner.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

using uint32 = std::uint32_t;
using ObjectGuid = std::uint64_t;
enum { CLASS_PALADIN=2, CLASS_HUNTER=3, CLASS_PRIEST=5, CLASS_MAGE=8,
    CLASS_WARLOCK=9, NPC_AKILZON=23574, NPC_NALORAKK=23576, NPC_JANALAI=23578,
    NPC_HATCHLING=23598, NPC_HALAZZI=23577, TYPE_JANALAI=2, IN_PROGRESS=1,
    SPELL_AURA_MOD_DECREASE_SPEED=33, DIST_CALC_NONE=0, EFFECT_INDEX_0=0, SPELLMOD_RADIUS=0 };
struct Player;
struct Creature;
struct Group;
struct PlayerbotAI;
struct InstanceData { virtual ~InstanceData() = default; };
struct Store
{
    std::map<ObjectGuid, Creature*> creatures;
    template<class T> auto begin() { return creatures.begin(); }
    template<class T> auto end() { return creatures.end(); }
};
struct Map
{
    uint32 id=568;
    InstanceData* instance=nullptr;
    Store store;
    InstanceData* GetInstanceData() { return instance; }
    Store& GetObjectsStore() { return store; }
};
struct Unit
{
    virtual ~Unit() = default;
    uint32 entry=0;
    ObjectGuid guid=0;
    Map* map=nullptr;
    bool alive=true, world=true, combat=true, hostile=true;
    float x=-33, y=83, z=10;
    int slow=0;
    Unit* victim=nullptr;
    uint32 GetEntry() const { return entry; }
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInCombat() const { return combat; }
    bool IsInMap(Unit const* other) const { return map == other->map; }
    Map* GetMap() const { return map; }
    uint32 GetMapId() const { return map->id; }
    Unit* GetVictim() const { return victim; }
    ObjectGuid GetObjectGuid() const { return guid; }
    uint32 GetGUIDLow() const { return uint32(guid); }
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }
    int GetMaxNegativeAuraModifier(uint32) const { return slow; }
    float GetDistance(float px, float py, float pz, int) const
    { return (x-px)*(x-px)+(y-py)*(y-py)+(z-pz)*(z-pz); }
    float GetDistance(Unit const* other) const
    { return std::sqrt(GetDistance(other->x, other->y, other->z, DIST_CALC_NONE)); }
    float GetCombinedCombatReach(Unit const*, bool) const { return 4.5f; }
};
struct ThreatManager
{
    std::map<Player*,float> values;
    float getThreat(Player* player) const
    { auto found=values.find(player); return found==values.end() ? 0.0f : found->second; }
};
struct Creature : Unit
{
    ThreatManager threat;
    ThreatManager& getThreatManager() { return threat; }
};
struct Player : Unit
{
    uint32 classId=CLASS_MAGE;
    Group* group=nullptr;
    bool tank=false, ready=true, los=true;
    float groundOffset=0;
    std::set<uint32> overrides{836}, learned{10}, cooldowns;
    uint32 getClass() const { return classId; }
    Group* GetGroup() const { return group; }
    bool CanAttack(Unit* enemy) const { return enemy->hostile; }
    bool HasOverrideScript(uint32 id) const { return overrides.count(id) != 0; }
    bool HasSpell(uint32 id) const { return learned.count(id) != 0; }
    template<class T> bool IsSpellReady(T const& spell) const
    { return ready && cooldowns.count(spell.Id) == 0; }
    void ApplySpellMod(uint32, uint32, float&, bool) {}
    void UpdateGroundPositionZ(float, float, float& pz) const { pz+=groundOffset; }
    bool IsWithinLOS(float, float, float) const { return los; }
    char const* GetName() const { return "fixture"; }
};
struct GroupReference
{
    Player* member;
    GroupReference* following;
    Player* getSource() { return member; }
    GroupReference* next() { return following; }
};
struct Group
{
    GroupReference* first=nullptr;
    ObjectGuid leader=0;
    GroupReference* GetFirstMember() { return first; }
    bool IsLeader(ObjectGuid guid) const { return guid == leader; }
};
struct instance_zulaman : InstanceData
{
    uint32 state=IN_PROGRESS, waves=1, southEggs=0, northEggs=0;
    uint32 GetData(uint32) const { return state; }
    uint32 GetJanalaiHatcherWaves() const { return waves; }
    uint32 GetJanalaiHatchedEggs(bool north) const { return north ? northEggs : southEggs; }
};
struct SpellTargetPosition
{
    uint32 target_mapId=568;
    // Deliberately synthetic world coordinates, not copied from a database.
    float target_X=-33, target_Y=100, target_Z=10;
};
struct SpellMgr
{
    SpellTargetPosition point;
    bool present=true;
    std::map<uint32,uint32> previous;
    SpellTargetPosition const* GetSpellTargetPosition(uint32) const { return present ? &point : nullptr; }
    uint32 GetPrevSpellInChain(uint32 id) const
    { auto rank=previous.find(id); return rank==previous.end() ? 0 : rank->second; }
} sSpellMgr;
struct SpellEntry { uint32 Id=10; uint32 EffectRadiusIndex[1]={0}; };
struct SpellStore
{
    SpellEntry spell;
    std::map<uint32,SpellEntry> ranks;
    bool present=true;
    template<class T> SpellEntry const* LookupEntry(uint32 id) const
    {
        if (!present) return nullptr;
        auto rank=ranks.find(id);
        return rank!=ranks.end() ? &rank->second : id==spell.Id ? &spell : nullptr;
    }
} sSpellTemplate;
struct RadiusStore
{
    float radius=8;
    float const* LookupEntry(uint32) const { return &radius; }
} sSpellRadiusStore;
float GetSpellRadius(float const* radius) { return *radius; }
struct Context
{
    uint32 highest=10;
    template<class T> Context* GetValue(char const*, char const*) { return this; }
    uint32 Get() const { return highest; }
};
struct PlayerbotAI
{
    Player* bot;
    Context context;
    bool canCast=true, castResult=true;
    unsigned casts=0;
    uint32 castSpell=0;
    std::set<uint32> nativeRejected;
    std::vector<uint32> checkedRanks;
    float castX=0, castY=0, castZ=0;
    static unsigned records;
    explicit PlayerbotAI(Player* player) : bot(player) {}
    static bool IsTank(Player* player) { return player->tank; }
    static void RecordSpellCast(ObjectGuid, uint32) { ++records; }
    Player* GetBot() { return bot; }
    Context* GetAiObjectContext() { return &context; }
    bool CanCastSpell(uint32 id, float, float, float, uint32)
    { checkedRanks.push_back(id); return canCast && nativeRejected.count(id)==0; }
    bool CastSpell(uint32 id, float x, float y, float z)
    { ++casts; castSpell=id; castX=x; castY=y; castZ=z; return castResult; }
};
unsigned PlayerbotAI::records=0;
struct Log { template<class... Args> void outDebug(char const*, Args...) {} } sLog;
namespace ai::dpsfsm
{
bool areaAllowed=true;
unsigned areaCalls=0;
bool CanStartDamageArea(Player*, SpellEntry const*, float, float, float)
{ ++areaCalls; return areaAllowed; }
}
#include "tests/JanalaiArenaQueryFixture.h"
namespace ai::janalai
{
constexpr uint32 HatcherRight=23818, HatcherLeft=24504;
struct Tanks { Player* main=nullptr; Player* adds=nullptr; };
Tanks fixtureTanks;
Tanks AssignTanks(Player*) { return fixtureTanks; }
bool FirewallPointSafe(Player*,float,float) { return true; } // Real firewall geometry: JanalaiFormationTest.
// @TACTICS@
// @SLOWS@
}
namespace partypos
{
enum { ROLE_MELEE=2, ROLE_RANGED=3 };
struct Slot { uint32 guid=0; int role=0; float x=0, y=0, z=0; };
bool hazardSafe=true;
bool SafeFromHazards(Player*, float, float) { return hazardSafe; }
int RoleOf(Player* player, Creature*) { return player->tank ? 1 : ROLE_RANGED; }
}
namespace ai::encounter::detail
{
// @POSITIONING@
}
struct Fixture
{
    Group group;
    Map map;
    instance_zulaman instance;
    Player caster, warlock, collector, mainTank, hunter;
    Creature boss, add, add2, stray, stray2;
    GroupReference casterRef{&caster,nullptr}, warlockRef{&warlock,nullptr}, hunterRef{&hunter,nullptr},
        collectorRef{&collector,nullptr}, mainRef{&mainTank,nullptr};
    PlayerbotAI ai{&caster};
    Fixture()
    {
        map.instance=&instance;
        group.first=&casterRef; casterRef.following=&warlockRef; warlockRef.following=&hunterRef;
        hunterRef.following=&collectorRef;collectorRef.following=&mainRef;
        caster.guid=10; warlock.guid=20; collector.guid=30; mainTank.guid=40; hunter.guid=50; hunter.classId=CLASS_HUNTER;
        warlock.classId=CLASS_WARLOCK;
        collector.classId=CLASS_PALADIN;
        collector.tank=mainTank.tank=true;
        for (Player* player : {&caster,&warlock,&collector,&mainTank,&hunter})
        { player->map=&map; player->group=&group; }
        boss.entry=NPC_JANALAI; boss.y=100;
        add.guid=1; add2.guid=2; stray.guid=3; stray2.guid=4;
        for (Creature* creature : {&boss,&add,&add2,&stray,&stray2}) creature->map=&map;
        for (Creature* creature : {&add,&add2,&stray,&stray2})
        { creature->entry=NPC_HATCHLING; creature->threat.values[&collector]=1; }
        add.x=-35.501402f; add2.x=-29.501402f; add.y=add2.y=82.669667f; stray.y=stray2.y=50;
        map.store.creatures={{add.guid,&add},{add2.guid,&add2},{stray.guid,&stray},{stray2.guid,&stray2}};
        ai::janalai::fixtureTanks={&mainTank,&collector};
        ai::dpsfsm::areaAllowed=true; ai::dpsfsm::areaCalls=0;
        sSpellMgr.present=true; sSpellMgr.point={}; sSpellMgr.previous.clear();
        sSpellTemplate.present=true; sSpellTemplate.ranks.clear(); sSpellRadiusStore.radius=8;
        PlayerbotAI::records=0; partypos::hazardSafe=true;
    }
    std::vector<Creature*> adds() { return {&add,&add2,&stray,&stray2}; }
    void blizzardRanks()
    {
        // Explicit adjacent rank-chain/native-check fixtures, not a live spell engine.
        ai.context.highest=27085;
        sSpellMgr.previous={{27085,10187},{10187,10186}};
        for (uint32 id : {27085u,10187u,10186u})
        { caster.learned.insert(id); sSpellTemplate.ranks[id]=SpellEntry{id,{0}}; }
    }
};
unsigned checks=0;
std::vector<std::string> failures;
void check(std::string const& name, bool value)
{ ++checks; if (!value) { failures.push_back(name); std::cerr << "FAIL: " << name << '\n'; } }
bool near(float lhs, float rhs) { return std::abs(lhs-rhs)<0.001f; }
constexpr float pickupSouthX=-32.501402f,pickupNorthX=-32.200798f;
constexpr float pickupSouthY=82.669667f,pickupNorthY=118.590333f;
bool onRay(partypos::Slot const& slot,float degrees)
{
    float const angle=std::atan2(slot.y-100.0f,slot.x+33.0f)*180.0f/float(M_PI);
    return std::abs(std::remainder(angle-degrees,360.0f))<0.01f;
}

int main()
{
    namespace j=ai::janalai;
    namespace p=ai::encounter::detail;
    {
        Fixture f; float x,y,z;
        check("first_summon_south",j::PickupPoint(&f.caster,x,y,z) && near(x,pickupSouthX) && near(y,pickupSouthY));
        f.instance.southEggs=f.instance.northEggs=20;
        check("egg_count_cannot_advance_native_pickup",j::PickupPoint(&f.caster,x,y,z) && near(y,pickupSouthY) && f.instance.waves==1);
        check("living_first_wave_keeps_first_formation",!j::SecondFormation(&f.caster));
        f.map.store.creatures.clear();
        check("first_clear_advances_formation_only",j::SecondFormation(&f.caster) && f.instance.waves==1 &&
            j::PickupPoint(&f.caster,x,y,z) && near(y,pickupSouthY));
        f.instance.waves=2; f.instance.northEggs=19;
        check("second_summon_north",j::PickupPoint(&f.caster,x,y,z) && near(x,pickupNorthX) && near(y,pickupNorthY));
        f.instance.northEggs=20;
        check("native_second_wave_keeps_north",j::PickupPoint(&f.caster,x,y,z) && near(y,pickupNorthY));
        f.map.store.creatures.clear();
        check("finished_waves_preserve_north_pickup",j::PickupPoint(&f.caster,x,y,z) && near(y,pickupNorthY));
        f.instance.state=0;
        check("inactive_pickup_rejected",!j::PickupPoint(&f.caster,x,y,z));
    }
    {
        Fixture f;
        check("mage_pack_caster",j::IsPackCaster(&f.caster));
        check("warlock_pack_caster",j::IsPackCaster(&f.warlock));
        check("paladin_not_pack_caster",!j::IsPackCaster(&f.collector));
        f.add.x=pickupSouthX; f.add.y=pickupSouthY+8;
        check("pickup_radius_boundary",j::AtPickupPoint(&f.caster,&f.add,8));
        f.add.y=pickupSouthY+8.1f;
        check("pickup_radius_outside",!j::AtPickupPoint(&f.caster,&f.add,8));
        f.add.y=pickupSouthY+8; f.add.z+=1;
        check("pickup_radius_uses_height",!j::AtPickupPoint(&f.caster,&f.add,8));
        check("unslowed_hatchling",j::UnslowedHatchling(&f.add));
        f.add.slow=-10;
        check("slowed_hatchling",!j::UnslowedHatchling(&f.add));
        f.add.slow=0; f.add.entry=999;
        check("unrelated_mob_not_unslowed_hatchling",!j::UnslowedHatchling(&f.add));
    }
    {
        Fixture f;
        check("caster_holds_against_pursuit",j::HoldAgainstHatchlings(&f.caster));
        f.caster.classId=CLASS_PRIEST;
        check("healer_holds_against_pursuit",j::HoldAgainstHatchlings(&f.caster));
        check("tank_does_not_use_hold_rule",!j::HoldAgainstHatchlings(&f.collector));
        f.map.store.creatures.clear();
        check("no_living_adds_no_hold_rule",!j::HoldAgainstHatchlings(&f.caster));
        f.map.store.creatures={{f.add.guid,&f.add}}; f.add.alive=false;
        check("dead_add_no_hold_rule",!j::HoldAgainstHatchlings(&f.caster));
        f.add.alive=true; f.instance.state=0;
        check("inactive_fight_no_hold_rule",!j::HoldAgainstHatchlings(&f.caster));
    }
    {
        Fixture f;
        f.add.victim=&f.collector;
        check("tank_currently_holds_add",j::HeldBy(&f.collector,&f.add));
        check("collected_primary_allowed",j::DamageTargetCollected(&f.caster,&f.add));
        f.add.victim=&f.warlock;
        check("short_ot_no_longer_held",!j::HeldBy(&f.collector,&f.add));
        check("short_ot_positive_collector_threat_allowed",j::DamageTargetCollected(&f.caster,&f.add));
        f.add.victim=&f.mainTank;
        check("other_victim_positive_collector_threat_allowed",j::DamageTargetCollected(&f.caster,&f.add));
        f.add.threat.values[&f.collector]=0;
        check("never_collected_primary_rejected",!j::DamageTargetCollected(&f.caster,&f.add));
        f.add.victim=&f.collector;
        check("victim_without_threat_not_collected",!j::DamageTargetCollected(&f.caster,&f.add));
        j::fixtureTanks.adds=nullptr; f.add.threat.values[&f.mainTank]=1;
        check("fallback_main_positive_threat_allowed",j::DamageTargetCollected(&f.caster,&f.add));
        j::fixtureTanks={};
        check("missing_collector_rejected",!j::DamageTargetCollected(&f.caster,&f.add));
        check("tank_damage_original_gate",j::DamageTargetCollected(&f.collector,&f.add));
        f.instance.state=0;
        check("inactive_damage_original_gate",j::DamageTargetCollected(&f.caster,&f.add));
    }
    {
        Fixture f;
        check("blizzard_cast_at_fixed_pickup",j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            near(f.ai.castX,pickupSouthX) && near(f.ai.castY,pickupSouthY) && near(f.ai.castZ,10));
        check("blizzard_native_damage_gate_used",ai::dpsfsm::areaCalls==1);
        check("blizzard_success_recorded",PlayerbotAI::records==1);
        f.collector.x=-25; f.collector.y=80;
        check("moving_collector_does_not_move_blizzard",j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            near(f.ai.castX,pickupSouthX) && near(f.ai.castY,pickupSouthY));
        f.add.y=f.add2.y=50;
        unsigned before=f.ai.casts;
        check("dense_detached_pack_not_followed",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) && f.ai.casts==before);
        f.add.y=f.add2.y=pickupSouthY; f.ai.canCast=false;
        check("native_range_failure_no_cast",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) && f.ai.casts==before);
        f.ai.canCast=true; ai::dpsfsm::areaAllowed=false;
        check("damage_area_gate_failure_no_cast",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) && f.ai.casts==before);
        ai::dpsfsm::areaAllowed=true; f.add.slow=f.add2.slow=-50;
        check("already_slowed_pack_no_recast",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()));
        f.add.slow=f.add2.slow=0; f.caster.overrides.clear();
        check("unimproved_blizzard_no_slow_attempt",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()));
        f.caster.overrides.insert(836); f.caster.ready=false;
        check("cooldown_retained",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()));
        f.caster.ready=true; sSpellRadiusStore.radius=0;
        check("missing_radius_rejected",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()));
    }
    {
        Fixture f; f.blizzardRanks();
        check("highest_native_castable_rank_kept",j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.castSpell==27085 && f.ai.checkedRanks==std::vector<uint32>{27085});
    }
    {
        Fixture f; f.blizzardRanks(); f.ai.nativeRejected={27085};
        check("native_rejected_high_rank_uses_next_learned_rank",j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.castSpell==10187 && f.ai.checkedRanks==std::vector<uint32>({27085,10187}));
        check("downrank_keeps_fixed_center_and_area_gate",near(f.ai.castX,pickupSouthX) && near(f.ai.castY,pickupSouthY) &&
            near(f.ai.castZ,10) && ai::dpsfsm::areaCalls==1 && PlayerbotAI::records==1);
    }
    {
        Fixture f; f.blizzardRanks(); f.ai.nativeRejected={27085}; f.caster.learned.erase(10187);
        check("unlearned_intermediate_rank_skipped",j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.castSpell==10186 && f.ai.checkedRanks==std::vector<uint32>({27085,10186}));
    }
    {
        Fixture f; f.blizzardRanks(); f.caster.cooldowns.insert(27085);
        check("rank_not_ready_skipped_before_native_check",j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.castSpell==10187 && f.ai.checkedRanks==std::vector<uint32>{10187});
    }
    {
        Fixture f; f.blizzardRanks(); f.ai.nativeRejected={27085,10187,10186};
        check("all_native_rank_checks_fail_without_cast",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.casts==0 && PlayerbotAI::records==0 && ai::dpsfsm::areaCalls==0 &&
            f.ai.checkedRanks==std::vector<uint32>({27085,10187,10186}));
    }
    {
        Fixture f; f.blizzardRanks(); ai::dpsfsm::areaAllowed=false;
        check("area_rejection_does_not_try_lower_rank",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.casts==0 && ai::dpsfsm::areaCalls==1 && f.ai.checkedRanks==std::vector<uint32>{27085});
    }
    {
        Fixture f; f.blizzardRanks(); f.ai.castResult=false;
        check("cast_emission_failure_does_not_try_lower_rank",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.casts==1 && PlayerbotAI::records==0 && f.ai.checkedRanks==std::vector<uint32>{27085});
    }
    {
        Fixture f; f.blizzardRanks(); f.ai.nativeRejected={27085}; sSpellMgr.previous.clear();
        check("no_rank_chain_never_invents_fallback",!j::TryImprovedBlizzard(&f.ai,&f.caster,f.adds()) &&
            f.ai.casts==0 && f.ai.checkedRanks==std::vector<uint32>{27085});
    }
    {
        Fixture f; partypos::Slot mage,warlock,moved;
        check("mage_fixed_casting_ray",p::JanalaiPickupSlot(&f.caster,&f.boss,mage) && onRay(mage,233.520529f));
        check("warlock_fixed_casting_ray",p::JanalaiPickupSlot(&f.warlock,&f.boss,warlock) && onRay(warlock,341.520529f));
        f.collector.x=-25; f.collector.y=80; f.add.victim=&f.caster; f.add.x=mage.x; f.add.y=mage.y;
        check("tank_and_pursuer_cannot_move_casting_seat",p::JanalaiPickupSlot(&f.caster,&f.boss,moved) &&
            near(moved.x,mage.x) && near(moved.y,mage.y));
        f.instance.waves=2;
        check("second_wave_northern_casting_ray",p::JanalaiPickupSlot(&f.caster,&f.boss,moved) && onRay(moved,17.520529f));
        partypos::hazardSafe=false;
        check("hazard_blocks_fixed_seat",!p::JanalaiPickupSlot(&f.caster,&f.boss,moved));
        partypos::hazardSafe=true; f.caster.los=false;
        check("los_blocks_fixed_seat",!p::JanalaiPickupSlot(&f.caster,&f.boss,moved));
        f.caster.los=true; f.caster.groundOffset=4;
        check("bad_ground_blocks_fixed_seat",!p::JanalaiPickupSlot(&f.caster,&f.boss,moved));
        f.caster.groundOffset=0;
        check("reserved_collector_not_reassigned_generic_ray",!p::JanalaiPickupSlot(&f.collector,&f.boss,moved));
    }
    std::cout << "{\"checks\":" << checks << ",\"passed\":" << checks-failures.size()
        << ",\"failed\":" << failures.size() << ",\"failed_names\":[";
    for (unsigned i=0; i<failures.size(); ++i) std::cout << (i ? "," : "") << '"' << failures[i] << '"';
    std::cout << "]}\n";
    return failures.empty() ? 0 : 1;
}
