// Explicit world/cast fixtures for verbatim production definitions inserted by
// JanalaiAoeProtectionTest.py. This does not emulate the full FSM or the server.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "playerbot/TargetRulePolicy.h"
#include "playerbot/strategy/DpsFsmPolicy.h"

using uint32 = std::uint32_t;
using ObjectGuid = std::uint64_t;
enum { CLASS_PALADIN=2, CLASS_HUNTER=3, CLASS_MAGE=8, CLASS_WARLOCK=9,
       NPC_JANALAI=23578, NPC_HATCHLING=23598, TYPE_JANALAI=2, IN_PROGRESS=1,
       SPELL_SCHOOL_MASK_NORMAL=1, SPELL_AURA_MOD_DECREASE_SPEED=33,
       DIST_CALC_NONE=0, EFFECT_INDEX_0=0, SPELLMOD_RADIUS=0, SPELL_EFFECT_SCHOOL_DAMAGE=2 };
struct Player;
struct PlayerbotAI;
struct Creature;
struct Group {};
struct InstanceData { virtual ~InstanceData() = default; };
struct Store
{
    std::map<ObjectGuid, Creature*> creatures;
    template<class T> auto begin() { return creatures.begin(); }
    template<class T> auto end() { return creatures.end(); }
};
struct Map
{
    uint32 id=568, instanceId=4;
    bool dungeon=true;
    InstanceData* instance=nullptr;
    Store store;
    InstanceData* GetInstanceData() { return instance; }
    Store& GetObjectsStore() { return store; }
    bool IsDungeon() const { return dungeon; }
};
struct SpellEntry { uint32 Id=10, EffectRadiusIndex[3]={0}, Effect[3]={SPELL_EFFECT_SCHOOL_DAMAGE,0,0}; };
struct WorldTimer { static uint32 now; static uint32 getMSTime(){return now;} static uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;} };
uint32 WorldTimer::now=10000;
struct Unit
{
    virtual ~Unit() = default;
    uint32 entry=0;
    uint32 health=100, maxHealth=100;
    ObjectGuid guid=0;
    Map* map=nullptr;
    bool alive=true, world=true, combat=true, hostile=true, physicalImmune=false;
    unsigned ignoreStorage=0;
    float x=0, y=0, z=0, distance=10;
    int slow=0;
    Unit* victim=nullptr;
    std::set<uint32> auras;
    std::set<std::pair<uint32,ObjectGuid>> ownedAuras;
    bool GetSpellAuraHolder(uint32 id,ObjectGuid caster)const{return ownedAuras.count({id,caster})!=0;}
    uint32 GetInstanceId()const{return map->instanceId;}
    uint32 GetEntry() const { return entry; }
    uint32 GetHealth() const { return health; }
    uint32 GetMaxHealth() const { return maxHealth; }
    float GetHealthPercent() const { return 100.0f * health / maxHealth; }
    virtual bool IsPlayer() const { return false; }
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInCombat() const { return combat; }
    bool IsInMap(Unit const* other) const { return map == other->map; }
    Map* GetMap() const { return map; }
    uint32 GetMapId() const { return map->id; }
    Unit* GetVictim() const { return victim; }
    ObjectGuid GetObjectGuid() const { return guid; }
    uint32 GetGUIDLow() const { return uint32(guid); }
    bool HasAura(uint32 id) const { return auras.count(id) != 0; }
    bool IsImmuneToDamage(uint32) const { return physicalImmune; }
    float GetPositionX() const { return x; }
    float GetPositionY() const { return y; }
    float GetPositionZ() const { return z; }
    int GetMaxNegativeAuraModifier(uint32) const { return slow; }
    float GetDistance(Unit const* other,bool,int)const{return GetDistance(other->x,other->y,other->z,DIST_CALC_NONE);}
    bool IsWithinDistInMap(Unit const* other,float radius)const{return IsInMap(other)&&GetDistance(other,true,DIST_CALC_NONE)<=radius*radius;}
    float GetDistance(float px, float py, float pz, int) const
    { return (x-px)*(x-px)+(y-py)*(y-py)+(z-pz)*(z-pz); }
};
struct ThreatManager
{
    float threat=1;
    Player* owner=nullptr;
    float getThreat(Player* player) const { return player == owner ? threat : 0.0f; }
};
struct Creature : Unit
{
    ThreatManager threat;
    ThreatManager& getThreatManager() { return threat; }
};
struct Player : Unit
{
    uint32 classId=CLASS_PALADIN;
    Group* group=nullptr;
    PlayerbotAI* ai=nullptr;PlayerbotAI* GetPlayerbotAI(){return ai;}
    bool tank=false, ready=true, casting=false;
    std::set<uint32> overrides, learned{10};
    bool IsPlayer() const override { return true; }
    uint32 getClass() const { return classId; }
    Group* GetGroup() const { return group; }
    bool CanAttack(Unit* enemy) const { return enemy->hostile; }
    using Unit::GetDistance;
    float GetDistance(Unit* enemy) const { return enemy->distance; }
    bool HasOverrideScript(uint32 id) const { return overrides.count(id) != 0; }
    bool HasSpell(uint32 id) const { return learned.count(id) != 0; }
    bool IsSpellReady(SpellEntry const&) const { return ready; }
    bool IsNonMeleeSpellCasted(bool, bool, bool) const { return casting; }
    void ApplySpellMod(uint32, uint32, float&, bool) {}
    char const* GetName() const { return "fixture"; }
};
struct instance_zulaman : InstanceData
{
    uint32 state=IN_PROGRESS, waves=1, southEggs=0, northEggs=0;
    Creature* boss=nullptr;
    uint32 GetData(uint32) const { return state; }
    uint32 GetJanalaiHatcherWaves() const { return waves; }
    uint32 GetJanalaiHatchedEggs(bool north) const { return north ? northEggs : southEggs; }
    Creature* GetSingleCreatureFromStorage(uint32, bool) const { return boss; }
};
struct Context
{
    uint32 spell=10;
    template<class T> Context* GetValue(char const*, char const*) { return this; }
    uint32 Get() const { return spell; }
};
struct PlayerbotAI
{
    Player* bot;
    Context context;
    bool issued=false, canCast=true, castResult=true;
    float castX=0, castY=0, castZ=0;
    unsigned casts=0;
    static unsigned records;
    explicit PlayerbotAI(Player* player) : bot(player) {player->ai=this;}
    static bool IsTank(Player* player) { return player->tank; }
    static bool PullAdmissionTraceEnabled(){return false;}
    static void RecordSpellCast(ObjectGuid, uint32) { ++records; }
    Player* GetBot() { return bot; }
    Context* GetAiObjectContext() { return &context; }
    bool SkillIssuedThisTick() const { return issued; }
    bool CanCastSpell(uint32, float, float, float, uint32) const { return canCast; }
    bool CanCastSpell(uint32,Unit* target,uint32)const{return canCast&&target->IsAlive()&&!bot->casting;}
    bool CastSpell(uint32, float x, float y, float z)
    { ++casts; castX=x; castY=y; castZ=z; return castResult; }
};
unsigned PlayerbotAI::records=0;
struct SpellStore
{
    SpellEntry spell;
    bool present=true;
    template<class T> SpellEntry const* LookupEntry(uint32) const
    { return present ? &spell : nullptr; }
} sSpellTemplate;
struct RadiusStore
{
    float radius=8;
    float const* LookupEntry(uint32) const { return &radius; }
} sSpellRadiusStore;
float GetSpellRadius(float const* radius) { return *radius; }
struct SpellTargetPosition
{
    uint32 target_mapId=568;
    // Synthetic coordinates for the core's target-position lookup fixture.
    float target_X=-33, target_Y=100, target_Z=10;
};
struct SpellMgr
{
    SpellTargetPosition point;
    bool present=true;
    SpellTargetPosition const* GetSpellTargetPosition(uint32) const { return present ? &point : nullptr; }
    uint32 GetFirstSpellInChain(uint32 id) const { return id == 865 || id == 122 ? 122 : id; }
    uint32 GetPrevSpellInChain(uint32) const { return 0; } // This fixture has one learned Blizzard rank.
} sSpellMgr;
struct ServerFacade { SpellEntry seed,explosion; SpellEntry const* LookupSpellInfo(uint32 id)const {return id==27243?&seed:id==ai::dpsfsm::policy::kSeedExplosionSpell?&explosion:nullptr;} } sServerFacade;
namespace ai::spelladmission { bool CanAffect(Player*,SpellEntry const*,Unit*){return true;} }
struct Log { template<class... Args> void outDebug(char const*, Args...) {} template<class... Args> void outError(char const*,Args...){} } sLog;

