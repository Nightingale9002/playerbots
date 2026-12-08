#include <algorithm>
#include <cassert>
#include <cstdint>
#include <functional>
#include <iostream>
#include <iomanip>
#include <list>
#include <map>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <set>
#include <string>
#include <sstream>
#include <utility>
#include <vector>

using uint8 = uint8_t;
using uint32 = uint32_t;
constexpr unsigned MAX_EFFECT_INDEX = 3;
enum { SPELL_EFFECT_INTERRUPT_CAST = 1, SPELL_EFFECT_DISPEL, SPELL_EFFECT_DISPEL_MECHANIC,
    SPELL_EFFECT_STEAL_BENEFICIAL_BUFF, SPELL_EFFECT_APPLY_AURA, SPELL_AURA_MOD_STUN,
    SPELL_AURA_MOD_ROOT, SPELL_AURA_MOD_FEAR, SPELL_AURA_MOD_CONFUSE, SPELL_AURA_MOD_SILENCE,
    SPELL_AURA_MOD_PACIFY_SILENCE, SPELL_EFFECT_RESURRECT, SPELL_EFFECT_RESURRECT_NEW };
enum SpellCastResult { SPELL_CAST_OK, SPELL_FAILED_SPELL_IN_PROGRESS };
enum class BotState { BOT_STATE_COMBAT, BOT_STATE_NON_COMBAT };
// PRODUCTION_ENUMS
// PRODUCTION_SUPPORT_RULES
constexpr unsigned IN_MILLISECONDS = 1000;
enum class MovementOwner { Reaction };
struct MotionMaster { struct MovementScope { MovementScope(MotionMaster&, MovementOwner) {} }; };
struct SpellEntry { int Effect[3] = {}, EffectApplyAuraName[3] = {}; bool positive = false; };
bool IsPositiveSpell(SpellEntry const* spell) { return spell->positive; }
struct SpellStore {
    std::map<uint32, SpellEntry> entries;
    template<class T> T const* LookupEntry(uint32 id) const {
        auto found = entries.find(id); return found == entries.end() ? nullptr : &found->second;
    }
} sSpellTemplate;
struct Group { uint32 GetId() const { return 1; } };
struct Map { uint32 GetInstanceId() const { return 1; } };
struct Unit {
    bool friendly = false, interruptible = false;
    float hp = 100;
    std::set<int> auras;
    virtual ~Unit() = default;
    float GetHealthPercent() const { return hp; }
    bool HasAuraType(int aura) const { return auras.count(aura); }
    uint32 GetEntry() const { return 1; }
    uint32 GetMapId() const { return 1; }
};
struct Player : Unit {
    unsigned playerClass = 0;
    bool healer = false;
    unsigned getClass() const { return playerClass; }
    bool combat = true;
    bool IsInCombat() const { return combat; }
    bool world = true, alive = true, casting = false, collecting = false, taxi = false, teleport = false;
    unsigned interrupts = 0;
    Unit* victim = nullptr;
    Group group;
    Map map;
    MotionMaster motion;
    bool IsInWorld() const { return world; }
    bool IsAlive() const { return alive; }
    bool IsTaxiFlying() const { return taxi; }
    bool IsBeingTeleported() const { return teleport; }
    MotionMaster* GetMotionMaster() { return &motion; }
    bool IsNonMeleeSpellCasted(bool, bool, bool) const { return casting; }
    bool IsSpellReady(uint32) const { return true; }
    bool IsWithinLOSInMap(Unit*, bool) const { return true; }
    void InterruptNonMeleeSpells(bool) { casting = false; ++interrupts; }
    Unit* GetVictim() const { return victim; }
    char const* GetName() const { return "fixture"; }
    uint32 GetGUIDLow() const { return 1; }
    uint32 GetMapId() const { return 1; }
    Group* GetGroup() { return &group; }
    Map* GetMap() { return &map; }
};
struct ServerFacade {
    bool IsHostileTo(Player*, Unit* target) const { return target && !target->friendly; }
    bool IsFriendlyTo(Player*, Unit* target) const { return target && target->friendly; }
} sServerFacade;
struct Config { float criticalHealth = 20; uint32 iterationsPerTick = 100, reactDelay = 500; } sPlayerbotAIConfig;
struct Logger { template<class... T> void outError(char const*, T...) {} } sLog;
struct Event {
    bool active = false;
    std::string source;
    Event(bool active = false, std::string source = {}) : active(active), source(active ? std::move(source) : "") {}
    bool operator!() const { return source.empty(); }
    std::string const& getSource() const { return source; }
};
struct Action {
    std::string name;
    Unit* target = nullptr;
    bool support = false, useful = true, possible = true, result = true;
    bool before = true, allowed = true, overrideFalse = false, overrideTrue = false;
    bool reaction = false, interruptCast = true, interruptMove = true, usefulStunned = false;
    uint32 duration = 500;
    unsigned executed = 0;
    float relevance = 0;
    std::function<void()> callback;
    explicit Action(std::string name) : name(std::move(name)) {}
    virtual ~Action() = default;
    Unit* GetTarget() const { return target; }
    std::string const& getName() const { return name; }
    void setRelevance(float value) { relevance = value; }
    float getRelevance() const { return relevance; }
    bool isUseful() const { return useful; }
    bool isPossible() const { return possible; }
    bool isUsefulWhenStunned() const { return usefulStunned; }
    bool ShouldReactionInterruptCast() const { return interruptCast; }
    // PRODUCTION_INTERRUPT_TIMING
    bool ShouldReactionInterruptMovement() const { return interruptMove; }
    void SetReaction(bool value) { reaction = value; }
    uint32 GetDuration() const { return duration; }
    bool Execute(Event&) { ++executed; if (callback) callback(); return result; }
};
struct CastSpellAction : Action {
    using Action::Action;
    uint32 id = 1;
    uint32 GetSpellID() const { return id; }
};
struct CastCasterFormAction : CastSpellAction { using CastSpellAction::CastSpellAction; };
struct UseAction : Action {
    using Action::Action;
    // PRODUCTION_ITEM_INTERRUPT_TIMING
};
struct ReachTargetAction : Action { using Action::Action; };
struct MoveAwayFromHazard : Action { using Action::Action; };
struct AttackAction : Action {
    using Action::Action;
    static bool waiting;
    static bool WaitingForTankThreat(void*, Player*, Unit*, SpellEntry const* = nullptr) { return waiting; }
    static bool IsDamageArea(SpellEntry const*) { return false; }
};
bool AttackAction::waiting = false;
struct NextAction {
    std::string name;
    float relevance;
    std::string const& getName() const { return name; }
    float getRelevance() const { return relevance; }
    static NextAction** make(std::vector<std::string> const& names, float relevance = 100) {
        auto result = new NextAction*[names.size() + 1]{};
        for (size_t i = 0; i < names.size(); ++i) result[i] = new NextAction{names[i], relevance};
        return result;
    }
    static void destroy(NextAction** actions) {
        if (!actions) return;
        for (size_t i = 0; actions[i]; ++i) delete actions[i];
        delete[] actions;
    }
};
struct Trigger {
    virtual ~Trigger() = default;
    std::string name;
    time_t window = 7;
    bool external = false, active = true, armed = false;
    unsigned checked = 0, reset = 0;
    virtual bool IsExternalEvent() const { return external; }
    std::string const& getName() const { return name; }
    time_t getLastCheckTime() const { return window; }
    void restoreLastCheckTime(time_t before) { window = before; }
    bool IsAlreadyTriggered() const { return armed; }
    bool needCheck() { window = 20; return true; }
    Event Check() { ++checked; if (active || armed) { armed = true; return Event{true, name}; } return Event{}; }
    void Reset() { ++reset; armed = false; if (external) active = false; }
};
struct ChatCommandTrigger : Trigger {};
struct CombatStartTrigger : Trigger {};
struct CombatEndTrigger : Trigger {};
struct DeathTrigger : Trigger {};
struct ResurrectTrigger : Trigger {};
struct TriggerNode {
    std::string name, source;
    Trigger* trigger;
    NextAction** handlers;
    TriggerNode(std::string name, std::string source, Trigger* trigger, std::string action, float relevance)
        : name(std::move(name)), source(std::move(source)), trigger(trigger),
          handlers(NextAction::make({action}, relevance)) {}
    ~TriggerNode() { NextAction::destroy(handlers); }
    NextAction** peekHandlers() const { return handlers; }
    NextAction** getHandlers() const {
        std::vector<std::string> names;
        for (unsigned i = 0; handlers[i]; ++i) names.push_back(handlers[i]->name);
        return NextAction::make(names, handlers[0]->relevance);
    }
    std::string const& getStrategySource() const { return source; }
    std::string const& getName() const { return name; }
    Trigger* getTrigger() const { return trigger; }
    void setTrigger(Trigger* value) { trigger = value; }
};
struct ActionNode {
    std::string name;
    std::vector<std::string> prerequisites, alternatives;
    Action* action = nullptr;
    Action* getAction() const { return action; }
    void setAction(Action* value) { action = value; }
    std::string const& getName() const { return name; }
    NextAction** getPrerequisites() const { return NextAction::make(prerequisites); }
    NextAction** getAlternatives() const { return NextAction::make(alternatives); }
};
struct Multiplier { float value = 1; float GetValue(Action*) const { return value; } };
struct Context {
    unsigned updates = 0;
    mutable unsigned actionLookups = 0;
    void Update() { ++updates; }
    std::map<std::string, std::unique_ptr<Action>> actions;
    std::map<std::string, std::unique_ptr<Trigger>> triggers;
    Action* GetAction(std::string const& name) const {
        ++actionLookups;
        auto found = actions.find(name); return found == actions.end() ? nullptr : found->second.get();
    }
    Trigger* GetTrigger(std::string const& name) const {
        auto found = triggers.find(name); return found == triggers.end() ? nullptr : found->second.get();
    }
};
struct ActionBasket {
    ActionNode* node;
    float relevance;
    bool skip;
    Event event;
    ActionBasket(ActionNode* node, float relevance, bool skip, Event event)
        : node(node), relevance(relevance), skip(skip), event(std::move(event)) {}
    bool isSkipPrerequisites() const { return skip; }
    float getRelevance() const { return relevance; }
    Event const& getEvent() const { return event; }
};
struct Queue {
    std::vector<ActionBasket*> items;
    ~Queue() { for (auto* item : items) { delete item->node; delete item; } }
    void Push(ActionBasket* item) {
        for (auto* existing : items)
            if (existing->node->name == item->node->name && existing->event.source == item->event.source) {
                delete item->node; delete item; return;
            }
        items.push_back(item);
    }
    ActionBasket* Peek() {
        return items.empty() ? nullptr : *std::max_element(items.begin(), items.end(),
            [](auto* left, auto* right) { return left->relevance < right->relevance; });
    }
    ActionNode* Pop(ActionBasket* item) {
        ActionNode* node = item->node;
        items.erase(std::find(items.begin(), items.end(), item));
        delete item;
        return node;
    }
    unsigned Size() const { return items.size(); }
    void RemoveExpired() {}
};
struct Listeners {
    bool Before(Action* action, Event const&) const { return action->before; }
    bool AllowExecution(Action* action, Event const&) const { return action->allowed; }
    bool OverrideResult(Action* action, bool value, Event const&) const {
        return action->overrideTrue || (!action->overrideFalse && value);
    }
    void After(Action*, bool, Event const&) const {}
};
class PlayerbotAI;
struct Strategy { virtual ~Strategy() = default; };
struct WorldPacketHandlerStrategy : Strategy {};
struct ReadyCheckStrategy : Strategy {};
struct Engine {
    PlayerbotAI* ai = nullptr;
    Queue queue;
    Listeners actionExecutionListeners;
    std::map<std::string, Trigger*> unhandledExternalEvents;
    std::recursive_mutex strategiesMutex;
    std::list<TriggerNode*> triggers;
    std::list<Multiplier*> multipliers;
    Context* aiObjectContext = nullptr;
    bool testMode = false;
    float lastRelevance = 0;
    unsigned initialized = 0;
    std::map<std::string, ActionNode> definitions;
    std::map<std::string, std::unique_ptr<Strategy>> strategies;
    mutable unsigned strategyLookups = 0;
    virtual ~Engine() { for (auto* node : triggers) delete node; }
    bool IsRestrictedSupportAction(Action* action, float) const { return action->support; }
    bool IsMechanicCastAction(Action* action) const { return dynamic_cast<CastSpellAction*>(action); }
    Strategy* GetStrategy(std::string const& name) const {
        ++strategyLookups;
        auto found = strategies.find(name); return found == strategies.end() ? nullptr : found->second.get();
    }
    ActionNode* CreateActionNode(std::string const& name) {
        ++initialized;
        auto found = definitions.find(name);
        return found == definitions.end() ? new ActionNode{name, {}, {}} : new ActionNode(found->second);
    }
    virtual Action* InitializeAction(ActionNode* node) {
        Action* action = aiObjectContext->GetAction(node->name);
        if (action) action->SetReaction(false);
        return action;
    }
    bool MultiplyAndPush(NextAction** actions, float force, bool skip, Event const& event, char const*) {
        bool pushed = false;
        if (actions) for (unsigned i = 0; actions[i]; ++i) {
            float relevance = force > 0 ? force : actions[i]->relevance;
            if (relevance <= 0) continue;
            queue.Push(new ActionBasket(CreateActionNode(actions[i]->name), relevance, skip, event));
            pushed = true;
        }
        NextAction::destroy(actions);
        return pushed;
    }
    void PushAgain(ActionNode* node, float relevance, Event const& event) {
        queue.Push(new ActionBasket(node, relevance, true, event));
    }
    void ReleaseExternalEvent(std::string const& source) {
        auto found = unhandledExternalEvents.find(source);
        if (found != unhandledExternalEvents.end()) { found->second->Reset(); unhandledExternalEvents.erase(found); }
    }
    bool ListenAndExecute(Action* action, Event&, bool* real) {
        *real = false;
        if (!action->before || !action->allowed) return true;
        ++action->executed;
        if (action->callback) action->callback();
        *real = action->result;
        return action->overrideFalse ? false : action->result;
    }
};
struct Reaction {
    Event event;
    Action* action = nullptr;
    uint32 duration = 0;
    bool IsValid() const { return action != nullptr; }
    bool IsActive() const { return IsValid() && duration > 100; }
    void Reset() { action = nullptr; duration = 0; }
    bool Update(uint32);
    void SetAction(Action*);
    Action* GetAction() const { return action; }
    void SetEvent(Event const& value) { event = value; }
    Event& GetEvent() { return event; }
    uint32 GetDuration() const { return duration; }
    void SetDuration(uint32 value) { duration = value; }
};
struct ReactionEngine : Engine {
    Reaction incomingReaction, ongoingReaction;
    uint32 aiReactionUpdateDelay = 0;
    bool eventsObserved = false;
    bool IsReacting() const { return ongoingReaction.IsValid(); }
    bool HasIncomingReaction() const { return incomingReaction.IsValid(); }
    static bool IsEventTrigger(Trigger const*);
    bool FindReaction(bool);
    void ProcessEventTriggers();
    void ObserveEvents();
    void Advance(uint32);
    bool PrepareBossPriority(uint32);
    bool PrepareAutonomous();
    bool ExecuteAutonomous(Action*, Event&, bool*);
    bool CanPreemptMaintainedControl(Action*, float);
    bool StartReaction();
    void StopReaction();
    bool Update(uint32, bool, bool, bool&);
    bool ListenAndExecute(Action*, Event&);
    bool ListenAndExecute(Action*, Event&, bool*);
    Action* InitializeAction(ActionNode*) override;
    void SetReactionDuration(Action const*);
    bool CancelReaction(char const*);
    void Reset();
    bool CanUpdateAIReaction() const;
    Reaction const* GetReaction() const;
};
class PlayerbotAI {
public:
    static bool IsHeal(Player* bot) { return bot->healer; }
    Player bot;
    Engine* engines[1]{};
    ReactionEngine* reactionEngine = nullptr;
    BotState currentState = BotState::BOT_STATE_COMBAT;
    bool usefulHeal = false;
    unsigned commands = 0, stops = 0;
    bool tank = false;
    Player* GetBot() { return &bot; }
    bool IsTank(Player*) const { return tank; }
    bool IsInterruptableSpellCasting(Unit* target, std::string const&) const { return target->interruptible; }
    bool CanCastSpell(uint32, Unit*, int, bool, void*, bool, bool, bool, SpellCastResult*) const { return true; }
    void HandleCommands() { ++commands; }
    void InterruptSpell(bool, bool keepUsefulHeals) { if (!(keepUsefulHeals && usefulHeal)) bot.InterruptNonMeleeSpells(false); }
    void StopMoving() { ++stops; }
    void SetActionDuration(Action const* action) { reactionEngine->SetReactionDuration(action); }
    bool HasStrategy(char const*, BotState) const { return false; }
    Player* GetMaster() { return &bot; }
    void TellPlayerNoFacing(Player*, std::ostringstream const&) {}
};
void TraceReaction(PlayerbotAI*, Action*, Event const&, char const*, int) {}
namespace ai {
namespace targetadmission {
    bool maintaining = false;
    bool MaintainingControlCast(Player*) { return maintaining; }
}
namespace dpsfsm {
    bool emergency = false;
    Unit* curator = nullptr;
    Unit* CuratorFocusTarget(Player*) { return curator; }
    bool HasPendingEmergencyHeal(PlayerbotAI*) { return emergency; }
    bool CanStartDamageArea(Player*, SpellEntry const*, Unit*) { return true; }
    enum class StrategyActionPhase { Boss, Support, Autonomous };
    bool TickBossStrategyActions(PlayerbotAI*);
    bool TickStrategyActions(PlayerbotAI*);
    bool TickAutonomousReactions(PlayerbotAI*);
    namespace detail { bool TickRegisteredActions(PlayerbotAI*, StrategyActionPhase); }
}
namespace spread { std::map<std::pair<uint32, uint32>, int> Profiles() { return {}; } }
}
namespace encounteradds { bool policy = false; bool PolicyBoss(Player*) { return policy; } }
namespace janalai { bool CollectingHatchlings(Player* bot) { return bot->collecting; } }
namespace behavoraudit { enum class Kind { Target }; void Note(Player*, Kind, char const*, char const*, char const*) {} }
using namespace ai;

