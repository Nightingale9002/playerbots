#include <cstdint>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include "playerbot/strategy/DpsFsmPolicy.h"
using uint32 = uint32_t;
using int32 = int32_t;
using ObjectGuid = uint32;
enum { CLASS_WARLOCK = 9, CLASS_PALADIN = 2, CLASS_ROGUE = 4,
       NPC_JANALAI = 23578, NPC_HATCHLING = 23598, POWER_MANA = 0,
       CURRENT_GENERIC_SPELL = 1, SPELL_STATE_CASTING = 2, SPELL_STATE_FINISHED = 7,
       TYPE_JANALAI = 1, IN_PROGRESS = 1, TYPEID_UNIT = 3, DIST_CALC_NONE = 0,
       MAX_EFFECT_INDEX = 3, SPELL_EFFECT_SCHOOL_DAMAGE = 1, SPELL_EFFECT_ENVIRONMENTAL_DAMAGE,
       SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL, SPELL_EFFECT_WEAPON_DAMAGE,
       SPELL_EFFECT_NORMALIZED_WEAPON_DMG, SPELL_EFFECT_WEAPON_PERCENT_DAMAGE,
       SPELL_EFFECT_HEALTH_LEECH, SPELL_EFFECT_POWER_BURN, SPELL_EFFECT_PERSISTENT_AREA_AURA,
       SPELL_AURA_PERIODIC_DAMAGE = 21, SPELL_AURA_PERIODIC_DAMAGE_PERCENT,
       SPELL_AURA_PERIODIC_LEECH, SPELL_AURA_POWER_BURN_MANA, SPELL_AURA_PROC_TRIGGER_DAMAGE };