#include "tests/JanalaiArenaQueryFixture.h"
namespace ai::janalai
{
struct Tanks { Player* main=nullptr; Player* adds=nullptr; };
Tanks fixtureTanks;
Tanks AssignTanks(Player*) { return fixtureTanks; }
// @TACTICS@
}
namespace ai {
struct AttackAction {static bool IsDamageArea(SpellEntry const*){return true;}};
struct WaitForAttackStrategy {static bool ShouldWait(PlayerbotAI*,SpellEntry const*,Unit*,bool){return false;}};
}
namespace ai::dpsfsm
{
namespace targetpolicy = ai::targetpolicy;
namespace janalai = ai::janalai;
struct PossibleAttackTargetsValue
{
    static bool AllowsDamageTarget(Unit* target,Player*){return target->hostile;}
    static targetpolicy::IgnoreMode IgnoreModeOf(Unit* target)
    { return targetpolicy::FromStorage(target->ignoreStorage); }
};
bool areaAllowed=true;
unsigned areaCalls=0;
bool FsmAreaCanAffect(Player*, SpellEntry const*, float, float, float)
{ ++areaCalls; return areaAllowed; }
struct BotMem {
    uint32 janalaiAoeInstance=0,janalaiAoeWave=0;
    std::set<ObjectGuid> janalaiAoeEntered;
    std::map<std::string,double> params;
};
std::map<uint32,BotMem> memories;
BotMem* Mem(uint32 guid){return &memories[guid];}
double TP(BotMem* m,char const* key,double fallback){auto it=m->params.find(key);return it==m->params.end()?fallback:it->second;}
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const*,bool){return 27243;}
struct Snapshot {Player* bot=nullptr;Unit* target=nullptr;};
bool seedThreatAllowed=true;
bool WarlockSeedThreatSafe(PlayerbotAI*,BotMem*,Snapshot&){return seedThreatAllowed;}
// @DAMAGE@
}
namespace ai::janalai
{
namespace dpsfsm = ai::dpsfsm;
using dpsfsm::PossibleAttackTargetsValue;
// Hunter trap placement is outside this mage regression fixture.
inline bool TryFrostTrap(PlayerbotAI*, Player*, std::vector<Creature*> const&) { return false; }
// @SLOWS@
}

