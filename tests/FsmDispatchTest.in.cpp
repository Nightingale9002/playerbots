// The three marked regions are replaced verbatim from the current production source.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <string>
#include <vector>
using int32 = std::int32_t;
using uint32 = uint32_t;
using uint64 = uint64_t;
enum CurrentSpellTypes { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL, CURRENT_AUTOREPEAT_SPELL };
enum { SPELL_STATE_CASTING = 1, REACT_ACTIVITY = 1, NPC_JANALAI = 23578 };
enum class MovementOwner { Native, Ordinary, Stay, Combat, Reaction };
enum { CLASS_SHAMAN = 7 };
enum class Spec { Unknown, Known };
namespace ai { namespace encounterposition { struct Result { bool ownsPosition = false, consumesTick = false, allowsSupport = false; }; } }
namespace ai::updateperf {
enum class Stage {Encounter,Mechanics,Survival,Decision,Fsm,Tail};
struct Scope {static void Mark(Stage) {}};
}
enum class BotState { BOT_STATE_NON_COMBAT, BOT_STATE_COMBAT, BOT_STATE_DEAD };
enum class DecisionMode { Fsm };
struct Guid { bool empty = true; bool IsEmpty() const { return empty; } };
struct BotMem {
    bool priorityControlsChecked = false, priorityProtectionChecked = false, mechanicPositionChecked = false;
    bool aoeLayerChecked = false;
    ai::encounterposition::Result mechanicPosition;
    Spec spec = Spec::Unknown;
    time_t specCheckedAt = 0;
    bool positionSlotAttempted = false, positionSlotOwned = false, positionSlotConsumed = false;
    bool castThisTick = false, holdThisTick = false, openingHoldThisTick = false, decisionThisTick = false;
    char const* holdIntent = nullptr;
    char const* holdLoggedIntent = nullptr;
    uint32 holdLoggedAt = 0;
    bool emergencyVanished = false;
    uint32 emergencyFeignSpell = 0, lastOwnDiag = 0;
    bool insideFsm = false;
    uint32 perfLastCallMs = 0, perfGapMax = 0, perfGapCount = 0, perfMaxUs = 0;
    uint32 perfDecisions = 0, perfLogAt = 0, perfScans = 0;
    uint64 perfGapSum = 0, perfSumUs = 0;
    int mode = 0;
    Guid emergencyBlindTarget;
} memory;
BotMem* Mem(uint32) { return &memory; }
std::vector<std::string> events;
void note(char const* value) { events.emplace_back(value); }
int count(char const* value) { return int(std::count(events.begin(), events.end(), value)); }
int index(char const* value) {
    auto const it = std::find(events.begin(), events.end(), value);
    return it == events.end() ? -1 : int(it - events.begin());
}
namespace env {
    bool directPull = false, wolf = false, healCancel = false, recovery = false, reflection = false;
    bool shadowChannelCancel = false;
    bool kargathProtection = false, emergencyProtection = false, urgent = false, instant = false;
    bool survival = false, survivalHold = false, control = false, interrupt = false, escape = false;
    bool maintenance = false, pullback = false, pickup = false, janalai = false, combatFollow = false;
    bool reaction = false, enterArena = false, allow = true, allowReaction = true;
    bool autonomousReaction = false, finishOwned = false;
    bool bossAction = false, bossEventGate = true, playerPull = false, collector = false, rescue = false;
    bool collectorWaiting = false, nightbanePickup = false;
    bool protection = false, fearProtection = false, groundingProtection = false, bossInside = false;
    bool bossMovement = false;
    bool malacrassActive = false, assignedControl = false, malacrassDefense = false, delrissaControl = false;
    ai::encounterposition::Result mechanic;
    bool prepared = true, preparationCast = false, autoAttack = false, recoverBoss = false;
    bool kargath = false, akilzon = false, handled = false, partyCombat = false;
    bool cleanAtFirstFast = false, holdAtTick = false, castAtTick = false, lastYieldMinimal = false;
    bool sharedMap = false, skipEngine = false, globalCooldown = false;
    uint32 tickTime = 100;
}
struct WorldTimer {
    static uint32 getMSTime() { return env::tickTime; }
    static uint32 getMSTimeDiff(uint32 from, uint32 to) { return to - from; }
};
struct World { uint32 GetAverageDiff() const { return 20; } } sWorld;
struct Config { uint32 reactDelay = 50; bool simMode = false;
    template<class... T> void logEvent(T...){}}
    sPlayerbotAIConfig;