namespace policy = ai::dpsfsm::policy;
namespace dpsfsm = ai::dpsfsm;
using SpellTarget = uint32;
bool IsAreaEffectTarget(SpellTarget target) { return target == 15; }
namespace BotState { enum { BOT_STATE_COMBAT }; }
struct Player;
struct PlayerbotAI;
struct Unit;
struct Group;
struct InstanceData { virtual ~InstanceData() = default; };
struct ObjectStore {
    std::map<uint32, Unit*> units;
    template<class T> auto begin() { return units.begin(); }
    template<class T> auto end() { return units.end(); }
};
struct Map {
    bool dungeon = true;
    uint32 id = 568;
    Unit* resolved = nullptr;
    InstanceData* instance = nullptr;
    ObjectStore store;
    bool IsDungeon() { return dungeon; }
    bool IsRaid() { return false; }
    Unit* GetUnit(ObjectGuid);
    InstanceData* GetInstanceData() { return instance; }
    ObjectStore& GetObjectsStore() { return store; }
};
struct ThreatManager {
    Unit* owner;
    float getThreat(Player*);
    Unit* getCurrentVictim();
};
struct Unit {
    bool alive = true, inWorld = true;
    bool combat = true, elite = false;
    Unit* victim = nullptr;
    float tankThreat = 0, selfThreat = 100, distanceSquared = 0;
    ThreatManager threat{this};
    uint32 entry = NPC_HATCHLING, guid = 2;
    Map* map = nullptr;
    std::set<uint32> auras;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return inWorld; }
    bool IsInCombat() const { return combat; }
    Unit* GetVictim() { return victim; }
    ThreatManager& getThreatManager() { return threat; }
    bool IsInMap(Player*);
    bool HasAura(uint32 id) { return auras.count(id); }
    uint32 GetEntry() const { return entry; }
    uint32 GetMapId() const { return map ? map->id : 0; }
    uint32 GetGUIDLow() const { return guid; }
    ObjectGuid GetObjectGuid() const { return guid; }
    int GetTypeId() const { return TYPEID_UNIT; }
    uint32 GetHealth() const { return 10000; }
    bool IsElite() const { return elite; }
    float GetDistance(float, float, float, int) { return distanceSquared; }
};
using Creature = Unit;
struct SpellEntry {
    uint32 Id = policy::kSeedLearnedSpell;
    uint32 Effect[3]{}, EffectApplyAuraName[3]{}, EffectImplicitTargetA[3]{},
           EffectImplicitTargetB[3]{}, EffectChainTarget[3]{}, EffectTriggerSpell[3]{};
};
struct SpellTargets {
    ObjectGuid guid = 2;
    ObjectGuid getUnitTargetGuid() { return guid; }
};
struct Spell {
    SpellEntry* m_spellInfo = nullptr;
    SpellTargets m_targets;
    int state = SPELL_STATE_CASTING;
    int getState() { return state; }
};
struct Player : Unit {
    int cls = CLASS_PALADIN;
    bool attackable = true, casting = false, gcd = false, wisdom = false, tank = true, heal = false;
    uint32 mana = 9000, maxMana = 10000;
    Group* group = nullptr;
    Spell* spell = nullptr;
    PlayerbotAI* ai = nullptr;
    int getClass() { return cls; }
    Map* GetMap() { return map; }
    Group* GetGroup() { return group; }
    uint32 GetGUIDLow() { return guid; }
    char const* GetName() { return "fixture"; }
    bool IsInCombat() { return combat; }
    bool CanAttack(Unit*) { return attackable; }
    bool CanReachWithMeleeAttack(Unit*) { return true; }
    Spell* GetCurrentSpell(int) { return spell; }
    PlayerbotAI* GetPlayerbotAI() { return ai; }
    uint32 GetMaxPower(int) { return maxMana; }
    uint32 GetPower(int) { return mana; }
};
float ThreatManager::getThreat(Player* player) { return player->tank ? owner->tankThreat : owner->selfThreat; }
Unit* ThreatManager::getCurrentVictim() { return owner->victim; }
struct GroupReference {
    Player* player = nullptr;
    GroupReference* following = nullptr;
    Player* getSource() { return player; }
    GroupReference* next() { return following; }
};
struct Group {
    GroupReference* first = nullptr;
    ObjectGuid leader = 1;
    GroupReference* GetFirstMember() { return first; }
    bool IsLeader(ObjectGuid guid) { return leader == guid; }
};
bool Unit::IsInMap(Player* bot) { return map == bot->map; }
Unit* Map::GetUnit(ObjectGuid guid) { return resolved && resolved->guid == guid ? resolved : nullptr; }
struct PlayerbotAI {
    Player* bot = nullptr;
    bool aoe = true, issued = false;
    bool HasStrategy(char const*, int) { return aoe; }
    bool SkillIssuedThisTick() { return issued; }
    static bool IsTank(Player* p) { return p->tank; }
    static bool IsHeal(Player* p) { return p->heal; }
    static bool PullAdmissionTraceEnabled() { return false; }
};
enum class State { Maintain, Recover };
struct BotMem {
    bool holdThisTick = false;
    char const* holdIntent = nullptr;
    State state = State::Maintain;
    uint32 lastThreatLog = 0;
    time_t lastPotionTry = 0;
};
struct Snapshot {
    Player* bot = nullptr;
    Unit* target = nullptr;
    bool singleTargetOnly = false, aoeLayer = false, tankAlive = true;
    bool casting = false, gcd = false, moving = false;
    float myThreat = 100, tankThreat = 100, power = 90;
};
struct WorldTimer {
    static uint32 getMSTime() { return 1000; }
    static uint32 getMSTimeDiff(uint32 before, uint32 now) { return now - before; }
};
struct Log { template<class... Args> void outError(char const*, Args...) {} } sLog;
struct SpellMgr { uint32 GetFirstSpellInChain(uint32 id) { return id; } } sSpellMgr;
#include "tests/JanalaiArenaQueryFixture.h"
namespace ai::dpsfsm { bool SkipEngine(uint32) { return false; } }
namespace AttackAction {
    bool control = true, finish = false;
    bool ShouldControlThreat(PlayerbotAI*, Player*, Unit*, bool = false) { return control; }
    bool CanFinishWithinTankThreat(PlayerbotAI*, Player*, Unit*, SpellEntry const* = nullptr) { return finish; }
    bool WaitingForTankThreat(PlayerbotAI*, Player*, Unit*);
    bool WaitingForTankThreat(PlayerbotAI*, Player*, Unit*, SpellEntry const*, unsigned = 1);
    bool IsDamageArea(SpellEntry const*);
    bool IsEliteThreatTarget(Unit* target) { return target && target->elite; }
    bool UsesRankedTankCeiling(Unit*, Player*) { return false; }
    float AreaDamageThreat(Player*, Unit*, SpellEntry const*, unsigned) { return 0; }
    float AreaDamageShare(Player*, Unit*, SpellEntry const*) { return 0; }
}
struct Instance : InstanceData {
    bool progress = true;
    Creature* boss = nullptr;
    uint32 GetData(uint32) { return progress ? IN_PROGRESS : 0; }
    Creature* GetSingleCreatureFromStorage(uint32 entry, bool) { return entry == NPC_JANALAI ? boss : nullptr; }
};
using instance_zulaman = Instance;
namespace janalai {
    Player* collector = nullptr;
    Instance instance;
    constexpr uint32 HatcherRight = 23818, HatcherLeft = 24504;
    struct Tanks { Player* main = nullptr; Player* adds = nullptr; };
    instance_zulaman* ActiveInstance(Player*);
    bool Center(Player* bot, float& x, float& y, float& z) {
        x = y = z = 0;
        return ActiveInstance(bot) != nullptr;
    }
    // SHARED_JANALAI_HELPERS
}
namespace creaturecombat {
    struct ThreatRule { float dpsPct = 120; bool Enabled() const { return false; } };
    ThreatRule GetThreatRule(uint32, uint32) { return {}; }
}
namespace PossibleAttackTargetsValue {
    bool IsOrderedFocus(Unit*, Player*) { return false; }
    uint32 IgnoreModeOf(Unit*) { return 0; }
}
namespace targetpolicy { bool IgnoresThreat(uint32) { return false; } }
namespace ThreatValue {
    float GetTankThreat(PlayerbotAI*, Unit* target, unsigned = 0) { return target->tankThreat; }
}
namespace partypos { enum { ROLE_MELEE = 1 }; int RoleOf(Player*, Unit*) { return 0; } }
namespace ai::combatmovement {
    struct BotState { uint32 threatHolds = 0, threatLogAt = 0, threatGateTarget = 0;
        bool threatGateHolding = false; } state;
    BotState& StateOf(Player*) { return state; }
    bool IsRouteBoss(uint32, uint32) { return false; }
    bool IsImmuneToTaunt(Creature*) { return false; }
}
struct Config {
    uint32 waitForAttackThreatHoldPercent = 100, waitForAttackThreatResumePercent = 90,
           waitForAttackThreatLead = 500, waitForAttackThreatLeadBoss = 1500,
           waitForAttackThreatLeadImmune = 3000;
} sPlayerbotAIConfig;
struct ServerFacade {
    std::map<uint32, SpellEntry> spells;
    bool IsAlive(Player* p) { return p->IsAlive(); }
    SpellEntry const* LookupSpellInfo(uint32 id) {
        auto it = spells.find(id);
        return it == spells.end() ? nullptr : &it->second;
    }
} sServerFacade;
// REAL_ATTACK_THREAT_GATE
std::vector<std::string> actions;
bool potionAllowed = true, sealAllowed = true, judgementAllowed = true, focusAllowed = true;
bool areaAllowed = true, seedAllowed = true;
Unit* explicitJudgementTarget = nullptr;
Unit* explicitSeedTarget = nullptr;
Unit* seedHost = nullptr;
namespace potions {
    constexpr uint32 Mana = 22832;
    bool Use(PlayerbotAI*, uint32 item) {
        actions.push_back("native-potion:" + std::to_string(item));
        return potionAllowed;
    }
}
double TP(BotMem*, char const*, double fallback) { return fallback; }
void BuildSnapshot(PlayerbotAI*, BotMem*, Snapshot& s, Unit* target) {
    s.bot = janalai::collector;
    s.target = target;
    s.casting = s.bot->casting;
    s.gcd = s.bot->gcd;
    s.power = 100.0f * s.bot->mana / s.bot->maxMana;
}
bool TankFocusTarget(PlayerbotAI*, BotMem*, Snapshot& s, Unit* target) {
    actions.push_back("focus-boss");
    if (focusAllowed) s.bot->victim = target;
    return focusAllowed;
}
bool PalKeepBuff(PlayerbotAI*, BotMem*, Snapshot& s, char const* spell) {
    if (s.bot->wisdom) return false;
    actions.push_back(spell);
    if (sealAllowed && !s.gcd) { s.bot->wisdom = true; return true; }
    return false;
}
bool PalBuffUp(PlayerbotAI*, Player* bot, BotMem*, char const*) { return bot->wisdom; }
bool TryCast(PlayerbotAI*, BotMem*, Snapshot&, char const* spell, Unit* target) {
    actions.push_back(spell);
    explicitJudgementTarget = target;
    return judgementAllowed;
}
bool TryCastSelf(PlayerbotAI*, BotMem*, Snapshot&, char const*) { return false; }
bool AdmittedAreaCast(Player*, Spell*, Unit*) { actions.push_back("blast-admission"); return areaAllowed; }
// REAL_JANALAI_DAMAGE_READY
bool TryJanalaiSeed(PlayerbotAI*, BotMem*, Snapshot&) {
    actions.push_back("select-seed-host");
    if (!seedAllowed || !seedHost) return false;
    explicitSeedTarget = seedHost;
    return true;
}
bool TryAreaRotation(PlayerbotAI*, BotMem*, Snapshot&, Unit*) {
    actions.push_back("fallback-area");
    return true;
}
bool UseManaPotion(BotMem*, Snapshot&, double pctOverride = -1.0);
// PRODUCTION_HELPERS