struct Fixture
{
    Group group, otherGroup;
    Map map, otherMap;
    instance_zulaman instance;
    Player caster, collector, mainTank, low, high;
    Creature boss, add, add2, bomb;
    PlayerbotAI ai{&caster};
    Fixture()
    {
        ai::dpsfsm::memories.clear(); WorldTimer::now=10000; ai::dpsfsm::seedThreatAllowed=true;
        sServerFacade.seed=SpellEntry{}; sServerFacade.explosion=SpellEntry{};
        map.instance=&instance;
        otherMap.instance=&instance;
        instance.boss=&boss;
        for (Player* player : {&caster,&collector,&mainTank,&low,&high})
        { player->map=&map; player->group=&group; }
        caster.guid=100; collector.guid=200; mainTank.guid=300;
        low.guid=400; high.guid=500;
        low.classId=high.classId=CLASS_WARLOCK;
        collector.tank=mainTank.tank=true;
        for (Creature* creature : {&boss,&add,&add2,&bomb}) creature->map=&map;
        boss.guid=1; boss.entry=NPC_JANALAI; boss.auras.insert(42621);
        add.guid=2; add.entry=NPC_HATCHLING; add.victim=&low;
        add.threat.owner=&collector;
        add2.guid=3; add2.entry=NPC_HATCHLING; add2.victim=&high;
        bomb.guid=4; bomb.entry=23920; bomb.auras.insert(42629);
        map.store.creatures={{boss.guid,&boss},{add.guid,&add}};
        ai::janalai::fixtureTanks={&mainTank,&collector};
        ai::dpsfsm::areaAllowed=true; ai::dpsfsm::areaCalls=0;
        sSpellTemplate.present=true; sSpellTemplate.spell.Id=10;
        sSpellRadiusStore.radius=8; PlayerbotAI::records=0;
        sSpellMgr.present=true;
        for (Creature* c : {&boss,&add,&add2,&bomb})
        { c->x=sSpellMgr.point.target_X; c->y=sSpellMgr.point.target_Y; c->z=sSpellMgr.point.target_Z; }
    }
    void waitingBomb()
    { boss.auras.clear(); map.store.creatures.emplace(bomb.guid,&bomb); }
    void mage()
    {
        caster.classId=CLASS_MAGE; caster.overrides.insert(836);
        map.store.creatures.emplace(add2.guid,&add2);
        float px=0, py=0, pz=0;
        ai::janalai::PickupPoint(&caster,px,py,pz);
        add.x=px; add.y=py; add.z=pz;
        add2.x=px+3; add2.y=py; add2.z=pz;
    }
};

std::vector<std::string> passed, failed;
void check(std::string const& name, bool value)
{
    (value ? passed : failed).push_back(name);
    if (!value) std::cerr << "FAIL: " << name << '\n';
}
template<class Change>
void reject(std::string const& name, Change change)
{
    Fixture f; change(f);
    check(name, ai::janalai::HatchlingProtectionTarget(&f.caster) == nullptr);
}

