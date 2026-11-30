// Explicit world, native admission and item-use doubles surround extracted code.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <type_traits>
using uint32 = uint32_t;
using int32 = int32_t;
using ObjectGuid = uint32;
class PlayerbotAI;
@FIXED@
enum { POWER_MANA, CLASS_PRIEST, CLASS_DRUID, CLASS_SHAMAN, CLASS_PALADIN,
       CLASS_HUNTER, CLASS_MAGE, CLASS_WARLOCK, CLASS_ROGUE, CLASS_WARRIOR };
enum { EQUIP_ERR_OK, ITEM_SPELLTRIGGER_ON_USE, TRIGGERED_NONE, TARGET_FLAG_SELF };
enum SpellCastResult { SPELL_CAST_OK, SPELL_FAILED_NOT_READY };
struct NativeFacts {
    bool requiresItem = false, useReceipt = true;
    SpellCastResult checkResult = SPELL_CAST_OK;
    unsigned readyCalls = 0, checkCalls = 0, useCalls = 0, snapshotCalls = 0;
    uint32 itemUsed = 0;
} facts;
struct Item {};
struct ItemUse { uint32 SpellId = 1, SpellTrigger = ITEM_SPELLTRIGGER_ON_USE; };
struct ItemPrototype { std::array<ItemUse, 1> Spells; };
struct SpellEntry {};
struct ObjectMgr {
    ItemPrototype item;
    ItemPrototype const* GetItemPrototype(uint32 id) { return id == ai::potions::Mana ? &item : nullptr; }
} sObjectMgr;
struct SpellTemplate {
    SpellEntry entry;
    template<class T> T const* LookupEntry(uint32) { return &entry; }
} sSpellTemplate;
struct Player {
    PlayerbotAI* ai = nullptr;
    int cls = CLASS_PRIEST, mapId = 532, instanceId = 7;
    uint32 maxMana = 20000, mana = 16999;
    bool healer = true, casting = false, channeling = false, real = false, ready = true;
    uint32 GetMaxPower(int) const { return maxMana; }
    uint32 GetPower(int) const { return mana; }
    PlayerbotAI* GetPlayerbotAI() { return ai; }
    int getClass() const { return cls; }
    char const* GetName() const { return "fixture"; }
    bool IsNonMeleeSpellCasted(bool, bool, bool) const { return casting || channeling; }
    bool isRealPlayer() const { return real; }
    int CanUseItem(ItemPrototype const*) const { return EQUIP_ERR_OK; }
    bool IsSpellReady(uint32, ItemPrototype const*) { ++facts.readyCalls; return ready; }
};
struct Creature {
    bool alive = true, world = true, combat = true, boss = true;
    int mapId = 532, instanceId = 7;
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return world; }
    bool IsInCombat() const { return combat; }
    bool IsInMap(Player const* bot) const { return mapId == bot->mapId && instanceId == bot->instanceId; }
};
template<class T> struct Value { T value; T const& Get() const { return value; } };
struct Context {
    Value<std::list<ObjectGuid>> attackers;
    Value<std::list<Item*>> inventory;
    template<class T> Value<T>* GetValue(char const*, std::string const& = {}) {
        if constexpr (std::is_same_v<T, std::list<ObjectGuid>>) return &attackers;
        else return &inventory;
    }
};
class PlayerbotAI {
public:
    Player* bot = nullptr;
    bool skillIssued = false;
    Context context;
    std::map<ObjectGuid, Creature*> creatures;
    Player* GetBot() { return bot; }
    bool SkillIssuedThisTick() const { return skillIssued; }
    static bool IsHeal(Player const* player) { return player->healer; }
    Context* GetAiObjectContext() { return &context; }
    Creature* GetCreature(ObjectGuid guid) { auto i = creatures.find(guid); return i == creatures.end() ? nullptr : i->second; }
};
bool RequiresItemToUse(ItemPrototype const*, PlayerbotAI*, Player*) { return facts.requiresItem; }
struct ChatHelper { static std::string formatQItem(uint32) { return "fixture-item"; } };
struct Targets { int m_targetMask = 0; void setUnitTarget(Player*) {} };
struct BotUseItemSpell {
    uint32 m_botItemId = 0;
    bool m_clientCast = false;
    Targets m_targets;
    BotUseItemSpell(Player*, SpellEntry const*, int) {}
    void SetCastItem(Item*) {}
    SpellCastResult CheckCast(bool) { ++facts.checkCalls; return facts.checkResult; }
};
namespace ai::bosshealing { bool IsBoss(Creature const* c) { return c->boss; } }
namespace ai::partysupply {
struct UseSupplyItemAction {
    PlayerbotAI* ai;
    explicit UseSupplyItemAction(PlayerbotAI* actor) : ai(actor) {}
    bool Use(uint32 id) {
        ++facts.useCalls;
        facts.itemUsed = id;
        if (!facts.useReceipt) return false;
        ai->bot->mana = std::min(ai->bot->maxMana, ai->bot->mana + 2000);
        ai->bot->ready = false;
        return true;
    }
};
}
@CAN_USE@
@USE@
struct Logger {
    unsigned successLogs = 0;
    template<class... Args> void outError(char const*, Args...) { ++successLogs; }
} sLog;
namespace ai::dpsfsm {
@ENUMS@
struct BotMem {
    Spec spec = Spec::Holy;
    State state = State::Tank;
    bool castThisTick = false;
    time_t lastPotionTry = 0;
    double configuredDeficit = 90000, configuredPct = 99;
};
struct Snapshot { Player* bot = nullptr; float power = 100; };
time_t fixtureNow = 100;
time_t time(time_t*) { return fixtureNow; }
double TP(BotMem* m, char const* key, double) {
    return std::string(key) == "potion_mana_deficit" ? m->configuredDeficit : m->configuredPct;
}
void BuildSnapshot(PlayerbotAI* ai, BotMem*, Snapshot& s) {
    ++facts.snapshotCalls;
    s.bot = ai->GetBot();
    s.power = s.bot->maxMana ? 100.0f * s.bot->mana / s.bot->maxMana : 0;
}
@MANA@
@BOSS@
}
using namespace ai::dpsfsm;
unsigned checks = 0;
void expect(bool condition, char const* message) {
    ++checks;
    if (!condition) { std::cerr << "FAIL " << message << " (check=" << checks << ")\n"; std::exit(1); }
}
struct Fixture {
    Player bot;
    PlayerbotAI ai;
    BotMem mem;
    Creature boss;
    Fixture() {
        facts = {};
        sLog.successLogs = 0;
        fixtureNow = 100;
        bot.ai = &ai;
        ai.bot = &bot;
        ai.creatures[1] = &boss;
        ai.context.attackers.value = {1};
    }
    bool use() { return UseBossManaPotion(&ai, &mem, &bot); }
    void deficit(uint32 d) { bot.mana = bot.maxMana - d; }
};
int main() {
    expect(ai::potions::Mana == 22832, "production fixed item is Super Mana Potion 22832");
    struct Role { int cls; Spec spec; bool heal; };
    for (Role const role : {Role{CLASS_PRIEST, Spec::Holy, true}, {CLASS_PRIEST, Spec::Discipline, true},
            {CLASS_DRUID, Spec::Restoration, true}, {CLASS_SHAMAN, Spec::Restoration, true},
            {CLASS_PALADIN, Spec::Holy, true}, {CLASS_PALADIN, Spec::Protection, false},
            {CLASS_HUNTER, Spec::BeastMastery, false}, {CLASS_HUNTER, Spec::Marksmanship, false},
            {CLASS_HUNTER, Spec::Survival, false}}) {
        for (uint32 maxMana : {5000u, 20000u, 100000u}) {
            for (uint32 deficit : {0u, 2999u, 3000u, 3001u, 4500u}) {
                Fixture f;
                f.bot.cls = role.cls; f.bot.healer = role.heal; f.mem.spec = role.spec;
                f.bot.maxMana = maxMana; f.deficit(deficit);
                bool const due = deficit > 3000;
                expect(f.use() == due, "eligible roles obey strict 3000 deficit at every mana cap");
                expect(facts.useCalls == unsigned(due), "only due requests reach supply execution");
                expect(sLog.successLogs == unsigned(due), "only successful use emits success log");
                expect(f.mem.lastPotionTry == (due ? fixtureNow : 0), "threshold decline consumes no retry time");
                if (due) expect(facts.itemUsed == 22832, "Boss strategy uses fixed mana item");
            }
        }
    }
    for (Role const role : {Role{CLASS_PRIEST, Spec::Shadow, false}, {CLASS_DRUID, Spec::Feral, false},
            {CLASS_DRUID, Spec::Balance, false}, {CLASS_SHAMAN, Spec::Enhancement, false},
            {CLASS_SHAMAN, Spec::Elemental, false}, {CLASS_PALADIN, Spec::Retribution, false},
            {CLASS_MAGE, Spec::Arcane, false}, {CLASS_WARLOCK, Spec::Affliction, false},
            {CLASS_WARRIOR, Spec::Protection, false}, {CLASS_ROGUE, Spec::Combat, false}}) {
        Fixture f; f.bot.cls = role.cls; f.bot.healer = role.heal; f.mem.spec = role.spec;
        expect(!f.use(), "other mana users and non-paladin Protection are excluded");
        expect(!facts.snapshotCalls && !f.mem.lastPotionTry, "ineligible roles skip snapshot and retry throttle");
    }
    for (State state : {State::Idle, State::Prep, State::Flee, State::Approach, State::Burn,
            State::Instant, State::Burst, State::Aoe, State::Weave, State::Maintain, State::Recover,
            State::Execute, State::Dispel, State::Emergency, State::Tank, State::Raid,
            State::Survival, State::Pickup, State::Taunt, State::ThreatRelief}) {
        Fixture f; f.mem.state = state;
        expect(f.use(), "Boss sustain works independently of Recover and healing demand");
    }
    for (unsigned invalid = 0; invalid < 8; ++invalid) {
        Fixture f;
        if (invalid == 0) f.ai.context.attackers.value.clear();
        if (invalid == 1) f.ai.creatures.clear();
        if (invalid == 2) f.boss.alive = false;
        if (invalid == 3) f.boss.world = false;
        if (invalid == 4) ++f.boss.mapId;
        if (invalid == 5) ++f.boss.instanceId;
        if (invalid == 6) f.boss.combat = false;
        if (invalid == 7) f.boss.boss = false;
        expect(!f.use(), "only active living same-map same-instance Boss attackers qualify");
        expect(!facts.snapshotCalls && !f.mem.lastPotionTry, "invalid encounter consumes no retry time");
    }
    { Fixture f; Creature add; add.boss = false;
      f.ai.creatures[2] = &add; f.ai.context.attackers.value = {99, 2, 1};
      expect(f.use(), "valid Boss can follow unresolved and ordinary attacker entries"); }
    { Fixture f; f.bot.maxMana = f.bot.mana = 0;
      expect(!f.use() && !f.mem.lastPotionTry, "mana-less roles do not enter percentage fallback"); }
    for (bool channel : {false, true}) {
        Fixture f; f.bot.casting = !channel; f.bot.channeling = channel;
        uint32 const before = f.bot.mana;
        for (unsigned retry = 0; retry < 20; ++retry) {
            expect(!f.use(), "current cast or channel is retained");
            expect(f.bot.casting || f.bot.channeling, "blocked potion never clears cast slot");
            expect(!f.mem.lastPotionTry && !facts.snapshotCalls && !facts.useCalls,
                   "current cast consumes neither snapshot work nor three-second retry allowance");
        }
        expect(f.bot.mana == before && !sLog.successLogs, "casting produces no fake effect");
        f.bot.casting = f.bot.channeling = false;
        ++fixtureNow;
        expect(f.use(), "first free cast gap tries immediately without three-second artificial delay");
    }
    for (bool skillBudget : {false, true}) {
        Fixture f; f.ai.skillIssued = skillBudget; f.mem.castThisTick = !skillBudget;
        expect(!f.use() && !f.mem.lastPotionTry && !facts.useCalls,
               "an already issued frame skill consumes no potion retry allowance");
    }
    { Fixture f; f.bot.ready = false; uint32 const before = f.bot.mana;
      expect(!f.use(), "native shared item/category cooldown refuses use");
      expect(facts.readyCalls == 1 && !facts.checkCalls && !facts.useCalls,
             "native readiness is consulted before strict probe and supply execution");
      expect(f.bot.mana == before && !sLog.successLogs, "cooldown refusal never reports a success");
      ++fixtureNow; f.bot.ready = true;
      expect(!f.use() && facts.readyCalls == 1, "actual failed attempt retains existing three-second throttle");
      fixtureNow += 2;
      expect(f.use(), "native readiness permits retry at exactly three seconds"); }
    { Fixture f; facts.checkResult = SPELL_FAILED_NOT_READY;
      expect(!f.use() && facts.checkCalls == 1 && !facts.useCalls && !sLog.successLogs,
             "strict native admission failure does not report success"); }
    { Fixture f; facts.useReceipt = false; uint32 const before = f.bot.mana;
      expect(!f.use() && facts.useCalls == 1 && !sLog.successLogs && f.bot.mana == before,
             "item execution failure does not report success"); }
    { Fixture f; f.bot.casting = true;
      expect(!ai::potions::Use(&f.ai, ai::potions::Mana) && !facts.readyCalls && !facts.useCalls,
             "shared potion executor independently retains active casts"); }
    { Fixture f; Snapshot s; BuildSnapshot(&f.ai, &f.mem, s);
      expect(!UseManaPotion(&f.mem, s, -1.0, -1), "ordinary callers retain configured deficit threshold");
      expect(UseManaPotion(&f.mem, s, -1.0, 3000), "Boss override remains fixed even when configured threshold differs"); }
    { Fixture f; f.mem.configuredDeficit = 3000; f.deficit(3000); Snapshot s;
      BuildSnapshot(&f.ai, &f.mem, s);
      expect(!UseManaPotion(&f.mem, s, -1.0, -1), "existing generic deficit boundary remains strict"); }
    { Fixture f; f.bot.mana = 8000; Snapshot s; BuildSnapshot(&f.ai, &f.mem, s);
      expect(UseManaPotion(&f.mem, s, 40.0, -1), "existing explicit percentage override remains usable"); }
    std::cout << "PASS " << checks << " behavior assertions; real Boss selector and potion admission/execution wrappers\n";
}