unsigned checks = 0, failures = 0;
void check(bool ok, char const* label) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL " << label << '\n'; }
}
unsigned count(std::string const& action) {
    unsigned result = 0;
    for (auto const& value : actions) if (value == action) ++result;
    return result;
}
struct Fixture {
    Map map;
    Player bot, main, dps;
    Creature boss, hatchling, host, hatcher;
    Group group;
    GroupReference mainRef, collectorRef, dpsRef;
    PlayerbotAI ai;
    BotMem mem;
    Snapshot s;
    SpellEntry seed;
    Spell cast;
    Fixture() {
        bot.map = main.map = dps.map = boss.map = hatchling.map = host.map = hatcher.map = &map;
        main.guid = 1; bot.guid = 20; dps.guid = 30;
        main.cls = 1; dps.cls = CLASS_WARLOCK; dps.tank = false;
        bot.group = main.group = dps.group = &group;
        mainRef = {&main, &collectorRef}; collectorRef = {&bot, &dpsRef}; dpsRef = {&dps, nullptr};
        group.first = &mainRef; group.leader = main.guid;
        hatchling.victim = &bot;
        map.store.units[2] = &hatchling;
        boss.entry = NPC_JANALAI;
        boss.guid = 10;
        host.guid = 3;
        map.resolved = &host;
        bot.ai = &ai;
        ai.bot = &bot;
        s.bot = &bot;
        s.target = &hatchling;
        cast.m_spellInfo = &seed;
        cast.m_targets.guid = host.guid;
        janalai::collector = &bot;
        map.instance = &janalai::instance;
        janalai::instance.progress = true;
        janalai::instance.boss = &boss;
        actions.clear();
        potionAllowed = sealAllowed = judgementAllowed = focusAllowed = true;
        areaAllowed = seedAllowed = true;
        explicitJudgementTarget = explicitSeedTarget = nullptr;
        seedHost = &host;
        sServerFacade.spells.clear();
        SpellEntry explosion;
        explosion.Id = policy::kSeedExplosionSpell;
        explosion.Effect[0] = SPELL_EFFECT_SCHOOL_DAMAGE;
        explosion.EffectImplicitTargetA[0] = 15;
        sServerFacade.spells[explosion.Id] = explosion;
    }
};
int main() {
    // The same high-threat loose hatchling is free only in the single layer.
    for (bool single : {false, true}) for (bool area : {false, true}) {
        Fixture f;
        f.hatchling.victim = &f.dps;
        f.s.singleTargetOnly = single;
        f.s.aoeLayer = area;
        bool allowed = single && !area;
        check((EvalThreat(&f.mem, f.s) == ThreatLevel::Open) == allowed,
              "loose hatchling changes EvalThreat only for a single-target snapshot");
        check(WarlockThreatOk(&f.mem, f.s) == allowed,
              "warlock keeps its normal AOE threat budget for a loose hatchling");
    }
    { Fixture f; f.s.singleTargetOnly = true;
      check(EvalThreat(&f.mem, f.s) == ThreatLevel::Wait && !WarlockThreatOk(&f.mem, f.s),
            "collected or ordinary target retains high-threat wait"); }
    // Seed selection runs even while the ordinary focus is boss, unrelated or absent.
    for (int focus : {0, 1, 2}) {
        Fixture f; f.bot.cls = CLASS_WARLOCK; f.bot.tank = false;
        f.s.target = focus == 0 ? nullptr : focus == 1 ? &f.boss : &f.hatchling;
        check(TryEncounterAddAoe(&f.ai, &f.mem, f.s) && explicitSeedTarget == &f.host
              && !count("fallback-area"), "independent seed host ignores old target collection/entry/null gate");
    }
    for (int gate : {0, 1, 2, 3}) {
        Fixture f; f.bot.cls = CLASS_WARLOCK; f.bot.tank = false;
        f.ai.aoe = gate != 0; f.s.casting = gate == 1; f.s.gcd = gate == 2; f.s.moving = gate == 3;
        check(!TryEncounterAddAoe(&f.ai, &f.mem, f.s) && !count("select-seed-host"),
              "independent seed keeps strategy/cast/GCD/movement gates");
    }
    { Fixture f; f.bot.cls = CLASS_WARLOCK; f.bot.tank = false; f.s.target = &f.boss; seedAllowed = false;
      check(!TryEncounterAddAoe(&f.ai, &f.mem, f.s) && !count("fallback-area"),
            "no admitted host cannot unlock ground AOE on old boss focus"); }
    { Fixture f; f.bot.cls = CLASS_WARLOCK; f.bot.tank = false; seedAllowed = false;
      check(!TryEncounterAddAoe(&f.ai, &f.mem, f.s) && !count("fallback-area"),
            "loose/uncollected old focus cannot borrow seed fallback admission");
      f.hatchling.tankThreat = 1000;
      check(TryEncounterAddAoe(&f.ai, &f.mem, f.s) && count("fallback-area") == 1,
            "collected focus retains existing independent area rotation"); }
    { Fixture f; f.bot.cls = CLASS_WARLOCK; f.bot.spell = &f.cast;
      check(KeepJanalaiSeedCast(&f.bot) && count("blast-admission") == 1,
            "live legal seed can finish despite focus rescore");
      areaAllowed = false;
      check(!KeepJanalaiSeedCast(&f.bot), "seed loses protection when full blast admission fails"); }
    for (int invalid : {0, 1, 2, 3, 4, 5, 6, 7}) {
        Fixture f; f.bot.cls = CLASS_WARLOCK; f.bot.spell = &f.cast;
        if (invalid == 0) f.bot.cls = CLASS_PALADIN;
        if (invalid == 1) janalai::instance.progress = false;
        if (invalid == 2) f.bot.spell = nullptr;
        if (invalid == 3) f.cast.state = SPELL_STATE_FINISHED;
        if (invalid == 4) f.seed.Id = 686;
        if (invalid == 5) f.host.alive = false;
        if (invalid == 6) f.host.inWorld = false;
        if (invalid == 7) f.bot.attackable = false;
        check(!KeepJanalaiSeedCast(&f.bot), "nonseed/inactive/invalid cast gets no focus preservation");
    }
    { Fixture f;
      check(!TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot) && actions.empty(),
            "living waves keep normal collector tank rotation"); }
    { Fixture f; f.map.store.units.clear();
      check(!TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.main) && actions.empty(),
            "main tank cannot borrow collector recovery"); }
    { Fixture f; f.map.store.units.clear(); janalai::instance.progress = false;
      check(!TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot) && actions.empty(),
            "other fight or map cannot borrow recovery"); }
    { Fixture f; f.map.store.units.clear(); f.bot.mana = 5000;
      check(TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot)
            && count("native-potion:22832") == 1 && !count("seal of wisdom") && !count("judgement")
            && f.bot.mana == 5000, "real potion helper owns item/CD admission without direct mana mutation");
      check(f.bot.victim == &f.boss && f.mem.holdThisTick && f.mem.state == State::Recover,
            "recovery explicitly targets boss and owns tick before ordinary upkeep"); }
    { Fixture f; f.map.store.units.clear(); f.bot.mana = 5000; potionAllowed = false;
      check(TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot)
            && count("native-potion:22832") == 1 && count("seal of wisdom") == 1 && f.bot.mana == 5000,
            "native potion refusal leaves mana unchanged and permits wisdom setup");
      actions.clear();
      check(TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot) && !count("native-potion:22832"),
            "existing potion retry throttle remains active"); }
    { Fixture f; f.map.store.units.clear();
      check(TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot)
            && count("seal of wisdom") == 1 && !count("judgement") && !count("native-potion:22832"),
            "small mana deficit uses wisdom setup without wasting potion");
      actions.clear();
      check(TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot) && count("judgement") == 1
            && explicitJudgementTarget == &f.boss, "wisdom judgement always uses Janalai boss explicitly"); }
    { Fixture f; f.map.store.units.clear(); f.bot.wisdom = true; f.boss.auras.insert(27164);
      check(TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot)
            && actions == std::vector<std::string>{"focus-boss"},
            "ready wisdom pair leaves only boss white swings in final or between-wave gap");
      f.map.store.units[2] = &f.hatchling; actions.clear();
      check(!TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot) && actions.empty(),
            "new hatchling/hatcher immediately releases ordinary tank rotation"); }
    for (int busy : {0, 1, 2}) {
        Fixture f; f.map.store.units.clear();
        if (busy == 0) f.bot.casting = true;
        if (busy == 1) f.ai.issued = true;
        if (busy == 2) focusAllowed = false;
        check(TickJanalaiCollectorRecovery(&f.ai, &f.mem, &f.bot)
              && actions == std::vector<std::string>{"focus-boss"},
              "recovery preserves current cast/skill budget and failed target admission");
    }
    // Full production threat function and damage-area graph; no replacement
    // loose/collector predicate or precomputed ST-vs-AOE answer is supplied.
    {
        Fixture f;
        f.hatchling.victim = &f.dps;
        f.hatchling.tankThreat = 0;
        SpellEntry single, seed, blizzard;
        single.Id = 686;
        seed.Id = policy::kSeedLearnedSpell;
        blizzard.Id = 27085;
        blizzard.Effect[0] = SPELL_EFFECT_PERSISTENT_AREA_AURA;
        blizzard.EffectApplyAuraName[0] = SPELL_AURA_PERIODIC_DAMAGE;
        check(!AttackAction::IsDamageArea(&single) && AttackAction::IsDamageArea(&seed)
              && AttackAction::IsDamageArea(&blizzard),
              "real area graph follows native Seed explosion and persistent Blizzard effects");
        check(janalai::LooseHatchling(&f.dps, &f.hatchling)
              && !AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling)
              && !AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling, &single),
              "zero collector threat with real teammate victim immediately permits ST and auto/pet gate");
        check(AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling, &seed)
              && AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling, &blizzard),
              "same loose target with zero collector threat still holds Seed and damaging Blizzard");
        check(!JanalaiDamageReady(&f.dps, &f.hatchling),
              "real collection helper keeps uncollected loose target closed to general AOE admission");
        f.hatchling.victim = &f.bot;
        check(!janalai::LooseHatchling(&f.dps, &f.hatchling)
              && AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling, &single),
              "victim returning to collector immediately restores ordinary ST lead gate");
        f.hatchling.victim = nullptr;
        check(!janalai::LooseHatchling(&f.dps, &f.hatchling)
              && AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling),
              "no real victim cannot earn loose-target ST exemption");
        f.hatchling.victim = &f.dps;
        f.map.id = 530;
        check(!janalai::LooseHatchling(&f.dps, &f.hatchling)
              && AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling),
              "other map cannot earn Janalai ST exemption");
        f.map.id = 568;
        janalai::instance.progress = false;
        check(!janalai::LooseHatchling(&f.dps, &f.hatchling)
              && AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling),
              "inactive encounter cannot earn Janalai ST exemption");
        janalai::instance.progress = true;
        f.hatchling.entry = NPC_JANALAI;
        check(!janalai::LooseHatchling(&f.dps, &f.hatchling)
              && AttackAction::WaitingForTankThreat(&f.ai, &f.dps, &f.hatchling),
              "boss or other creature cannot earn hatchling exemption");
        f.hatchling.entry = NPC_HATCHLING;
        f.bot.tank = f.main.tank = false;
        check(!janalai::LooseHatchling(&f.dps, &f.hatchling),
              "missing designated collector cannot classify a loose hatchling");
    }
    for (uint32 entry : {janalai::HatcherRight, janalai::HatcherLeft}) {
        Fixture f;
        f.map.store.units.clear();
        check(janalai::CollectorRecovering(&f.bot), "empty real map scan admits collector recovery");
        f.hatcher.entry = entry;
        f.hatcher.combat = false;
        f.map.store.units[50] = &f.hatcher;
        check(!janalai::CollectorRecovering(&f.bot),
              "alive InWorld hatcher blocks recovery even while moving outside combat");
        f.hatcher.alive = false;
        check(janalai::CollectorRecovering(&f.bot), "dead hatcher no longer blocks recovery");
        f.hatcher.alive = true;
        f.hatcher.inWorld = false;
        check(janalai::CollectorRecovering(&f.bot), "hatcher outside world no longer blocks recovery");
    }
    {
        Fixture f;
        f.map.store.units.clear();
        check(janalai::CollectorRecovering(&f.bot), "collector starts gap without a synthetic recovery flag");
        f.map.store.units[2] = &f.hatchling;
        check(!janalai::CollectorRecovering(&f.bot), "live combat hatchling immediately ends real recovery");
        f.hatchling.alive = false;
        check(janalai::CollectorRecovering(&f.bot), "dead hatchling does not retain wave state");
        f.main.cls = CLASS_PALADIN;
        check(!janalai::CollectorRecovering(&f.main), "paladin main tank still cannot take adds-collector recovery");
        f.bot.cls = CLASS_WARLOCK;
        check(!janalai::CollectorRecovering(&f.bot), "nonpaladin designated adds tank cannot borrow recovery");
    }
    {
        Fixture f;
        f.bot.mana = 5000;
        f.s.power = 50;
        potionAllowed = false;
        check(!UseManaPotion(&f.mem, f.s) && count("native-potion:22832") == 1,
              "actual mana helper reports native item/CD refusal as failure");
        potionAllowed = true;
        check(!UseManaPotion(&f.mem, f.s) && count("native-potion:22832") == 1 && f.bot.mana == 5000,
              "retry cooldown cannot report item success or mutate mana");
    }
    std::cout << checks << " Janalai loose/recovery production checks, " << failures
              << " failures; world/native/area facts are fixtures, not live encounter results\n";
    return failures ? 1 : 0;
}