// PRODUCTION_REACTIONS

// PRODUCTION_FUNCTIONS

struct Fixture {
    Context context;
    Engine engine;
    ReactionEngine reactions;
    PlayerbotAI ai;
    Unit first, second;
    Fixture() {
        engine.aiObjectContext = &context;
        engine.ai = &ai;
        reactions.aiObjectContext = &context;
        reactions.ai = &ai;
        ai.engines[0] = &engine;
        ai.reactionEngine = &reactions;
        dpsfsm::emergency = false;
        dpsfsm::curator = nullptr;
        encounteradds::policy = false;
        AttackAction::waiting = false;
        targetadmission::maintaining = false;
        sSpellTemplate.entries.clear();
        sSpellTemplate.entries[1] = {};
    }
    template<class T = Action> T& action(std::string name, bool support = true) {
        auto owned = std::make_unique<T>(name);
        owned->support = support;
        owned->target = &first;
        T* result = owned.get();
        context.actions[name] = std::move(owned);
        return *result;
    }
    Trigger& rule(std::string name, std::string action, float relevance = 100,
                  std::string source = "ordinary") {
        auto owned = std::make_unique<Trigger>();
        owned->name = name;
        Trigger* result = owned.get();
        context.triggers[name] = std::move(owned);
        engine.triggers.push_back(new TriggerNode(name, source, result, action, relevance));
        return *result;
    }
    bool boss() { return dpsfsm::TickBossStrategyActions(&ai); }
    Trigger& fsmCondition(std::string name, std::string action) {
        Trigger& trigger = rule(std::move(name), std::move(action));
        delete engine.triggers.back(); engine.triggers.pop_back();
        return trigger;
    }
    bool support() { return dpsfsm::TickStrategyActions(&ai); }
    bool tick() { return boss() || support(); }
    template<class T = Trigger>
    T& reactionRule(std::string name, std::string action, float relevance = 100, bool combat = false,
                   std::string source = "reaction") {
        auto owned = std::make_unique<T>();
        owned->name = name;
        T* result = owned.get();
        context.triggers[name] = std::move(owned);
        (combat ? engine : static_cast<Engine&>(reactions)).triggers.push_back(
            new TriggerNode(name, source, result, action, relevance));
        return *result;
    }
    bool automatic() { return dpsfsm::TickAutonomousReactions(&ai); }
};