struct Log { template<class... Args> void outError(char const*, Args...) {} } sLog;
std::atomic<uint32> s_lastCombatMs{0};
struct Map { bool IsDungeon() const { return true; } } dungeon;
struct SpellEntry {} spellEntry;
struct Spell {
    struct Targets { uint32 getUnitTargetGuid() const { return 99; } } m_targets;
    SpellEntry const* m_spellInfo = &spellEntry;
    int state = SPELL_STATE_CASTING;
    uint32 time = 0;
    int getState() const { return state; }
    uint32 GetCastedTime() const { return time; }
};
struct Unit { char const* GetName() const { return "target"; } } enemy;
struct MotionMaster {
    MovementOwner m_requestedOwner = MovementOwner::Combat;
@MOVEMENT_SCOPE@
    void HoldBotPosition(MovementOwner) { note("stay"); }
} motion;
struct Player : Unit {
    bool world = true, alive = true, combat = false, teleport = false, taxi = false;
    uint32 map = 1;
    int playerClass = 1;
    int getClass() const { return playerClass; }
    Unit* victim = nullptr;
    Spell* spells[3] = {};
    bool IsInWorld() const { return world; }
    bool IsAlive() const { return alive; }
    bool IsInCombat() const { return combat; }
    bool IsBeingTeleported() const { return teleport; }
    bool IsTaxiFlying() const { return taxi; }
    uint32 GetMapId() const { return map; }
    uint32 GetGUIDLow() const { return 1; }
    Map* GetMap() const { return &dungeon; }
    Unit* GetVictim() const { return victim; }
    MotionMaster* GetMotionMaster() const { return &motion; }
    Spell* GetCurrentSpell(CurrentSpellTypes type) const { return spells[type]; }
    void InterruptSpell(CurrentSpellTypes type, bool) { note("reflect-interrupt"); spells[type] = nullptr; }
};
struct Creature : Unit { int GetEntry() const { return NPC_JANALAI; } } boss;
struct instance_zulaman {} instance;
struct ReactionEngine {
    bool PrepareBossPriority(uint32 elapsed) { note("event-clock"); return env::bossEventGate; }
    bool CancelReaction(char const*) { return false; }
} reactionEngine;
struct PlayerbotAI {
    ReactionEngine* reactionEngine = &::reactionEngine;
    Player bot;
    bool inCombat = false, stay = false, following = false, realMaster = false;
    int meleeEscapeMovement = 0;
    uint32 delay = 0;
    BotState state = BotState::BOT_STATE_NON_COMBAT;
    Player* GetBot() { return &bot; }
    bool HasStrategy(char const*, BotState) const { return stay; }
    BotState GetState() const { return state; }
    void ResetAIInternalUpdateDelay() { note("reset-delay"); delay = 0; }
    void SetAIInternalUpdateDelay(uint32 value) { note("cast-sleep"); delay = value; }
    bool CanUpdateAIInternal() const { note("sleep-check"); return delay == 0; }
    bool IsFollowingPlayerPull() const { return following; }
    void UpdatePlayerPullFollow() { note("follow-pull"); }
    Unit* GetUnit(uint32) const { return &enemy; }
    void ObservePacketEvents() { note("packet-events"); }
    bool UpdateCombatFollow() { note("combat-follow"); return env::combatFollow; }
    void UpdateFaceTarget(uint32, bool) { note("face"); }
    bool AllowActivity(int kind = 0) const { return kind == REACT_ACTIVITY ? env::allowReaction : env::allow; }
    bool UpdateAIReaction(uint32 elapsed, bool, bool) { note("reaction"); if (elapsed) note("double-event-clock"); return env::reaction; }
    bool PrepareDecision(uint32, bool) {
        note("prepare");
        if (env::preparationCast) memory.castThisTick = true;
        return env::prepared;
    }
    bool TryAutoAttack() { note("autoattack"); return env::autoAttack; }
    void DoNextAction(bool) {
        note("services");
        note(state == BotState::BOT_STATE_COMBAT ? "COMBAT-engine" :
             state == BotState::BOT_STATE_DEAD ? "DEAD-engine" : "NON_COMBAT-engine");
    }
    void FinishDecision(bool fsmOwned) { note("finish"); env::finishOwned = fsmOwned; }
    void LogKillEvents() { note("kills"); }
    bool HasRealPlayerMaster() const { return realMaster; }
    void YieldAIInternalThread(bool minimal) { note("yield"); env::lastYieldMinimal = minimal; }
};
bool BotSpellReflectionRisk(Player*, Unit*, SpellEntry const*) { return env::reflection; }
bool PartyInCombat(Player*, bool) { note("party-check"); return env::partyCombat; }
namespace ai::combatmovement {struct State {uint32 bossCarryUntil=0;};State& StateOf(Player*){static State s;return s;}}
namespace ai::targetadmission {bool MaintainingControlCast(Player*){return false;}}
namespace ai::magtheridon {bool Tick(PlayerbotAI*){return false;}}
namespace ai {
namespace encountergroup {void Update(Player*){}}
namespace gruul {bool Tick(PlayerbotAI*){return false;}bool WaitAtClosedGate(PlayerbotAI*){return false;}}
namespace bossstrategy { void Update(PlayerbotAI*) { note("bossstrategy"); } }
bool TickCombatPlayerPullback(PlayerbotAI*) {
    note("direct-pull");
    env::cleanAtFirstFast = !memory.positionSlotAttempted && !memory.positionSlotOwned
        && !memory.positionSlotConsumed && !memory.castThisTick && !memory.holdThisTick
        && !memory.openingHoldThisTick && !memory.holdIntent && !memory.decisionThisTick && !memory.aoeLayerChecked;
    if (env::directPull) memory.holdThisTick = true;
    return env::directPull;
}
namespace bigbadwolfkite { bool Tick(PlayerbotAI*) { note("wolf"); return env::wolf; } }
namespace kargath {
void ReleaseBladeDanceChase(PlayerbotAI*) { note("blade-release"); }
bool TryBladeDanceProtection(PlayerbotAI*) { note("blade-protect"); return env::kargathProtection; }
bool Active(Player*) { return env::kargath; }
}
namespace shareddamage {
struct Choice {};
bool EnabledMap(uint32) { return env::sharedMap; }
bool Maintain(Player*, Choice&) { note("shared"); return false; }
}
namespace encounterposition {
void UpdateExplosionSlots(PlayerbotAI*) { note("explosion-slots"); }
bool TryEmergencyProtection(PlayerbotAI*) { note("emergency-protection"); return env::emergencyProtection; }
namespace mechanics {
void EnsureProviders() { note("providers"); }
struct Fight { Creature* boss; };
Fight FindZulAmanFight(Player*) { return {env::janalai ? &::boss : nullptr}; }
}
}
namespace meleeescape { bool Tick(PlayerbotAI*, int&) { note("escape"); return env::escape; } }
namespace pullback {void HoldDpsPosition(PlayerbotAI*){} bool Tick(PlayerbotAI*) { note("pullback"); return env::pullback; } }
namespace janalai {
bool CollectorRecovering(Player*) { return env::collector; }
bool CollectorAwaitingHatchlings(Player*) { return env::collectorWaiting; }
bool IsHatcher(Unit*) { return false; }
instance_zulaman* ActiveInstance(Player*) { return env::janalai ? &instance : nullptr; }
int Hatchlings(Player*) { return 0; }
bool TryPickup(PlayerbotAI*, instance_zulaman*, int) { note("pickup"); return env::pickup; }
}
namespace bossarena { void Tick(PlayerbotAI*) { note("bossarena"); } }
namespace nightbane { Creature* CollectorRecoveryBoss(Player*) { return nullptr; } }
namespace akilzon {
void GauntletBeginFrame(Player*){}
Creature* ActiveBoss(Player*) { return env::akilzon ? &boss : nullptr; }
bool RecoverBoss(PlayerbotAI*, Creature*) { note("recover-boss"); return env::recoverBoss; }
}
namespace combatcooldowns {void BeginFrame(PlayerbotAI*){}}
namespace dpsfsm {
bool TickGauntletTravel(PlayerbotAI*){return false;}
void Update(PlayerbotAI*, uint32, bool);
void ResetJanalaiAoeEntries(Player*, BotMem*) {}
bool JanalaiHatcherDuty(Player*) { return false; }
bool TickEncounterAddPriority(PlayerbotAI*) { return false; }
bool TickTankMovingInstants(PlayerbotAI*) {
    note("tank-instants"); if (env::instant) memory.castThisTick = true; return env::instant;
}
bool TickControl(PlayerbotAI*) {
    note("control"); if (env::control) memory.castThisTick = true; return env::control;
}
bool TickTankGather(PlayerbotAI*) { return false; }
bool CheckHealCast(PlayerbotAI*) { note("check-heal"); return env::healCancel; }
bool CheckChannelCast(PlayerbotAI*) { note("check-shadow-channel"); return env::shadowChannelCancel; }
bool NeedsNonCombatRecovery(PlayerbotAI*) { return env::recovery; }
bool TickUrgentPosition(PlayerbotAI*) {
    note("urgent"); if (env::urgent) memory.holdThisTick = true; return env::urgent;
}
bool TickEmergencyInstants(PlayerbotAI*) {
    note("instants"); if (env::instant) memory.castThisTick = true; return env::instant;
}
bool TickSurvival(PlayerbotAI*) {
    note("survival");
    if (env::survivalHold) memory.holdThisTick = true;
    if (env::survival) memory.castThisTick = true;
    return env::survival;
}
bool TickInterrupt(PlayerbotAI*) {
    note("interrupt"); if (env::interrupt) memory.castThisTick = true; return env::interrupt;
}
bool TickAutonomousReactions(PlayerbotAI*) {
    note("autonomous-reaction"); if (env::autonomousReaction) memory.castThisTick = true; return env::autonomousReaction;
}
bool OwnsMaintenance(PlayerbotAI*) { return env::maintenance; }
bool EnterKargathArena(PlayerbotAI*) { note("enter-arena"); return env::enterArena; }
void UpdateKargathTankPosition(PlayerbotAI*) { note("tank-position"); }
void NoteEngineRun(uint32) { note("engine-counter"); }
bool DidCastThisTick(uint32) { return memory.castThisTick; }
bool SkipEngine(uint32) { return env::skipEngine; }
void NoteOwnCastTick(PlayerbotAI*, BotMem*, bool, bool, bool) { note("own-telemetry"); }
DecisionMode ResolveMode(BotMem*, bool&) { return DecisionMode::Fsm; }
enum class PositionPhase { Mechanic };
struct Snapshot { Player* bot; Unit* target; };
Spec DetectSpec(PlayerbotAI*) { return Spec::Known; }
bool PlayerPullMovement(PlayerbotAI*) { return env::playerPull; }
bool HasPendingEmergencyHeal(PlayerbotAI*) { return env::rescue; }
// The selector/admission behavior is exercised by BossManaPotionTest.
bool UseBossManaPotion(PlayerbotAI*, BotMem*, Player*) { return false; }
bool TickNightbaneSupport(PlayerbotAI*, BotMem*, Player*) { return false; }
bool TickNightbaneTankPickup(PlayerbotAI*, BotMem* mem, Player*) {
    if (!env::nightbanePickup) return false;
    note("nightbane-pickup"); mem->holdThisTick = true; return true;
}
bool TickEmergencySkills(PlayerbotAI*, BotMem*, Player*) { note("priority-protection"); return env::protection; }
bool ShTickFearProtection(PlayerbotAI*, BotMem*, Snapshot&, uint32) { note("fear-protection"); return env::fearProtection; }
bool ShTickGroundingProtection(PlayerbotAI*, BotMem*, Snapshot&, uint32) { note("grounding-protection"); return env::groundingProtection; }
encounterposition::Result TickPosition(PlayerbotAI*, BotMem*, PositionPhase, bool) { note("mechanic-position"); return env::mechanic; }
namespace malacrass {
struct Plan { bool active; int controls = 0; };
Plan Current(Player*) { return {env::malacrassActive}; }
}
bool TryMalacrassDefense(PlayerbotAI*, BotMem*) { note("boss-defense"); return env::malacrassDefense; }
bool TryAssignedControls(PlayerbotAI*, BotMem*, int, bool) { note("assigned-control"); return env::assignedControl; }
bool TryDelrissaControls(PlayerbotAI*, BotMem*) { note("delrissa-control"); return env::delrissaControl; }
bool TickBossStrategyActions(PlayerbotAI*) { note("boss-action"); env::bossInside = memory.insideFsm; env::bossMovement = motion.m_requestedOwner == MovementOwner::Reaction; return env::bossAction; }
@BOSS@
@BEGIN_FRAME@
// TickInner is an explicit outcome double; the complete production Tick wrapper below is real.
bool TickInner(PlayerbotAI* ai) {
    note("tick");
    env::holdAtTick = memory.holdThisTick;
    env::castAtTick = memory.castThisTick;
    return env::globalCooldown ? false : env::handled;
}
@TICK@
}
}
@UPDATE@