int main()
{
    using ai::dpsfsm::JanalaiDamageReady;
    using ai::dpsfsm::JanalaiSeedPreferred;
    using ai::janalai::HatchlingProtectionTarget;
    namespace policy=ai::targetpolicy;
    for (unsigned aoe : {0u,128u})
    for (unsigned flags=0; flags<=31; ++flags)
    {
        unsigned const storage=aoe|flags;
        Fixture f;
        f.add.threat.threat=0;
        f.add.ignoreStorage=storage;
        check("ignore_storage_"+std::to_string(storage),
            JanalaiDamageReady(&f.caster,&f.add) == ((storage&4u)!=0));
        check("storage_roundtrip_"+std::to_string(storage),
            policy::ToStorage(policy::FromStorage(storage)) == storage);
    }
    {
        Fixture f;
        f.add.victim=&f.collector;
        check("unmarked_collector_positive_threat",JanalaiDamageReady(&f.caster,&f.add));
        f.add.threat.threat=0;
        check("unmarked_collector_zero_threat_rejected",!JanalaiDamageReady(&f.caster,&f.add));
        f.add.threat.threat=1; f.add.threat.owner=&f.low;
        check("unmarked_warlock_threat_is_not_collector_pickup",!JanalaiDamageReady(&f.caster,&f.add));
        f.add.threat.owner=&f.collector;
        f.add.threat.threat=1; f.add.victim=&f.mainTank;
        check("unmarked_collector_threat_survives_main_tank_victim",JanalaiDamageReady(&f.caster,&f.add));
        f.add.victim=&f.low;
        check("unmarked_collector_threat_survives_warlock_victim",JanalaiDamageReady(&f.caster,&f.add));
        check("tank_heldby_still_needs_actual_victim",!ai::janalai::HeldBy(&f.collector,&f.add));
        ai::janalai::fixtureTanks.adds=nullptr;
        check("unmarked_main_fallback_needs_main_threat",!JanalaiDamageReady(&f.caster,&f.add));
        f.add.threat.owner=&f.mainTank;
        check("unmarked_fallback_main_collector",JanalaiDamageReady(&f.caster,&f.add));
        ai::janalai::fixtureTanks={};
        check("unmarked_missing_collector_rejected",!JanalaiDamageReady(&f.caster,&f.add));
        f.add.ignoreStorage=4;
        check("ignore_threat_does_not_need_collector",JanalaiDamageReady(&f.caster,&f.add));
    }
    {
        Fixture f;
        f.add.entry=999;
        check("non_hatchling_original_admission",JanalaiDamageReady(&f.caster,&f.add));
        check("non_hatchling_not_unslowed_priority",!ai::janalai::UnslowedHatchling(&f.add));
        f.add.entry=NPC_HATCHLING; f.caster.tank=true;
        check("unslowed_hatchling_priority",ai::janalai::UnslowedHatchling(&f.add));
        f.add.slow=-50;
        check("slowed_hatchling_not_unslowed_priority",!ai::janalai::UnslowedHatchling(&f.add));
        check("tank_original_admission",JanalaiDamageReady(&f.caster,&f.add));
        f.caster.tank=false; f.instance.state=0;
        check("inactive_encounter_original_admission",JanalaiDamageReady(&f.caster,&f.add));
    }
    {
        Fixture f;
        f.add.health=2500; f.add2.health=2000;
        f.add.guid=900; f.add2.guid=1;
        check("seed_first_candidate",JanalaiSeedPreferred(&f.add,2,nullptr,99));
        check("seed_higher_health_beats_coverage_and_guid",JanalaiSeedPreferred(&f.add,2,&f.add2,9));
        check("seed_lower_health_loses_despite_coverage_and_guid",!JanalaiSeedPreferred(&f.add2,9,&f.add,2));
        f.add2.health=2500;
        check("seed_equal_health_prefers_coverage",JanalaiSeedPreferred(&f.add,9,&f.add2,2));
        check("seed_equal_health_less_coverage_loses",!JanalaiSeedPreferred(&f.add2,2,&f.add,9));
        check("seed_equal_health_and_count_prefers_lower_guid",JanalaiSeedPreferred(&f.add2,2,&f.add,2));
        check("seed_equal_health_and_count_higher_guid_loses",!JanalaiSeedPreferred(&f.add,2,&f.add2,2));
        check("seed_same_candidate_no_replacement",!JanalaiSeedPreferred(&f.add,2,&f.add,2));
        f.add.maxHealth=10000; f.add2.health=f.add2.maxHealth=2400;
        check("seed_actual_health_beats_higher_percentage",JanalaiSeedPreferred(&f.add,2,&f.add2,9));
        f.add.health=f.add.maxHealth=100; f.add2.health=200; f.add2.maxHealth=10000;
        check("seed_higher_percentage_does_not_beat_actual_health",!JanalaiSeedPreferred(&f.add,9,&f.add2,2));
    }
    {
        Fixture f;
        check("channel_aura_protection",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.waitingBomb();
        check("post_channel_live_bomb_protection",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.bomb.combat=false;
        check("post_throw_waiting_bomb_protection",HatchlingProtectionTarget(&f.caster)==&f.low);
    }
    {
        using ai::janalai::WarlockWork; using ai::janalai::WarlockPhase;
        Fixture f;
        check("warlock_phase_other_class",WarlockWork(&f.caster)==WarlockPhase::None);
        f.caster.classId=CLASS_WARLOCK; f.add.alive=false;
        check("warlock_boss_window_without_adds",WarlockWork(&f.caster)==WarlockPhase::Boss);
        f.add.alive=true; f.add.entry=23818;
        check("warlock_hatcher_refill_window",WarlockWork(&f.caster)==WarlockPhase::Hatcher);
        f.add.entry=24504;
        check("warlock_left_hatcher_refill_window",WarlockWork(&f.caster)==WarlockPhase::Hatcher);
        f.add.x+=61;
        check("warlock_ignores_hatcher_outside_arena",WarlockWork(&f.caster)==WarlockPhase::Boss);
        f.add.x-=61;
        check("warlock_rechecks_returning_hatcher_immediately",WarlockWork(&f.caster)==WarlockPhase::Hatcher);
        f.add.entry=23598;
        check("warlock_hatchlings_override_refill",WarlockWork(&f.caster)==WarlockPhase::Hatchlings);
        f.add2.entry=23818; f.map.store.creatures.emplace(f.add2.guid,&f.add2);
        check("warlock_mixed_wave_keeps_aoe",WarlockWork(&f.caster)==WarlockPhase::Hatchlings);
        f.instance.state=0;
        check("warlock_no_encounter_no_phase",WarlockWork(&f.caster)==WarlockPhase::None);
    }
    reject("reject_non_paladin",[](Fixture& f){f.caster.classId=CLASS_MAGE;});
    reject("reject_wrong_map",[](Fixture& f){f.map.id=1;});
    reject("reject_ended_encounter",[](Fixture& f){f.instance.state=0;});
    reject("reject_caster_out_of_world",[](Fixture& f){f.caster.world=false;});
    reject("reject_caster_out_of_combat",[](Fixture& f){f.caster.combat=false;});
    reject("reject_caster_ungrouped",[](Fixture& f){f.caster.group=nullptr;});
    reject("reject_missing_instance",[](Fixture& f){f.map.instance=nullptr;});
    reject("reject_wrong_instance_type",[](Fixture& f){static InstanceData other;f.map.instance=&other;});
    reject("reject_missing_boss",[](Fixture& f){f.instance.boss=nullptr;});
    reject("reject_dead_boss",[](Fixture& f){f.boss.alive=false;});
    reject("reject_boss_out_of_combat",[](Fixture& f){f.boss.combat=false;});
    {
        Fixture f; f.boss.auras.clear();
        check("protect_without_bomb_phase",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.waitingBomb(); f.bomb.auras.clear();
        check("unlit_bomb_does_not_block_protection",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.bomb.alive=false;
        check("dead_bomb_does_not_block_protection",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.bomb.entry=23921;
        check("bomb_entry_does_not_gate_protection",HatchlingProtectionTarget(&f.caster)==&f.low);
    }
    reject("reject_no_adds",[](Fixture& f){f.map.store.creatures.erase(f.add.guid);});
    reject("reject_null_store_entry",[](Fixture& f){f.map.store.creatures[f.add.guid]=nullptr;});
    reject("reject_non_hatchling",[](Fixture& f){f.add.entry=999;});
    reject("reject_dead_hatchling",[](Fixture& f){f.add.alive=false;});
    reject("reject_idle_hatchling",[](Fixture& f){f.add.combat=false;});
    reject("reject_friendly_hatchling",[](Fixture& f){f.add.hostile=false;});
    reject("reject_hatchling_at_range_boundary",[](Fixture& f){f.add.x=sSpellMgr.point.target_X+60;});
    reject("reject_hatchling_beyond_range",[](Fixture& f){f.add.x=sSpellMgr.point.target_X+60.01f;});
    reject("reject_no_actual_victim",[](Fixture& f){f.add.victim=nullptr;});
    reject("reject_creature_victim",[](Fixture& f){f.add.victim=&f.boss;});
    reject("reject_non_warlock_victim",[](Fixture& f){f.low.classId=CLASS_MAGE;});
    reject("reject_dead_warlock",[](Fixture& f){f.low.alive=false;});
    reject("reject_warlock_out_of_world",[](Fixture& f){f.low.world=false;});
    reject("reject_warlock_other_map_instance",[](Fixture& f){f.low.map=&f.otherMap;});
    reject("reject_warlock_other_group",[](Fixture& f){f.low.group=&f.otherGroup;});
    reject("reject_warlock_ungrouped",[](Fixture& f){f.low.group=nullptr;});
    reject("reject_forbearance",[](Fixture& f){f.low.auras.insert(25771);});
    reject("reject_physical_immunity",[](Fixture& f){f.low.physicalImmune=true;});
    {
        Fixture f;
        f.add.x=sSpellMgr.point.target_X+59.99f;
        check("inside_hatchling_range",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.map.store.creatures.emplace(f.add2.guid,&f.add2);
        check("two_warlocks_choose_lower_guid",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.map.store.creatures[2]=&f.add2; f.map.store.creatures[3]=&f.add;
        check("two_warlocks_independent_of_scan_order",HatchlingProtectionTarget(&f.caster)==&f.low);
        f.low.auras.insert(25771);
        check("skip_ineligible_lower_guid",HatchlingProtectionTarget(&f.caster)==&f.high);
        f.low.auras.clear(); f.add.victim=&f.high;
        check("uses_actual_victim_not_group_membership",HatchlingProtectionTarget(&f.caster)==&f.high);
    }
    {
        Fixture f; f.mage();
        std::vector<Creature*> adds{&f.add,&f.add2};
        check("mage_improved_blizzard_runs",ai::janalai::TryAreaSlow(&f.ai,adds));
        check("mage_uses_damage_area_admission",ai::dpsfsm::areaCalls>0);
        check("mage_records_successful_cast",f.ai.casts==1 && PlayerbotAI::records==1);
        float px=0, py=0, pz=0;
        ai::janalai::PickupPoint(&f.caster,px,py,pz);
        check("mage_cast_center_is_pickup",f.ai.castX==px && f.ai.castY==py && f.ai.castZ==pz);
    }
    {
        Fixture f; f.mage();
        float x,y,z;ai::janalai::PickupPoint(&f.caster,x,y,z);
        f.add2.ignoreStorage=128;
        check("ignore_aoe_slow_counts_only_eligible_hatchlings",
            ai::janalai::CountUnslowed({&f.add,&f.add2},x,y,z,8)==1);
        check("ignore_aoe_slow_cannot_supply_second_target",
            !ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}) && f.ai.casts==0);
        f.add.ignoreStorage=128;
        check("ignore_aoe_all_ignored_slow_count_zero",
            ai::janalai::CountUnslowed({&f.add,&f.add2},x,y,z,8)==0);
        f.add.ignoreStorage=f.add2.ignoreStorage=0;
        check("ignore_aoe_clear_restores_slow_threshold",ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
    }
    {
        Fixture f; f.mage(); ai::dpsfsm::areaAllowed=false;
        check("mage_area_admission_rejection",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        check("mage_rejection_prevents_cast",f.ai.casts==0 && ai::dpsfsm::areaCalls==1);
    }
    {
        Fixture f; f.mage();
        f.add.x=50; f.add2.x=53;
        check("mage_detached_dense_pack_cannot_relocate_blizzard",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        check("mage_detached_pack_causes_no_cast",f.ai.casts==0);
        f.instance.waves=2; f.mage();
        float px,py,pz;
        ai::janalai::PickupPoint(&f.caster,px,py,pz);
        check("mage_second_wave_uses_north_pickup",ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2})
            && std::abs(f.ai.castX-px)<0.001f && std::abs(f.ai.castY-py)<0.001f && py>sSpellMgr.point.target_Y);
    }
    {
        Fixture f; f.mage(); sSpellMgr.present=false;
        check("mage_missing_pickup_data_rejected",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
    }
    {
        Fixture f; f.mage(); f.caster.overrides.clear();
        check("mage_requires_slow_talent",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.caster.overrides.insert(988);
        check("mage_second_talent_rank",ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.caster.overrides={989};
        check("mage_third_talent_rank",ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
    }
    {
        Fixture f; f.mage(); f.add.slow=-50; f.add2.slow=-50;
        check("mage_already_slowed_rejected",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.add.slow=0;
        check("mage_only_one_unslowed_rejected",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.add2.slow=0; f.add2.x=20;
        check("mage_split_pack_rejected",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
    }
    {
        Fixture f; f.mage(); f.ai.issued=true;
        check("mage_respects_skill_budget",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.ai.issued=false; f.caster.casting=true;
        check("mage_preserves_current_cast",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.caster.casting=false; f.caster.ready=false;
        check("mage_respects_spell_ready",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.caster.ready=true; f.ai.canCast=false;
        check("mage_respects_native_cast_admission",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        f.ai.canCast=true; f.ai.castResult=false;
        check("mage_respects_cast_result",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
    }
    {
        Fixture f; f.mage();
        sSpellTemplate.present=false;
        check("mage_missing_spell_rejected",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
        sSpellTemplate.present=true; sSpellRadiusStore.radius=0;
        check("mage_zero_radius_rejected",!ai::janalai::TryAreaSlow(&f.ai,{&f.add,&f.add2}));
    }
    {
        Fixture f; SpellEntry spell;
        spell.Id=122;
        check("dungeon_frost_nova_rank_one_rejected",!ai::dpsfsm::DungeonFrostNovaAllowed(&f.caster,&spell));
        spell.Id=865;
        check("dungeon_frost_nova_other_rank_rejected",!ai::dpsfsm::DungeonFrostNovaAllowed(&f.caster,&spell));
        check("coordinate_area_keeps_nova_ban",!ai::dpsfsm::CanStartDamageArea(&f.caster,&spell,0,0,0));
        check("nova_ban_precedes_area_stub",ai::dpsfsm::areaCalls==0);
        f.map.dungeon=false;
        check("outdoor_frost_nova_unchanged",ai::dpsfsm::DungeonFrostNovaAllowed(&f.caster,&spell));
        f.map.dungeon=true; spell.Id=10;
        check("non_nova_coordinate_area_admitted",ai::dpsfsm::CanStartDamageArea(&f.caster,&spell,0,0,0));
        ai::dpsfsm::areaAllowed=false;
        check("non_nova_coordinate_area_still_gated",!ai::dpsfsm::CanStartDamageArea(&f.caster,&spell,0,0,0));
    }

    using ai::dpsfsm::JanalaiAoeReady;
    using ai::dpsfsm::Mem;
    // Real entry-gate body: same native-distance API as PalConsecrate.
    // Synthetic world has zero body radii; body-size geometry is core-owned.
    for (unsigned threshold : {5u,10u})
    {
        Fixture f; f.caster.classId=CLASS_WARLOCK;
        auto* memory=Mem(f.collector.GetGUIDLow());
        memory->params["janalai_aoe_entry_count"]=threshold;
        std::vector<Creature> adds(threshold);
        f.map.store.creatures.clear();
        f.collector.x=sSpellMgr.point.target_X;
        f.collector.y=sSpellMgr.point.target_Y;
        f.collector.z=sSpellMgr.point.target_Z;
        for (unsigned i=0;i<threshold;++i)
        {
            auto& add=adds[i];add.guid=1000+i;add.entry=NPC_HATCHLING;add.map=&f.map;
            add.x=f.collector.x+9;add.y=f.collector.y;add.z=f.collector.z;
            f.map.store.creatures.emplace(add.guid,&add);
        }
        std::string prefix="entries_"+std::to_string(threshold)+"_";
        check(prefix+"spawned_outside_does_not_count",!JanalaiAoeReady(&f.caster)&&memory->janalaiAoeEntered.empty());
        for (unsigned i=0;i<threshold;++i)
        {
            adds[i].x=f.collector.x+7;
            check(prefix+"opens_at_exact_count_"+std::to_string(i+1),
                JanalaiAoeReady(&f.caster)==(i+1==threshold));
            JanalaiAoeReady(&f.caster);
            check(prefix+"duplicates_do_not_increment_"+std::to_string(i+1),memory->janalaiAoeEntered.size()==i+1);
        }
        adds[0].alive=false; adds[1].x=f.collector.x+20;
        check(prefix+"death_and_leaving_do_not_reclose",JanalaiAoeReady(&f.caster));
        f.instance.waves=2;
        check(prefix+"second_wave_resets",!JanalaiAoeReady(&f.caster)&&memory->janalaiAoeEntered.size()==threshold-2);
        f.map.instanceId=5;f.map.store.creatures.clear();
        check(prefix+"new_instance_resets",!JanalaiAoeReady(&f.caster)&&memory->janalaiAoeEntered.empty());
        memory->janalaiAoeEntered.insert(99);f.collector.combat=false;
        ai::dpsfsm::ResetJanalaiAoeEntries(&f.collector,memory);
        check(prefix+"out_of_combat_retry_resets",memory->janalaiAoeEntered.empty()&&memory->janalaiAoeWave==0);
    }
    {
        Fixture f;
        f.collector.x=f.add.x;f.collector.y=f.add.y;f.collector.z=f.add.z;
        check("default_ten_entries_blocks_dps_at_one",!JanalaiAoeReady(&f.caster)
            && Mem(f.collector.GetGUIDLow())->janalaiAoeEntered.size()==1);
        check("collector_not_delayed_by_aoe_entry_gate",JanalaiAoeReady(&f.collector));
        f.instance.state=0;
        check("inactive_encounter_aoe_unchanged",JanalaiAoeReady(&f.caster));
    }
    {
        Fixture f; f.caster.classId=CLASS_WARLOCK;
        f.collector.x=f.add.x;f.collector.y=f.add.y;f.collector.z=f.add.z;
        auto* memory=Mem(f.collector.GetGUIDLow());
        std::vector<Creature> adds(10);f.map.store.creatures.clear();
        memory->params["janalai_aoe_entry_count"]=10;
        for(unsigned i=0;i<adds.size();++i){auto& add=adds[i];
            add.guid=1000+i;add.entry=NPC_HATCHLING;add.map=&f.map;
            add.x=f.collector.x;add.y=f.collector.y;add.z=f.collector.z;
            f.map.store.creatures.emplace(add.guid,&add);}
        adds.back().ignoreStorage=128;
        check("ignore_aoe_nine_eligible_plus_one_ignored_keeps_entry_gate_closed",
            !JanalaiAoeReady(&f.caster)&&memory->janalaiAoeEntered.size()==9);
        check("ignore_aoe_collector_keeps_first_add_consecration",JanalaiAoeReady(&f.collector));
        adds.back().ignoreStorage=0;
        check("ignore_aoe_clear_tenth_entry_opens_gate",
            JanalaiAoeReady(&f.caster)&&memory->janalaiAoeEntered.size()==10);
    }
    {
        Fixture f; f.caster.classId=CLASS_WARLOCK;
        float x,y,z;ai::janalai::PickupPoint(&f.caster,x,y,z);
        f.collector.x=x;f.collector.y=y;f.collector.z=z;
        f.map.store.creatures.emplace(f.add2.guid,&f.add2);
        for(Creature* add:{&f.add,&f.add2}){add->x=x;add->y=y;add->z=z;}
        Mem(f.collector.GetGUIDLow())->params["janalai_aoe_entry_count"]=1;
        auto* memory=Mem(f.caster.GetGUIDLow());
        f.add2.ignoreStorage=128;
        check("ignore_aoe_seed_cannot_count_ignored_second_blast_target",
            ai::dpsfsm::JanalaiSeedTarget(&f.ai,memory)==nullptr);
        f.add2.ignoreStorage=0;
        check("ignore_aoe_clear_restores_two_target_seed",ai::dpsfsm::JanalaiSeedTarget(&f.ai,memory)!=nullptr);
        Creature eligible;eligible.guid=1002;eligible.entry=NPC_HATCHLING;eligible.map=&f.map;
        eligible.x=x;eligible.y=y;eligible.z=z;
        f.map.store.creatures.emplace(eligible.guid,&eligible);f.add2.ignoreStorage=128;
        f.add2.threat.owner=&f.collector;
        f.add2.health=1000;f.add.health=100;eligible.health=100;
        check("ignore_aoe_seed_center_remains_legal_with_two_other_counted_targets",
            ai::dpsfsm::JanalaiSeedTarget(&f.ai,memory)==&f.add2);
        f.add2.threat.threat=0;
        check("ignore_aoe_does_not_grant_collection_or_threat_exemption",
            !JanalaiDamageReady(&f.caster,&f.add2));
        f.add2.ignoreStorage=132;f.add2.threat.threat=0;
        check("ignore_aoe_seed_preserves_independent_ignore_threat_bit",
            JanalaiDamageReady(&f.caster,&f.add2));
    }
    {
        Fixture f;f.caster.classId=CLASS_WARLOCK;
        float x,y,z;ai::janalai::PickupPoint(&f.caster,x,y,z);
        f.collector.x=x;f.collector.y=y;f.collector.z=z;
        auto* memory=Mem(f.caster.GetGUIDLow());
        std::vector<Creature> adds(10);
        Mem(f.collector.GetGUIDLow())->params["janalai_aoe_entry_count"]=adds.size();
        f.map.store.creatures.clear();
        for(unsigned i=0;i<adds.size();++i)
        {
            auto& add=adds[i];add.guid=1000+i;add.entry=NPC_HATCHLING;add.map=&f.map;
            add.x=x;add.y=y;add.z=z;add.health=10000-i*100;
            add.ignoreStorage=4;add.threat.owner=&f.collector;
            f.map.store.creatures.emplace(add.guid,&add);
        }
        auto choose=[&](){return ai::dpsfsm::JanalaiSeedTarget(&f.ai,memory);};
        for(unsigned i=0;i<adds.size();++i)
        {
            Creature* selected=choose();
            check("seed_spreads_to_fresh_center_"+std::to_string(i),selected==&adds[i]);
            if(selected) selected->ownedAuras.insert({27243,f.caster.GetObjectGuid()});
        }
        check("all_centers_seeded_prevents_overwrite",choose()==nullptr);
        adds[0].ownedAuras.clear();
        check("resolved_seed_center_becomes_eligible",choose()==&adds[0]);
        adds[0].ownedAuras.insert({27243,f.high.GetObjectGuid()});
        check("different_casters_seed_does_not_block_own_seed",choose()==&adds[0]);
        f.caster.casting=true;
        check("pending_cast_remains_native_admission",choose()==nullptr);
        f.caster.casting=false;ai::dpsfsm::seedThreatAllowed=false;
        check("seed_selector_preserves_blast_threat_admission",choose()==nullptr);
        ai::dpsfsm::seedThreatAllowed=true;
        for(auto& add : adds) add.ownedAuras.clear();
        adds[0].health=100;
        check("seed_selector_prefers_higher_remaining_health",choose()==&adds[1]);
    }
    std::cout << "{\"checks\":" << passed.size()+failed.size()
              << ",\"passed\":" << passed.size() << ",\"failed\":" << failed.size()
              << ",\"passed_names\":[";
    for (std::size_t i=0;i<passed.size();++i) std::cout << (i ? "," : "") << '"' << passed[i] << '"';
    std::cout << "],\"failed_names\":[";
    for (std::size_t i=0;i<failed.size();++i) std::cout << (i ? "," : "") << '"' << failed[i] << '"';
    std::cout << "]}\n";
    return failed.empty() ? 0 : 1;
}