unsigned checks = 0;
void expectAt(bool condition, unsigned line) {
    ++checks;
    if (!condition) { std::cerr << "failed at fixture line " << line << '\n'; std::abort(); }
}
#define expect(condition) expectAt((condition), __LINE__)
int main() {
    // No Strategy registrations are needed for any FSM-owned dispel/rebirth.
    for (auto const& rule : dpsfsm::detail::SupportRules) {
        Fixture f; f.ai.bot.playerClass = rule.playerClass;
        auto& action = f.action<CastSpellAction>(rule.action);
        sSpellTemplate.entries[1].Effect[0] = rule.resurrection ? SPELL_EFFECT_RESURRECT : SPELL_EFFECT_DISPEL;
        auto& trigger = f.fsmCondition(rule.trigger, rule.action);
        expect(f.engine.triggers.empty()); expect(f.support());
        expect(action.executed == 1 && trigger.checked == 1 && trigger.reset == 1);
        expect(f.engine.lastRelevance == rule.relevance);
    }
    { Fixture f; f.ai.bot.playerClass = CLASS_MAGE;
      auto& action = f.action<CastSpellAction>("remove curse");
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_DISPEL;
      auto& trigger = f.fsmCondition("remove curse", "remove curse");
      f.ai.bot.healer = true; expect(!f.support()); expect(trigger.checked == 0);
      f.ai.bot.healer = false; dpsfsm::emergency = true;
      expect(!f.support()); expect(action.executed == 0 && trigger.checked == 0); }
    { Fixture f; f.ai.bot.playerClass = CLASS_DRUID; f.ai.bot.healer = true;
      auto& action = f.action<CastSpellAction>("rebirth");
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_RESURRECT;
      f.fsmCondition("rebirth", "rebirth");
      dpsfsm::emergency = true; expect(!f.support()); expect(action.executed == 0);
      dpsfsm::emergency = false; expect(f.support()); expect(action.executed == 1); }
    { Fixture f; f.ai.bot.playerClass = CLASS_MAGE;
      auto& curse = f.action<CastSpellAction>("remove curse");
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_DISPEL;
      f.fsmCondition("remove curse", "remove curse");
      auto& mechanic = f.action("mechanic", false);
      f.rule("mechanic", "mechanic", 1, "custom::boss_test");
      expect(f.tick()); expect(mechanic.executed == 1 && curse.executed == 0); }
    { Fixture f; f.ai.bot.playerClass = CLASS_MAGE;
      auto& action = f.action<CastSpellAction>("remove curse");
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_DISPEL;
      auto& trigger = f.fsmCondition("remove curse", "remove curse");
      action.overrideTrue = true; action.before = false;
      expect(!f.support()); expect(action.executed == 0 && trigger.reset == 0 && trigger.window == 7);
      action.before = true; action.overrideFalse = true;
      expect(f.support()); expect(action.executed == 1 && trigger.reset == 1); }
    for (int effect : {SPELL_EFFECT_INTERRUPT_CAST, SPELL_EFFECT_DISPEL, SPELL_EFFECT_RESURRECT,
                      SPELL_EFFECT_APPLY_AURA}) {
      Fixture f; auto& action = f.action<CastSpellAction>("legacy support");
      sSpellTemplate.entries[1].Effect[0] = effect;
      sSpellTemplate.entries[1].EffectApplyAuraName[0] = SPELL_AURA_MOD_STUN;
      auto& trigger = f.rule("legacy", "legacy support", 10000);
      expect(!f.support()); expect(action.executed == 0 && trigger.checked == 0); }
    { Fixture f; auto& action = f.action<CastSpellAction>("escape artist");
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_DISPEL_MECHANIC;
      auto& trigger = f.rule("rooted", "escape artist", 71);
      expect(f.support()); expect(action.executed == 1 && trigger.checked == 1); }
    { Fixture f; f.ai.bot.playerClass = CLASS_DRUID;
      auto& root = f.action<CastSpellAction>("rebirth"); root.possible = false;
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_RESURRECT;
      auto& form = f.action<CastCasterFormAction>("restoration caster form", false); form.id = 2;
      f.engine.definitions["rebirth"] = {"rebirth", {"restoration caster form"}, {}};
      f.fsmCondition("rebirth", "rebirth");
      expect(f.support()); expect(form.executed == 1 && root.executed == 0);
      f.ai.tank = true; expect(!f.support()); expect(form.executed == 1); }
    { Fixture f; f.ai.bot.playerClass = CLASS_PALADIN; f.ai.bot.collecting = true;
      auto& action = f.action<CastSpellAction>("cleanse magic"); f.first.friendly = true;
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_DISPEL;
      f.fsmCondition("cleanse cure magic", "cleanse magic");
      expect(!f.support()); expect(action.executed == 0); }
    for (int aura : std::vector<int>{0, SPELL_AURA_MOD_ROOT, SPELL_AURA_MOD_STUN, SPELL_AURA_MOD_FEAR,
                     SPELL_AURA_MOD_CONFUSE, SPELL_AURA_MOD_SILENCE}) {
      Fixture f; f.ai.bot.playerClass = CLASS_PALADIN; f.ai.bot.collecting = true;
      auto& action = f.action<CastSpellAction>("cleanse magic"); f.first.friendly = true;
      if (aura) f.first.auras.insert(aura); else f.first.hp = 10;
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_DISPEL;
      f.fsmCondition("cleanse cure magic", "cleanse magic");
      expect(f.support()); expect(action.executed == 1); }
    // Irrelevant combat registrations must be rejected before looking up an
    // action or consuming its trigger window in the autonomous reaction pass.
    { Fixture f; f.action("ordinary damage", false);
      auto& trigger = f.rule("damage", "ordinary damage");
      expect(!f.automatic()); expect(f.context.actionLookups == 0);
      expect(f.engine.strategyLookups == 0); expect(trigger.checked == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      f.action("packet action", false); auto& trigger = f.rule("packet", "packet action", 50, "default");
      expect(!f.automatic()); expect(f.context.actionLookups == 0);
      expect(f.engine.strategyLookups == 0); expect(trigger.checked == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<Strategy>();
      f.action("security check", false); auto& trigger = f.rule("often", "security check", 50, "default");
      expect(!f.automatic()); expect(f.context.actionLookups == 0);
      expect(trigger.checked == 0); }
    { Fixture f; f.engine.strategies["ready check"] = std::make_unique<Strategy>();
      f.action("ready check", false); auto& trigger = f.rule("timer", "ready check", 50, "ready check");
      expect(!f.automatic()); expect(f.context.actionLookups == 0);
      expect(trigger.checked == 0); }
    // Clearing reused scratch storage must not carry the first node's handler
    // into a later active node, and all eligibility remains live on every pass.
    { Fixture f; auto& first = f.action("first support");
      auto& firstTrigger = f.rule("first", "first support"); firstTrigger.active = false;
      auto& second = f.action("second support"); f.rule("second", "second support");
      expect(f.support()); expect(first.executed == 0); expect(second.executed == 1);
      firstTrigger.active = true; first.support = false; second.possible = false;
      expect(!f.support()); expect(first.executed == 0); expect(second.executed == 1);
      first.support = true; expect(f.support()); expect(first.executed == 1); }
    for (bool tank : {false, true}) {
        Fixture f;f.ai.tank=tank;auto& slot=f.action("move to party slot",false);
        f.rule("position","move to party slot",200,"custom::boss_test");
        auto& support=f.action("support");f.rule("support","support",100);
        expect(f.tick());expect(slot.executed==0);expect(support.executed==1);
    }
    { Fixture f; auto& damage = f.action("damage", false); f.rule("ordinary", "damage");
      expect(!f.tick()); expect(damage.executed == 0); }
    { Fixture f; auto& action = f.action("mechanic", false); f.rule("boss", "mechanic", 100, "custom::boss_test");
      expect(f.tick()); expect(action.executed == 1); }
    { Fixture f; auto& action = f.action("damage", false); f.rule("fake", "damage", 100, "custom::boss_");
      expect(!f.tick()); expect(action.executed == 0); }
    { Fixture f; auto& action = f.action("support"); auto& trigger = f.rule("packet", "support"); trigger.external = true;
      expect(!f.tick()); expect(action.executed == 0); expect(trigger.checked == 0); }
    { Fixture f; auto& action = f.action("support"); auto& trigger = f.rule("support", "support"); action.possible = false;
      expect(!f.tick()); expect(trigger.window == 7); expect(trigger.reset == 0); }
    { Fixture f; auto& rejected = f.action("high"); rejected.before = false; auto& high = f.rule("high", "high", 200);
      auto& action = f.action("low"); action.overrideFalse = true; auto& low = f.rule("low", "low", 100);
      expect(f.tick()); expect(rejected.executed == 0); expect(action.executed == 1);
      expect(high.window == 7); expect(low.reset == 1); }
    { Fixture f; auto& rejected = f.action("high"); rejected.allowed = false; f.rule("high", "high", 200);
      auto& action = f.action("low"); f.rule("low", "low", 100); expect(f.tick()); expect(action.executed == 1); }
    { Fixture f; auto& root = f.action<CastSpellAction>("purge"); auto& reach = f.action<ReachTargetAction>("reach", false);
      f.engine.definitions["purge"] = {"purge", {"reach"}, {}}; f.rule("purge", "purge");
      expect(f.tick()); expect(reach.executed == 1); expect(root.executed == 0); }
    { Fixture f; auto& root = f.action<CastSpellAction>("purge"); root.possible = false;
      auto& reach = f.action<ReachTargetAction>("reach", false); reach.target = &f.second;
      f.engine.definitions["purge"] = {"purge", {"reach"}, {}}; f.rule("purge", "purge");
      expect(!f.tick()); expect(reach.executed == 0); }
    { Fixture f; auto& root = f.action("interrupt", false); root.possible = false; auto& damage = f.action("damage", false);
      f.engine.definitions["interrupt"] = {"interrupt", {}, {"damage"}};
      f.rule("interrupt", "interrupt", 100, "custom::boss_test"); expect(!f.tick()); expect(damage.executed == 0); }
    { Fixture f; auto& loop = f.action("loop"); loop.possible = false; f.engine.definitions["loop"] = {"loop", {"loop"}, {}};
      f.rule("loop", "loop", 200); auto& next = f.action("next"); f.rule("next", "next", 100);
      expect(f.tick()); expect(next.executed == 1); expect(f.engine.initialized == 2); }
    { Fixture f; auto& action = f.action("support"); f.rule("support", "support"); Multiplier zero{0}; f.engine.multipliers.push_back(&zero);
      expect(!f.tick()); expect(action.executed == 0); }
    { Fixture f; auto& action = f.action<CastSpellAction>("support"); f.rule("support", "support"); f.ai.bot.casting = true;
      expect(!f.tick()); expect(action.executed == 0); expect(f.ai.bot.interrupts == 0); }
    { Fixture f; auto& action = f.action<CastSpellAction>("interrupt"); action.target->interruptible = true;
      sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_INTERRUPT_CAST;
      f.rule("interrupt", "interrupt", 100, "custom::boss_test"); f.ai.bot.casting = true;
      expect(f.tick()); expect(action.executed == 1); expect(f.ai.bot.interrupts == 1); }
    { Fixture f; auto& action = f.action<CastSpellAction>("purge"); sSpellTemplate.entries[1].Effect[0] = SPELL_EFFECT_DISPEL;
      f.rule("purge", "purge"); dpsfsm::emergency = true; expect(!f.tick()); expect(action.executed == 0); }
    { Fixture f; auto& action = f.action("mechanic", false); f.rule("mechanic", "mechanic", 100, "custom::boss_test");
      encounteradds::policy = true; expect(!f.tick()); expect(action.executed == 0); }
    { Fixture f; auto& action = f.action("rebuild"); auto& first = f.rule("first", "rebuild", 200);
      auto& later = f.rule("later", "rebuild", 100); action.callback = [&]() {
          for (auto* node : f.engine.triggers) delete node;
          f.engine.triggers.clear();
      }; expect(f.tick()); expect(first.reset == 1); expect(later.window == 7); }
    { Fixture f; for (unsigned i = 0; i < 10; ++i) {
          std::string name = "depth" + std::to_string(i);
          f.action(name).possible = false;
          f.engine.definitions[name] = {name, {"depth" + std::to_string(i + 1)}, {}};
      }
      f.rule("depth", "depth0", 200); auto& next = f.action("next"); f.rule("next", "next", 100);
      expect(f.tick()); expect(next.executed == 1); expect(f.engine.initialized == 10); }
    { Fixture f; f.action("wide").possible = false; std::vector<std::string> children;
      for (unsigned i = 0; i < 40; ++i) {
          std::string name = "child" + std::to_string(i); children.push_back(name); f.action(name).possible = false;
      }
      f.engine.definitions["wide"] = {"wide", children, {}}; f.rule("wide", "wide", 200);
      auto& next = f.action("next"); f.rule("next", "next", 100);
      expect(f.tick()); expect(next.executed == 1); expect(f.engine.initialized == 33); }
    { Fixture f; auto& failed = f.action("failed"); failed.result = false;
      auto& first = f.rule("failed", "failed", 200); auto& next = f.action("next"); f.rule("next", "next", 100);
      expect(f.tick()); expect(failed.executed == 1); expect(next.executed == 1); expect(first.window == 7); }
    { Fixture f; auto& first = f.action("first"); first.possible = false; auto& next = f.action("next");
      auto& trigger = f.rule("shared", "first", 100);
      f.engine.triggers.push_back(new TriggerNode("shared", "ordinary", &trigger, "next", 100));
      expect(f.tick()); expect(next.executed == 1); expect(trigger.checked == 1); expect(trigger.reset == 1); }
    { Fixture f; f.ai.bot.alive = false; expect(!f.tick()); f.ai.bot.alive = true;
      f.ai.engines[0] = nullptr; expect(!f.tick()); expect(!dpsfsm::TickStrategyActions(nullptr)); }
    // Every registered autonomous root is admitted by provenance, including items
    // and phase actions that are not CastSpellAction subclasses.
    for (std::string name : {"flee", "move away from specific creatures", "emergency consumable",
            "use bandage", "dark rune", "anti-venom", "dispel enemy", "tranquilizing shot",
            "start aran frost phase", "end aran arcane phase", "move away from shade of aran",
            "stop follow", "jump::random", "unlisted autonomous action"}) {
        Fixture f; auto& action = f.action(name, false); f.reactionRule("autonomous", name);
        expect(f.automatic()); expect(action.executed == 1); expect(action.reaction);
        expect(f.reactions.IsReacting()); expect(f.reactions.GetReaction()->GetDuration() == action.duration);
    }
    { Fixture f; auto& action = f.action("auto", false); f.reactionRule("auto", "auto");
      expect(!f.reactions.FindReaction(false)); expect(action.executed == 0);
      expect(f.reactions.queue.Size() == 0); }
    { Fixture f; auto& action = f.action("auto", false); f.reactionRule("auto", "auto");
      f.ai.bot.taxi = true; expect(!f.automatic()); expect(action.executed == 0);
      action.usefulStunned = true; expect(f.automatic()); expect(action.executed == 1); }
    { Fixture f; auto& action = f.action("stop follow", false); f.reactionRule("stop", "stop follow");
      f.ai.bot.alive = false; expect(f.automatic()); expect(action.executed == 1); }
    { Fixture f; auto& high = f.action("high", false); auto& low = f.action("low", false);
      f.reactionRule("low", "low", 80); f.reactionRule("high", "high", 85);
      expect(f.automatic()); expect(high.executed == 1); expect(low.executed == 0); }
    { Fixture f; auto& action = f.action("auto", false); f.reactionRule("auto", "auto", 40);
      targetadmission::maintaining = true; expect(!f.automatic()); expect(action.executed == 0);
      action.interruptCast = action.interruptMove = false; expect(f.automatic()); }
    { Fixture f; auto& action = f.action<MoveAwayFromHazard>("hazard", false);
      f.reactionRule("hazard", "hazard", ACTION_PASSTROUGH + 30); targetadmission::maintaining = true;
      expect(f.automatic()); expect(action.executed == 1); }
    { Fixture f; auto& action = f.action("auto", false); f.reactionRule("auto", "auto");
      f.ai.bot.casting = true; action.interruptCast = action.interruptMove = false;
      expect(f.automatic()); expect(f.ai.bot.casting); expect(f.ai.stops == 0); }
    { Fixture f; auto& action = f.action("consumable", false); f.reactionRule("consumable", "consumable");
      f.ai.bot.casting = true; action.callback = [&] { action.result = !f.ai.bot.casting; };
      expect(f.automatic()); expect(!f.ai.bot.casting); expect(f.ai.stops == 1); }
    { Fixture f; auto& action = f.action("consumable", false); f.reactionRule("consumable", "consumable");
      f.ai.bot.casting = true; f.ai.usefulHeal = true;
      action.callback = [&] { action.result = !f.ai.bot.casting; }; action.overrideTrue = true;
      expect(!f.automatic()); expect(f.ai.bot.casting); expect(action.executed == 1);
      expect(!f.reactions.IsReacting()); }
    { Fixture f; auto& action = f.action<UseAction>("dark rune", false); action.result = false;
      f.reactionRule("low mana", "dark rune"); f.ai.bot.casting = true;
      for (unsigned retry = 0; retry < 300; ++retry) {
          Event event(true, "low mana"); bool executed = true;
          expect(!f.reactions.ExecuteAutonomous(&action, event, &executed)); expect(!executed);
          expect(f.ai.bot.casting); expect(f.ai.bot.interrupts == 0); expect(!f.reactions.IsReacting());
      }
      expect(action.executed == 300); }
    { Fixture f; auto& action = f.action<UseAction>("dark rune", false);
      action.interruptMove = false; f.reactionRule("low mana", "dark rune", 20);
      targetadmission::maintaining = true; expect(!f.automatic()); expect(action.executed == 0); }
    { Fixture f; auto& action = f.action<UseAction>("item", false);
      f.reactionRule("item", "item"); f.ai.bot.casting = true;
      action.callback = [&] { expect(f.ai.bot.casting); f.ai.bot.casting = false; };
      expect(f.automatic()); expect(!f.ai.bot.casting); expect(f.ai.bot.interrupts == 0); }
    { Fixture f; auto& action = f.action("auto", false); action.allowed = false;
      f.reactionRule("auto", "auto"); expect(!f.automatic()); expect(action.executed == 0);
      expect(!f.reactions.IsReacting()); }
    { Fixture f; auto& action = f.action("auto", false); action.overrideFalse = true;
      f.reactionRule("auto", "auto"); expect(f.automatic()); expect(action.executed == 1);
      expect(f.reactions.IsReacting()); }
    { Fixture f; auto& root = f.action("dark rune", false); root.possible = false;
      auto& alternative = f.action("mana potion", false);
      f.reactions.definitions["dark rune"] = {"dark rune", {}, {"mana potion"}};
      f.reactionRule("low mana", "dark rune", 20);
      expect(f.automatic()); expect(root.executed == 0); expect(alternative.executed == 1);
      expect(alternative.relevance > 20); }
    { Fixture f; auto& root = f.action("cast", false); auto& prerequisite = f.action("prepare", false);
      f.reactions.definitions["cast"] = {"cast", {"prepare"}, {}};
      auto& trigger = f.reactionRule("cast trigger", "cast", 20);
      expect(f.automatic()); expect(prerequisite.executed == 1); expect(root.executed == 0);
      expect(trigger.window == 7); }
    { Fixture f; auto& root = f.action("failed", false); root.result = false;
      auto& alternative = f.action("alternative", false);
      f.reactions.definitions["failed"] = {"failed", {}, {"alternative"}};
      f.reactionRule("failed", "failed"); expect(!f.automatic()); expect(root.executed == 1);
      expect(alternative.executed == 0); }
    { Fixture f; auto& action = f.action("phase", false); f.reactionRule("phase", "phase");
      action.callback = [&] {
          f.reactions.Reset();
          for (auto* node : f.reactions.triggers) delete node;
          f.reactions.triggers.clear();
      };
      expect(f.automatic()); expect(action.executed == 1); expect(f.reactions.IsReacting());
      expect(f.reactions.GetReaction()->GetDuration() == action.duration); }
    { Fixture f; auto& action = f.action("command", false);
      f.reactionRule<ChatCommandTrigger>("command", "command", 1000);
      expect(!f.automatic()); expect(action.executed == 0); expect(f.reactions.FindReaction(false));
      expect(f.reactions.StartReaction()); expect(action.executed == 1); }
    { Fixture f; auto& action = f.action("set state", false);
      f.reactionRule<CombatStartTrigger>("combat start", "set state", 1010);
      expect(!f.automatic()); expect(f.reactions.FindReaction(false));
      expect(f.reactions.StartReaction()); expect(action.executed == 1); }
    // A shared event is checked once, and both handlers retain their event after
    // the observation pass has released its temporary storage.
    { Fixture f; f.action("reply one", false); f.action("reply two", false);
      auto& trigger = f.reactionRule("shared packet", "reply one"); trigger.external = true;
      f.engine.triggers.push_back(new TriggerNode(trigger.name, "default", &trigger, "reply two", 100));
      f.reactions.ProcessEventTriggers();
      expect(trigger.checked == 1); expect(trigger.reset == 0); expect(trigger.armed);
      expect(f.reactions.unhandledExternalEvents.size() == 1); expect(f.reactions.queue.Size() == 2);
      expect(f.reactions.queue.Peek()->getEvent().getSource() == "shared packet"); }
    // More registrations than the stack arena can hold must still check and
    // reset every unique trigger once across the two source engines.
    { Fixture f;
      for (unsigned i = 0; i < 128; ++i) {
          auto& trigger = f.reactionRule<ChatCommandTrigger>("inactive " + std::to_string(i), "unused");
          trigger.active = false;
          f.engine.triggers.push_back(new TriggerNode(trigger.name, "default", &trigger, "unused", 100));
      }
      f.reactions.ProcessEventTriggers(); f.reactions.ProcessEventTriggers();
      expect(f.reactions.queue.Size() == 0); expect(f.reactions.unhandledExternalEvents.empty());
      for (auto const& pair : f.context.triggers) {
          expect(pair.second->checked == 2); expect(pair.second->reset == 2); expect(!pair.second->armed);
      } }
    { Fixture f; auto& packet = f.action("reply", false); auto& autoAction = f.action("auto", false);
      auto& trigger = f.reactionRule("combat packet", "reply", 1000, true); trigger.external = true;
      f.reactionRule("auto", "auto", 90);
      expect(!f.automatic()); expect(trigger.active); expect(f.reactions.queue.Size() == 1);
      expect(f.reactions.unhandledExternalEvents.size() == 1); expect(f.reactions.FindReaction(false));
      expect(!trigger.active); expect(f.reactions.unhandledExternalEvents.empty());
      expect(f.reactions.StartReaction()); expect(packet.executed == 1); expect(autoAction.executed == 0);
      f.reactions.Reset(); trigger.active = true; expect(f.reactions.FindReaction(false));
      expect(f.reactions.StartReaction()); expect(packet.executed == 2); }
    { Fixture f; auto& packet = f.action("reply", false); auto& autoAction = f.action("auto", false);
      auto& trigger = f.reactionRule("packet", "reply", 1000, true); trigger.external = true;
      f.reactionRule("auto", "auto", 1030);
      expect(f.automatic()); expect(autoAction.executed == 1); expect(packet.executed == 0);
      expect(!f.automatic()); bool found = false;
      expect(f.reactions.Update(250, false, false, found)); expect(!found); expect(packet.executed == 0);
      expect(f.reactions.Update(250, false, false, found)); expect(found); expect(packet.executed == 0);
      expect(f.reactions.Update(1, false, false, found)); expect(packet.executed == 1); }
    { Fixture f; auto& action = f.action("reply", false);
      auto& trigger = f.reactionRule("packet", "reply", 1000, true); trigger.external = true;
      f.ai.currentState = BotState::BOT_STATE_NON_COMBAT;
      expect(!f.reactions.FindReaction(false)); expect(action.executed == 0); expect(trigger.checked == 0); }
    { Fixture f; auto& action = f.action("expired autonomous", false);
      auto& trigger = f.reactionRule("auto", "expired autonomous");
      f.reactions.queue.Push(new ActionBasket(f.reactions.CreateActionNode(action.name), 1000, false, Event(true, trigger.name)));
      expect(!f.reactions.FindReaction(false)); expect(action.executed == 0); expect(f.reactions.queue.Size() == 0); }
    { Fixture f; auto& action = f.action("auto", false); f.reactionRule("auto", "auto");
      f.reactions.aiReactionUpdateDelay = 1000; expect(!f.automatic()); expect(action.executed == 0);
      f.reactions.aiReactionUpdateDelay = 0; f.ai.bot.teleport = true; expect(!f.automatic()); }
    { Fixture f; auto& action = f.action("stop follow", false); action.useful = false;
      auto& trigger = f.reactionRule("stop follow", "stop follow");
      expect(!f.automatic()); expect(!trigger.armed); expect(trigger.reset == 1);
      trigger.active = false; action.useful = true;
      expect(!f.automatic()); expect(action.executed == 0);
      trigger.active = true; expect(f.automatic()); expect(action.executed == 1); }
    { Fixture f; auto& high = f.action("high", false); auto& low = f.action("low", false);
      auto& lowTrigger = f.reactionRule("low", "low", 80); f.reactionRule("high", "high", 90);
      expect(f.automatic()); expect(high.executed == 1); expect(low.executed == 0); expect(!lowTrigger.armed);
      f.reactions.Reset(); lowTrigger.active = false; high.useful = false;
      expect(!f.automatic()); expect(low.executed == 0); }
    for (auto const& pair : std::vector<std::pair<std::string, std::string>>{
            {"often", "security check"}, {"often", "check mail"},
            {"lfg proposal active", "lfg accept"}, {"within area trigger", "area trigger"}}) {
        Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
        auto& action = f.action(pair.second, false);
        f.reactionRule(pair.first, pair.second, 1000, true, "default");
        expect(f.automatic()); expect(action.executed == 1); expect(!action.reaction);
        expect(!f.reactions.IsReacting()); expect(f.ai.stops == 0); expect(f.engine.initialized == 1);
    }
    { Fixture f; f.engine.strategies["ready check"] = std::make_unique<ReadyCheckStrategy>();
      auto& action = f.action("ready check", false); f.reactionRule("timer", "ready check", 1000, true, "ready check");
      expect(f.automatic()); expect(action.executed == 1); expect(!action.reaction); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<Strategy>();
      auto& action = f.action("security check", false); auto& trigger = f.reactionRule("often", "security check", 1000, true, "default");
      expect(!f.automatic()); expect(action.executed == 0); expect(trigger.checked == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      auto& action = f.action("security check", false); f.reactionRule("often", "security check", 1000, true, "custom::boss_test");
      expect(!f.automatic()); expect(action.executed == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      auto& damage = f.action("damage rotation", false); f.reactionRule("often", "damage rotation", 1000, true, "default");
      auto& portal = f.action("use meeting stone portal", false);
      f.reactionRule("meeting stone portal", "use meeting stone portal", 1000, true, "default");
      expect(!f.automatic()); expect(damage.executed == 0); expect(portal.executed == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      auto& action = f.action("security check", false); f.reactionRule("often", "security check", 1000, true, "default");
      f.ai.bot.casting = true; expect(!f.automatic()); expect(action.executed == 0);
      expect(f.ai.bot.casting); expect(f.ai.bot.interrupts == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      auto& action = f.action("security check", false); f.reactionRule("often", "security check", 1000, true, "default");
      Multiplier zero{0}; f.engine.multipliers.push_back(&zero);
      expect(!f.automatic()); expect(action.executed == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      auto& root = f.action("security check", false); root.possible = false;
      auto& alternative = f.action("check mail", false); auto& rotation = f.action("rotation", false);
      f.reactionRule("often", "security check", 1000, true, "default");
      f.engine.definitions["security check"] = {"security check", {}, {"check mail"}};
      f.reactions.definitions["security check"] = {"security check", {}, {"rotation"}};
      expect(f.automatic()); expect(alternative.executed == 1); expect(rotation.executed == 0);
      expect(!alternative.reaction); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      f.action("security check", false).possible = false; auto& rotation = f.action("rotation", false);
      f.reactionRule("often", "security check", 1000, true, "default");
      f.engine.definitions["security check"] = {"security check", {}, {"rotation"}};
      expect(!f.automatic()); expect(rotation.executed == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      auto& maintenance = f.action("security check", false);
      f.reactionRule("often", "security check", 1000, true, "default");
      auto& emergency = f.action("emergency", false); f.reactionRule("critical", "emergency", 81);
      expect(f.automatic()); expect(emergency.executed == 1); expect(maintenance.executed == 0); }
    { Fixture f; f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
      auto& maintenance = f.action("security check", false);
      f.reactionRule("often", "security check", 1000, true, "default");
      f.action("reply", false); auto& packet = f.reactionRule("packet", "reply", 1, true); packet.external = true;
      expect(!f.automatic()); expect(maintenance.executed == 0); expect(f.reactions.FindReaction(false)); }
    // Boss priority is independent of the ordinary support relevance band.
    { Fixture f; auto& boss = f.action("boss", false); auto& upkeep = f.action("upkeep");
      auto& trigger = f.rule("boss", "boss", 1, "custom::boss_test");
      auto& ordinary = f.rule("upkeep", "upkeep", 10000);
      expect(f.tick()); expect(boss.executed == 1); expect(upkeep.executed == 0);
      expect(trigger.checked == 1); expect(ordinary.checked == 0); }
    { Fixture f; auto& boss = f.action("boss", false); boss.possible = false;
      auto& trigger = f.rule("boss", "boss", 1, "custom::boss_test");
      auto& support = f.action("support"); f.rule("support", "support", 10000);
      expect(!f.boss()); expect(f.support()); expect(trigger.checked == 1);
      expect(boss.executed == 0); expect(support.executed == 1); }
    { Fixture f; auto& boss = f.action("boss", false); boss.result = false;
      f.rule("boss", "boss", 1, "custom::boss_test");
      auto& support = f.action("support"); f.rule("support", "support", 10000);
      expect(f.tick()); expect(boss.executed == 1); expect(support.executed == 1); }
    { Fixture f; auto& boss = f.action<CastSpellAction>("boss", false);
      f.rule("boss", "boss", 1, "custom::boss_test"); f.ai.bot.casting = true;
      expect(!f.boss()); expect(boss.executed == 0); expect(f.ai.bot.interrupts == 0); }
    { Fixture f; auto& boss = f.action<CastSpellAction>("boss", false);
      f.rule("boss", "boss", 1, "custom::boss_test"); targetadmission::maintaining = true;
      expect(!f.boss()); expect(boss.executed == 0); }
    { Fixture f; auto& action = f.action("auto", false); f.reactionRule("auto", "auto");
      expect(f.automatic()); auto duration = f.reactions.ongoingReaction.GetDuration();
      expect(f.reactions.PrepareBossPriority(50));
      expect(f.reactions.ongoingReaction.GetDuration() == duration - 50);
      bool found; expect(f.reactions.Update(0, false, false, found));
      expect(f.reactions.ongoingReaction.GetDuration() == duration - 50);
      expect(action.executed == 1); }
    { Fixture f; f.reactions.aiReactionUpdateDelay = 10000;
      expect(f.reactions.PrepareBossPriority(50)); expect(f.reactions.aiReactionUpdateDelay == 9950); }
    { Fixture f; auto& action = f.action("command", false);
      f.reactionRule<ChatCommandTrigger>("command", "command");
      expect(!f.reactions.PrepareBossPriority(50)); expect(f.reactions.queue.Peek());
      expect(action.executed == 0); }
    { Fixture f; auto& action = f.action("command", false);
      f.reactionRule<ChatCommandTrigger>("command", "command");
      f.reactions.ongoingReaction.SetAction(&action);
      f.reactions.ongoingReaction.SetEvent(Event(true, "command"));
      expect(!f.reactions.PrepareBossPriority(50)); }
    { Fixture f; f.action("command", false);
      f.reactionRule<ChatCommandTrigger>("command", "command");
      expect(!f.reactions.PrepareBossPriority(50)); expect(!f.reactions.PrepareAutonomous() || f.reactions.queue.Size() == 1);
      bool found = false; f.reactions.Update(0, false, false, found);
      expect(f.context.updates == 1); expect(f.ai.commands == 1);
      expect(f.reactions.queue.Size() == 0); expect(f.reactions.HasIncomingReaction()); }
    { Fixture f; f.ai.bot.combat = false;
      expect(!f.reactions.PrepareBossPriority(50)); expect(f.context.updates == 0);
      expect(f.reactions.PrepareAutonomous()); expect(f.context.updates == 1); }
    for (uint32 remaining : {100u, 2653u, 4734u, 5812u, 8000u}) {
        Fixture f; auto& bandage = f.action("use bandage", false);
        f.reactions.ongoingReaction.SetAction(&bandage);
        f.reactions.ongoingReaction.SetDuration(remaining);
        f.reactions.aiReactionUpdateDelay = 8000;
        expect(!f.reactions.PrepareAutonomous());
        expect(f.reactions.CancelReaction("use bandage"));
        expect(!f.reactions.IsReacting()); expect(f.reactions.aiReactionUpdateDelay == 0);
        expect(f.reactions.PrepareAutonomous());
    }
    { Fixture f; auto& bandage = f.action("use bandage", false); auto& command = f.action("command", false);
      f.reactions.ongoingReaction.SetAction(&bandage); f.reactions.incomingReaction.SetAction(&command);
      expect(f.reactions.CancelReaction("use bandage")); expect(f.reactions.HasIncomingReaction());
      expect(f.reactions.incomingReaction.GetAction() == &command); }
    { Fixture f; auto& spell = f.action("heal", false); auto& bandage = f.action("use bandage", false);
      f.reactions.ongoingReaction.SetAction(&spell); f.reactions.ongoingReaction.SetDuration(3000);
      f.reactions.incomingReaction.SetAction(&bandage); f.reactions.aiReactionUpdateDelay = 1500;
      expect(f.reactions.CancelReaction("use bandage")); expect(!f.reactions.HasIncomingReaction());
      expect(f.reactions.ongoingReaction.GetAction() == &spell);
      expect(f.reactions.ongoingReaction.GetDuration() == 3000); expect(f.reactions.aiReactionUpdateDelay == 1500);
      expect(!f.reactions.CancelReaction("use bandage")); }
    std::cout << "checks=" << checks << " failures=0 scope=production FSM strategy/reaction functions; explicit world/action interfaces\n";
}