int checks = 0, failures = 0;
std::string scenario;
void check(bool value, char const* message) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL " << scenario << ": " << message << '\n'; }
}
void reset(PlayerbotAI& ai, char const* title) {
    ai = PlayerbotAI{};
    memory = BotMem{};
    events.clear(); scenario = title;
    env::directPull = env::wolf = env::healCancel = env::recovery = env::reflection = false;
    env::shadowChannelCancel = false;
    env::kargathProtection = env::emergencyProtection = env::urgent = env::instant = false;
    env::survival = env::survivalHold = env::control = env::interrupt = env::escape = false;
    env::maintenance = env::pullback = env::pickup = env::janalai = env::combatFollow = false;
    env::reaction = env::enterArena = env::preparationCast = env::autoAttack = false;
    env::autonomousReaction = env::finishOwned = false;
    env::bossAction = env::playerPull = env::collector = env::rescue = false;
    env::collectorWaiting = env::nightbanePickup = false;
    env::protection = env::fearProtection = env::groundingProtection = env::bossInside = false;
    env::bossEventGate = true; env::mechanic = {}; env::bossMovement = false;
    env::malacrassActive = env::assignedControl = env::malacrassDefense = env::delrissaControl = false;
    env::recoverBoss = env::kargath = env::akilzon = env::handled = env::partyCombat = false;
    env::cleanAtFirstFast = env::holdAtTick = env::castAtTick = env::lastYieldMinimal = false;
    env::sharedMap = env::skipEngine = env::globalCooldown = false;
    env::allow = env::allowReaction = env::prepared = true;
}
void update(PlayerbotAI& ai, bool minimal = false) { ai::dpsfsm::Update(&ai, 50, minimal); }
void noNormalDecision() { check(!count("prepare") && !count("tick") && !count("services"), "fast owner stops normal decision"); }
void noCombatEngine() { check(!count("COMBAT-engine"), "COMBAT Engine does not run"); }
int main() {
    PlayerbotAI ai;
    reset(ai, "sleeping survival"); ai.delay = 5000; env::survival = true;
    memory.positionSlotAttempted = memory.positionSlotOwned = memory.positionSlotConsumed = true;
    memory.castThisTick = memory.holdThisTick = memory.openingHoldThisTick = memory.decisionThisTick = true;
    memory.aoeLayerChecked = true;
    memory.holdIntent = "stale-test-hold";
    update(ai);
    check(env::cleanAtFirstFast, "BeginFrame clears prior receipts before first fast executor");
    check(count("survival") == 1 && !count("sleep-check"), "survival succeeds before sleep gate");
    check(memory.castThisTick && ai.delay == 0, "successful survival cast receipt survives return"); noNormalDecision();

    reset(ai, "sleeping no success"); ai.delay = 5000; update(ai);
    check(count("survival") == 1 && index("survival") < index("sleep-check"), "survival attempted before sleeping");
    check(count("control") == 1 && index("survival") < index("control") && index("control") < index("interrupt"),
        "control gets its opportunity before interrupt and damage");
    check(count("interrupt") == 1 && index("interrupt") < index("sleep-check"), "interrupt readiness attempted before sleeping");
    check(ai.delay == 5000, "unsuccessful fast executors do not cancel sleep"); noNormalDecision();

    reset(ai, "sleeping Shadow channel deadline"); ai.delay = 5000; env::shadowChannelCancel = true;
    Spell shadowChannel; shadowChannel.time = 3000;
    ai.bot.spells[CURRENT_CHANNELED_SPELL] = &shadowChannel; update(ai);
    check(count("check-shadow-channel") == 1 && index("check-heal") < index("check-shadow-channel"),
          "Shadow deadline observer runs after heal observer despite an outstanding cast wait");
    check(ai.delay == 0 && count("reset-delay") == 1,
          "successful Shadow channel cancellation clears the existing internal cast wait");
    check(!count("sleep-check") && !count("survival") && !count("reaction"),
          "Shadow cancellation owns the update before sleep and later ordinary executors"); noNormalDecision();

    reset(ai, "sleeping Shadow channel retained"); ai.delay = 5000;
    ai.bot.spells[CURRENT_CHANNELED_SPELL] = &shadowChannel; update(ai);
    check(count("check-shadow-channel") == 1 && index("check-shadow-channel") < index("sleep-check"),
          "a retained Shadow channel is still observed before the internal sleep gate");
    check(ai.delay == 5000 && !count("reset-delay") && count("sleep-check") == 1,
          "a declined Shadow cancellation retains the old internal cast wait");
    check(ai.bot.spells[CURRENT_CHANNELED_SPELL] == &shadowChannel,
          "a declined Shadow observer leaves the active channel unchanged"); noNormalDecision();

    reset(ai, "Janalai survival precedes urgent"); ai.bot.map = 568; env::janalai = env::survival = true; update(ai);
    check(count("survival") == 1 && !count("urgent") && !count("pickup"), "Janalai survival success owns turn before standing slot and pickup"); noNormalDecision();
    reset(ai, "Janalai survival once"); ai.bot.map = 568; env::janalai = true; update(ai);
    check(count("survival") == 1 && index("survival") < index("urgent"), "Janalai unsuccessful survival is not repeated after urgent");

    reset(ai, "urgent with instant success"); ai.bot.map = 568; ai.delay = 5000; env::urgent = env::instant = true; update(ai);
    check(count("urgent") == 1 && count("instants") == 1, "urgent owner gets one instant attempt");
    check(memory.holdThisTick && memory.castThisTick && ai.delay == 0, "urgent hold and successful instant receipt survive return");
    check(!count("survival") && !count("reaction"), "urgent owner stops later ordinary processing"); noNormalDecision();
    reset(ai, "urgent with instant rejected"); ai.bot.map = 568; ai.delay = 5000; env::urgent = true; update(ai);
    check(memory.holdThisTick && !memory.castThisTick && ai.delay == 5000, "failed instant does not claim a cast or reset sleep"); noNormalDecision();

    reset(ai, "interrupt successful cast"); ai.delay = 5000; env::interrupt = true; update(ai);
    check(memory.castThisTick && ai.delay == 0 && count("interrupt") == 1, "successful interrupt owns update before sleep"); noNormalDecision();
    reset(ai, "control before interrupt"); ai.delay = 5000; env::control = env::interrupt = true; update(ai);
    check(memory.castThisTick && ai.delay == 0 && count("control") == 1 && !count("interrupt"),
        "successful control leaves this update to its cast"); noNormalDecision();
    reset(ai, "escape instant successful cast"); env::escape = env::instant = true; update(ai);
    check(count("instants") == 1 && memory.castThisTick, "escape performs successful instant before return"); noNormalDecision();

    reset(ai, "reaction active"); env::reaction = true; update(ai);
    check(count("survival") == 1 && index("survival") < index("reaction"), "survival precedes reaction");
    check(!count("sleep-check"), "active reaction short circuits normal throttle"); noNormalDecision();
    reset(ai, "autonomous reaction successful cast"); ai.delay = 5000; env::autonomousReaction = true; update(ai);
    check(memory.castThisTick && ai.delay == 0 && index("bossstrategy") < index("autonomous-reaction"), "autonomous reaction uses refreshed strategy and retains successful cast");
    check(!count("reaction") && !count("sleep-check"), "autonomous reaction owner short circuits reaction and normal sleep"); noNormalDecision();
    reset(ai, "cast-time sleep"); Spell cast; cast.time = 1000; ai.bot.spells[0] = &cast; update(ai);
    check(ai.delay == 1070 && count("cast-sleep") == 1, "cast sleep includes remaining cast time and configured timing");
    check(index("survival") < index("cast-sleep"), "survival precedes cast-time sleep"); noNormalDecision();

    reset(ai, "ordinary noncombat false"); update(ai);
    check(count("tick") == 1 && count("services") == 1 && count("NON_COMBAT-engine") == 1, "false noncombat decision selects noncombat services once");
    check(count("finish") == 1 && count("kills") == 1 && count("yield") == 1, "normal noncombat decision finishes and yields"); noCombatEngine();
    check(!env::finishOwned, "false Tick passes non-FSM ownership to shared maintenance");
    reset(ai, "handled Tick true"); env::handled = true; update(ai);
    check(count("tick") == 1 && !count("services"), "handled decision blocks services"); noCombatEngine();
    check(env::finishOwned, "true Tick passes FSM ownership to shared maintenance");
    reset(ai, "GCD combat with no victim"); ai.bot.combat = ai.inCombat = true; ai.state = BotState::BOT_STATE_COMBAT;
    env::globalCooldown = true; env::handled = false; update(ai);
    check(count("tick") == 1 && !count("services"), "unhandled combat/GCD outcome retains ownership without a victim"); noCombatEngine();
    reset(ai, "victim without combat flag"); ai.bot.victim = &enemy; ai.state = BotState::BOT_STATE_COMBAT; update(ai);
    check(count("tick") == 1 && !count("services"), "victim keeps FSM ownership"); noCombatEngine();
    reset(ai, "party combat without own victim"); env::partyCombat = true; ai.state = BotState::BOT_STATE_COMBAT; update(ai);
    check(!ai.bot.combat && !ai.bot.victim && count("tick") == 1 && !count("services"), "party combat without personal victim retains FSM ownership"); noCombatEngine();
    reset(ai, "party combat discovery before own state"); env::partyCombat = true; update(ai);
    check(count("party-check") == 1 && !count("services"), "party combat discovery blocks fallback before AI state changes"); noCombatEngine();
    reset(ai, "combat AI state gap"); ai.state = BotState::BOT_STATE_COMBAT; update(ai);
    check(count("tick") == 1 && !count("services"), "combat state gap does not reopen COMBAT Engine"); noCombatEngine();
    reset(ai, "dead but state still combat"); ai.bot.alive = false; ai.state = BotState::BOT_STATE_COMBAT; update(ai);
    check(count("tick") == 1 && !count("services") && !env::finishOwned, "ineligible dead combat state does not execute legacy services"); noCombatEngine();
    reset(ai, "out of world but state still combat"); ai.bot.world = false; ai.state = BotState::BOT_STATE_COMBAT; update(ai);
    check(count("tick") == 1 && !count("services"), "ineligible out-of-world combat state does not execute legacy services"); noCombatEngine();
    reset(ai, "dead state services"); ai.bot.alive = false; ai.state = BotState::BOT_STATE_DEAD; update(ai);
    check(count("services") == 1 && count("DEAD-engine") == 1 && !count("COMBAT-engine"), "false Tick in DEAD state retains death services");
    reset(ai, "noncombat state services while dead"); ai.bot.alive = false; update(ai);
    check(count("services") == 1 && count("NON_COMBAT-engine") == 1 && !count("COMBAT-engine"), "false Tick in noncombat state retains ordinary services");

    reset(ai, "receipts preserved into normal Tick"); ai.bot.combat = true;
    env::survivalHold = env::preparationCast = true; update(ai);
    check(env::cleanAtFirstFast, "BeginFrame precedes survival receipt");
    check(env::holdAtTick && env::castAtTick && memory.holdThisTick && memory.castThisTick, "later Tick does not reset fast hold or preparation cast receipt");
    check(index("survival") < index("prepare") && index("prepare") < index("tick"), "fast receipt precedes preparation and Tick"); noCombatEngine();
    env::survivalHold = env::preparationCast = false; events.clear(); update(ai);
    check(env::cleanAtFirstFast && !env::holdAtTick && !env::castAtTick, "next frame resets old receipts exactly before fast processing");

    reset(ai, "direct pull owner"); env::directPull = env::instant = true; update(ai);
    check(count("tank-instants") == 1 && !count("survival") && memory.holdThisTick && memory.castThisTick, "direct pull starts fast ownership and moving instant before other work"); noNormalDecision();
    reset(ai, "prepare ends normal update"); env::prepared = false; update(ai);
    check(count("prepare") == 1 && !count("tick") && !count("services") && count("yield") == 1, "prepare early return does not execute a second decision");
    reset(ai, "autoattack target change"); env::autoAttack = true; update(ai);
    check(index("prepare") < index("autoattack") && !count("tick"), "successful autoattack target change stops further normal action");

    reset(ai, "Boss before ordinary work and sleep"); ai.bot.combat = true; ai.delay = 5000;
    env::bossAction = env::autonomousReaction = env::reaction = true; update(ai);
    check(count("boss-action") == 1 && !count("autonomous-reaction") && !count("reaction"), "Boss owns before ordinary reactions");
    check(!count("combat-follow") && !count("face") && !count("sleep-check"), "Boss owns before ordinary movement and sleep");
    check(ai.delay == 0 && memory.holdThisTick && env::bossInside && !memory.insideFsm, "Boss receipt and FSM origin preserved");
    check(env::bossMovement && motion.m_requestedOwner == MovementOwner::Combat, "Boss reach uses reaction priority and restores the movement scope");
    check(!count("survival") && index("priority-protection") < index("boss-action"), "Boss dispatch precedes common survival and retains its support gate");
    check(index("bossstrategy") < index("boss-action") && count("event-clock") == 1, "Boss rules refreshed and timers advanced once"); noNormalDecision();
    reset(ai, "Boss rejected fallback"); ai.bot.combat = true; env::autonomousReaction = true; update(ai);
    check(count("boss-action") == 1 && count("autonomous-reaction") == 1, "rejected Boss continues ordinary decision");
    reset(ai, "Boss bypasses cast sleep"); ai.bot.combat = true; Spell bossCast; bossCast.time = 1000;
    ai.bot.spells[0] = &bossCast; env::bossAction = true; update(ai);
    check(count("boss-action") == 1 && !count("cast-sleep"), "Boss evaluated before native cast-time sleep");
    reset(ai, "Boss respects events"); ai.bot.combat = true; env::bossAction = true; env::bossEventGate = false; update(ai);
    check(!count("boss-action") && count("reaction") == 1 && !count("double-event-clock"), "event facility retains ownership and elapsed is not doubled");
    for (int gate = 0; gate != 4; ++gate) {
        reset(ai, "Boss exclusive gates"); ai.bot.combat = true; env::bossAction = true;
        env::playerPull = gate == 0; env::collectorWaiting = gate == 1; env::rescue = gate == 2;
        if (gate == 3) env::mechanic.ownsPosition = true;
        update(ai); check(!count("boss-action"), "manual pull, waiting collector, rescue and exclusive mechanic block Boss");
    }
    reset(ai, "recovering collector permits support"); ai.bot.combat = true;
    env::bossAction = env::collector = true; update(ai);
    check(count("boss-action") == 1, "recovering collector does not suppress Boss support outside the hatchling wait");
    reset(ai, "Boss mechanic moving hold"); ai.bot.combat = true; env::bossAction = true; env::mechanic.consumesTick = true; update(ai);
    check(!count("boss-action") && memory.holdThisTick && !count("autonomous-reaction"), "mechanic movement consumes once before Boss");
    reset(ai, "Boss mechanic before common rescue"); ai.bot.combat = true; ai.bot.map = 568;
    env::mechanic.consumesTick = true;
    env::survival = env::urgent = env::escape = env::protection = env::autonomousReaction = true;
    update(ai);
    check(memory.holdThisTick && count("mechanic-position") == 1, "exclusive Boss mechanic owns the frame");
    check(!count("survival") && !count("urgent") && !count("escape"), "common avoidance cannot preempt exclusive Boss movement");
    check(!count("priority-protection") && !count("autonomous-reaction"), "common protection and autonomous work cannot stop the Boss route");
    reset(ai, "Nightbane pickup during mechanic return"); ai.bot.combat = true;
    env::mechanic.consumesTick = env::nightbanePickup = env::bossAction = env::protection = true;
    update(ai);
    check(count("nightbane-pickup") == 1 && memory.holdThisTick, "landing pickup runs despite the tank return consuming the action frame");
    check(index("mechanic-position") < index("nightbane-pickup"), "pickup retains the already chosen mechanic route");
    check(!count("boss-action") && !count("priority-protection") && !count("autonomous-reaction"), "landing reservation prevents later cooldown spending and stop-moving actions");
    reset(ai, "manual return before Boss mechanic"); ai.bot.combat = true;
    env::directPull = true; env::mechanic.consumesTick = true; update(ai);
    check(count("direct-pull") == 1 && !count("mechanic-position"), "existing direct player return still owns before Boss movement");
    reset(ai, "Boss stationary mechanic support"); ai.bot.combat = true; env::bossAction = true;
    env::mechanic.ownsPosition = env::mechanic.allowsSupport = true; update(ai);
    check(count("boss-action") == 1 && !env::bossMovement, "mechanic support permits Boss spells while retaining movement ownership");
    reset(ai, "Boss before protection"); ai.bot.combat = true; env::bossAction = env::protection = true; update(ai);
    check(!count("boss-action") && count("priority-protection") == 1, "protection keeps priority over Boss");
    reset(ai, "Boss cache shared"); ai.bot.combat = true; update(ai);
    ai::dpsfsm::MechanicPosition(&ai, &memory, false); ai::dpsfsm::TickPriorityProtection(&ai, &memory, ai.GetBot());
    check(count("mechanic-position") == 1 && count("priority-protection") == 1, "late FSM reuses mechanic and emergency observations");
    update(ai); check(count("mechanic-position") == 2, "next frame reevaluates cached Boss gates");

    for (bool malacrass : {false, true}) {
        reset(ai, "assigned control before Boss buffs"); ai.bot.combat = true; env::bossAction = true;
        env::malacrassActive = env::assignedControl = malacrass; env::delrissaControl = !malacrass; update(ai);
        check(!count("boss-action") && !count("autonomous-reaction"), "due assigned control owns before common Boss buff");
    }
    reset(ai, "packet observation before Boss"); ai.bot.combat = true; env::bossAction = true; update(ai);
    check(count("packet-events") == 1 && index("packet-events") < index("event-clock"), "raw packet events observed before Boss eligibility");

    std::cout << "checks=" << checks << " failures=" << failures
              << "; complete production Update, BeginFrame and Tick; explicit World/AI/executor doubles\n";
    return failures ? 1 : 0;
}
