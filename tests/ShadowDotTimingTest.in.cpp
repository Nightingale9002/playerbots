// Marked functions are replaced verbatim with the current production source.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
using uint32 = uint32_t;
using uint8 = uint8_t;
using int32 = int32_t;
using ObjectGuid = unsigned;
using SpellEffectIndex = int;
constexpr int SPELLMOD_COOLDOWN = 1, MAX_EFFECT_INDEX = 3;
constexpr int SPELL_AURA_PERIODIC_DAMAGE = 6, CURRENT_CHANNELED_SPELL = 1, SPELL_STATE_CASTING = 1, SPELL_STATE_CHANNELING = 6;
// These are fixture identifiers, not game spell IDs.
constexpr uint32 SWP_LOW = 101, SWP_HIGH = 102, VT = 201, MB = 301;
// Mind Flay's real root is selected by the production helper; rank IDs remain fixtures.
constexpr uint32 FLAY = 15407, FLAY_RANK = 401;
enum class Spec { Unknown, Shadow, Affliction, Demonology, Destruction, Balance };
enum class ThreatLevel { Open };
enum class SpellCastResult { SPELL_FAILED_DONT_REPORT };
constexpr SpellCastResult SPELL_FAILED_DONT_REPORT = SpellCastResult::SPELL_FAILED_DONT_REPORT;
namespace ai { namespace dpsfsm { enum class TickResult { Decline, Acted, Hold }; } }
struct Player;
struct PlayerbotAI;
struct BotMem;
struct Snapshot;
namespace facts {
    uint32 now = 100000;
    int vtCastMs = 1500;
    std::map<std::string, double> parameters;
    bool hazard = false, cover = false, emergencyHeal = false, threat = false;
    std::vector<std::string> reasons;
}
struct WorldTimer {
    static uint32 getMSTime() { return facts::now; }
    static uint32 getMSTimeDiff(uint32 from, uint32 to) { return to - from; }
};
struct Modifier { uint32 periodictime = 3000; int m_auraname = SPELL_AURA_PERIODIC_DAMAGE; };
struct Aura {
    Modifier modifier;
    unsigned ticks = 0;
    Modifier* GetModifier() { return &modifier; }
    int GetAuraType() const { return SPELL_AURA_PERIODIC_DAMAGE; }
    unsigned GetAuraTicks() const { return ticks; }
};
struct SpellAuraHolder {
    int duration = 0;
    ObjectGuid caster = 0;
    Aura aura;
    int GetAuraDuration() const { return duration; }
    ObjectGuid GetCasterGuid() const { return caster; }
    Aura* GetAuraByEffectIndex(SpellEffectIndex index) { return index == 0 ? &aura : nullptr; }
};
struct Unit {
    ObjectGuid guid = 0;
    bool alive = true;
    std::multimap<uint32, SpellAuraHolder> auras;
    virtual ~Unit() = default;
    ObjectGuid GetObjectGuid() const { return guid; }
    bool IsAlive() const { return alive; }
    bool IsInWorld() const { return alive; }
    bool IsInMap(Unit*) const { return true; }
    char const* GetName() const { return "fixture-target"; }
    SpellAuraHolder* GetSpellAuraHolder(uint32 id) {
        auto it = auras.find(id);
        return it == auras.end() ? nullptr : &it->second;
    }
    SpellAuraHolder* GetSpellAuraHolder(uint32 id, ObjectGuid caster) {
        auto bounds = auras.equal_range(id);
        for (auto it = bounds.first; it != bounds.second; ++it)
            if (it->second.caster == caster) return &it->second;
        return nullptr;
    }
    void aura(uint32 id, ObjectGuid caster, int duration) {
        auras.emplace(id, SpellAuraHolder{duration, caster, {}});
    }
};
struct Map {
    std::map<ObjectGuid, Unit*> units;
    Unit* GetUnit(ObjectGuid guid) { return units.count(guid) ? units.at(guid) : nullptr; }
};
struct Player : Unit {
    Unit* victim = nullptr;
    Map map;
    std::map<std::string, uint32> learned;
    std::set<uint32> ready;
    struct Spell* channel = nullptr;
    Unit* GetVictim() { return victim; }
    Map* GetMap() { return &map; }
    void ApplySpellMod(uint32, int, int32&, bool) {}
    char const* GetName() { return "shadow-fixture"; }
    bool CanAttack(Unit* target) { return target && target != this; }
    struct Spell* GetCurrentSpell(int) { return channel; }
    void InterruptSpell(int, bool) { channel = nullptr; }
    bool HasSpell(uint32 id) {
        for (auto const& pair : learned) if (pair.second == id) return true;
        return false;
    }
};
struct PlayerbotAI {
    Player* bot;
    Player* GetBot() { return bot; }
    static bool IsHeal(Player*) { return false; }
    static bool IsHealSpell(struct SpellEntry const*) { return false; }
    bool CanCastSpell(uint32, Unit*, int, bool, void*, bool, bool, bool, SpellCastResult*) { return false; }
};
struct BotMem {
    int spBeat = 0;
    uint32 spBeatAt = 0, spMbReadyAt = 0;
    Spec spec = Spec::Shadow;
    unsigned spFlayTicks = 0;
    uint32 channelCheckAt = 0;
    int spWheelBeat = -1;
    char const* spBeatAct = "-";
    uint32 spDiagAt = 0, tickCount = 0;
};
struct Snapshot {
    Player* bot = nullptr;
    Unit* target = nullptr;
    bool singleTargetOnly = false;
    int pack30 = 3, engaged30 = 3;
    float dist = 20;
    bool casting = false;
    struct NearbyEnemy {
        ObjectGuid guid = 0;
        bool threatOpen = true, dotFull = false;
    };
    std::vector<NearbyEnemy> nearby;
};
struct SpellEntry { uint32 Id = 0, CategoryRecoveryTime = 6000; int duration = 15000; };
struct Spell {
    SpellEntry const* m_spellInfo = nullptr;
    struct Targets {
        Unit* target = nullptr;
        Unit* getUnitTarget() { return target; }
    } m_targets;
    int getState() const { return SPELL_STATE_CASTING; }
};
struct ServerFacade {
    std::map<uint32, SpellEntry> entries = {
        {SWP_LOW, {SWP_LOW, 0, 18000}}, {SWP_HIGH, {SWP_HIGH, 0, 18000}},
        {VT, {VT, 0, 15000}}, {MB, {MB, 6000, 0}}
        , {FLAY_RANK, {FLAY_RANK, 0, 3000}}
    };
    SpellEntry const* LookupSpellInfo(uint32 id) {
        return entries.count(id) ? &entries.at(id) : nullptr;
    }
} sServerFacade;
struct SpellMgr {
    uint32 GetFirstSpellInChain(uint32 id) {
        return id == SWP_HIGH ? SWP_LOW : id == FLAY_RANK ? FLAY : id;
    }
    uint32 GetNextSpellInChain(uint32 id) { return id == SWP_LOW ? SWP_HIGH : 0; }
} sSpellMgr;
int GetSpellDuration(SpellEntry const* entry) { return entry->duration; }
uint32 SpellId(PlayerbotAI*, Player* bot, BotMem*, char const* name, bool = true) {
    return bot->learned.count(name) ? bot->learned.at(name) : 0;
}
bool Ready(Player* bot, uint32 id) { return bot->ready.count(id); }
double TP(BotMem*, char const* name, double fallback) {
    return facts::parameters.count(name) ? facts::parameters.at(name) : fallback;
}
int CastMsWithMod(PlayerbotAI*, BotMem*, Snapshot&, char const*, int) { return facts::vtCastMs; }
bool KargathSingleTarget(Player*) { return false; }
void BuildSnapshot(PlayerbotAI* ai, BotMem*, Snapshot& snapshot, Unit* target) {
    snapshot.bot = ai->GetBot(); snapshot.target = target;
}
namespace aurahazard { bool Active(Player*) { return facts::hazard; } }
namespace partypos { bool CastCoverActive(Player*) { return facts::cover; } }
bool HasPendingEmergencyHeal(PlayerbotAI*) { return facts::emergencyHeal; }
struct AttackAction {
    static bool IsDamageArea(SpellEntry const*) { return false; }
    static bool WaitingForTankThreat(PlayerbotAI*, Player*, Unit*, SpellEntry const*) { return facts::threat; }
};
bool AdmittedAreaCast(Player*, Spell*, Unit*) { return true; }
bool UpgradeBlizzardChannel(PlayerbotAI*, BotMem*, Player*, Spell*) { return false; }
bool HealCastCovers(Player*, Spell*, Unit*) { return false; }
struct Logger {
    void outError(char const*, char const*, char const* reason, uint32, char const*) {
        facts::reasons.push_back(reason);
    }
    template<class... Args> void outError(char const*, Args...) {}
} sLog;
struct Cast { std::string name; ObjectGuid target; };
std::vector<Cast> casts;
bool TryCast(PlayerbotAI*, BotMem*, Snapshot& snapshot, char const* name, Unit* target) {
    if (!snapshot.bot->learned.count(name)) return false;
    if (!target) target = snapshot.target;
    casts.push_back({name, target->guid});
    return true;
}
bool ShadowDeathOk(PlayerbotAI*, BotMem*, Snapshot&) { return false; }
bool GcdActive(Player*, uint32) { return false; }

@AURA@
@WHEEL@
@CLOCK@
@MB_CD@
@PLAN@
namespace ai::dpsfsm::profiles {
struct DotProfile {
    char const* dots[3]; bool casterExclusive[3]; bool curseSlot[3];
    int count, maxTargets, minEngaged;
};
@PROFILE@
}
@SPREAD@
@MULTI@
@BEAT@
@CHANNEL_DUE@
@CHANNEL_REEVAL@

unsigned assertions = 0, failures = 0;
void check(bool condition, char const* message) {
    ++assertions;
    if (!condition) { ++failures; std::cerr << "FAIL " << message << '\n'; }
}
struct Fixture {
    Player bot, second;
    Unit focus, other, probe;
    PlayerbotAI ai{&bot}, secondAi{&second};
    BotMem mem, secondMem;
    Snapshot snapshot;
    Fixture() {
        facts::now = 100000; facts::vtCastMs = 1500; facts::parameters.clear(); casts.clear();
        facts::hazard = facts::cover = facts::emergencyHeal = facts::threat = false;
        facts::reasons.clear();
        bot.guid = 1; second.guid = 2; focus.guid = 10; other.guid = 11; probe.guid = 12;
        bot.learned = {{"shadow word: pain", SWP_HIGH}, {"vampiric touch", VT}};
        second.learned = bot.learned;
        bot.victim = &focus; second.victim = &focus;
        bot.map.units = {{focus.guid, &focus}, {other.guid, &other}, {probe.guid, &probe}};
        snapshot.bot = &bot; snapshot.target = &focus;
        snapshot.nearby = {{focus.guid, true, false}, {other.guid, true, false}, {probe.guid, true, false}};
    }
    void healthyFocus() {
        focus.aura(SWP_HIGH, bot.guid, 12000);
        focus.aura(VT, bot.guid, 10000);
    }
    Spell makeFlay(unsigned ticks = 0, bool own = true) {
        focus.aura(FLAY_RANK, own ? bot.guid : second.guid, 3000);
        focus.GetSpellAuraHolder(FLAY_RANK)->aura.ticks = ticks;
        return {sServerFacade.LookupSpellInfo(FLAY_RANK), {&focus}};
    }
};

int main() {
    {
        Fixture f;
        f.focus.aura(SWP_LOW, f.second.guid, 14000);
        f.focus.aura(SWP_HIGH, f.bot.guid, 2000);
        f.focus.aura(VT, f.second.guid, 10000);
        check(TargetAuraRemain(&f.ai, &f.bot, &f.mem, "shadow word: pain", &f.focus, true) == 2000,
              "own DoT duration ignores another caster, including another rank");
        check(TargetAuraRemain(&f.ai, &f.bot, &f.mem, "vampiric touch", &f.focus, true) == 0,
              "another priest's VT does not cover this priest");
        check(TargetAuraRemain(&f.ai, &f.bot, &f.mem, "shadow word: pain", &f.focus) == 14000,
              "default shared-debuff query retains previous any-caster behavior");
        check(TargetAuraRemain(&f.ai, &f.bot, &f.mem, "vampiric touch", nullptr, true) == 0,
              "missing target has no own DoT");
        ShadowWheel first, second;
        ShadowPlanBeat(&f.ai, &f.mem, f.snapshot, first);
        Snapshot other = f.snapshot; other.bot = &f.second;
        ShadowPlanBeat(&f.secondAi, &f.secondMem, other, second);
        check(first.vtRemain == 0 && first.vtDue, "first priest must apply its missing VT");
        check(second.vtRemain == 10000 && !second.vtDue, "second priest keeps its own healthy VT");
        check(first.swpRemain == 2000 && second.swpRemain == 14000,
              "each priest's scheduling uses its own SWP clock");
    }
    {
        Fixture f;
        f.focus.aura(VT, f.second.guid, 12000); f.focus.aura(VT, f.bot.guid, 1000);
        check(TargetAuraRemain(&f.ai, &f.bot, &f.mem, "vampiric touch", &f.focus, true) == 1000,
              "identical rank holders from two casters select the queried priest");
    }
    {
        Fixture f;
        f.bot.learned.erase("vampiric touch");
        ShadowWheel wheel;
        ShadowPlanBeat(&f.ai, &f.mem, f.snapshot, wheel);
        check(wheel.swpDue && !wheel.deferSwp,
              "unlearned VT cannot reserve the SWP expiration beat");
        check(!wheel.vtDue, "unlearned VT never becomes an executable action");
        f.snapshot.singleTargetOnly = true;
        check(TickShadowBeat(&f.ai, &f.mem, f.snapshot, ThreatLevel::Open, wheel)
                  == ai::dpsfsm::TickResult::Acted && casts.size() == 1
                  && casts[0].name == "shadow word: pain",
              "without VT talent the production beat actually applies SWP");
    }
    {
        Fixture f;
        f.bot.learned["mind blast"] = MB; f.bot.ready.insert(MB);
        ShadowWheel wheel;
        ShadowPlanBeat(&f.ai, &f.mem, f.snapshot, wheel);
        check(wheel.mbDue && wheel.deferVt && wheel.deferSwp,
              "ready Mind Blast retains priority over simultaneous DoT deadlines");
        check(TickShadowBeat(&f.ai, &f.mem, f.snapshot, ThreatLevel::Open, wheel)
                  == ai::dpsfsm::TickResult::Acted && casts.size() == 1
                  && casts[0].name == "mind blast",
              "the production beat casts Mind Blast first at simultaneous deadlines");
    }
    {
        Fixture f;
        f.focus.aura(SWP_LOW, f.bot.guid, 12000);
        f.focus.aura(VT, f.bot.guid, 2000);
        ShadowWheel wheel;
        ShadowPlanBeat(&f.ai, &f.mem, f.snapshot, wheel);
        check(wheel.swpRemain == 12000 && !wheel.swpDue, "own lower-rank SWP is recognized");
        check(!wheel.vtDue && wheel.vtBeats == 1, "VT at 2000ms is not clipped before its 1500ms cast window");
        f.focus.auras.clear(); f.focus.aura(SWP_HIGH, f.bot.guid, 1); f.focus.aura(VT, f.bot.guid, 1500);
        ShadowPlanBeat(&f.ai, &f.mem, f.snapshot, wheel);
        check(!wheel.swpDue && wheel.vtDue, "SWP must expire; VT becomes due one actual cast before expiry");
    }
    {
        Fixture f;
        f.focus.aura(VT, f.bot.guid, 12000);
        f.snapshot.target = &f.probe;
        check(ShadowMultiDot(&f.ai, &f.mem, f.snapshot) && casts.size() == 1
                  && casts[0].target == f.focus.guid && casts[0].name == "shadow word: pain",
              "multi-dot includes victim SWP even when the snapshot uses another AOE center");
    }
    {
        Fixture f;
        f.focus.aura(SWP_HIGH, f.bot.guid, 12000);
        f.focus.aura(VT, f.second.guid, 12000);
        check(ShadowMultiDot(&f.ai, &f.mem, f.snapshot) && casts.size() == 1
                  && casts[0].target == f.other.guid && casts[0].name == "shadow word: pain",
              "missing victim VT does not block the specialization's SWP pre-spread");
    }
    {
        Fixture f;
        f.focus.aura(SWP_HIGH, f.bot.guid, 12000);
        f.focus.aura(VT, f.bot.guid, 1500);
        check(ShadowMultiDot(&f.ai, &f.mem, f.snapshot) && casts.size() == 1
                  && casts[0].target == f.other.guid && casts[0].name == "shadow word: pain",
              "victim VT deadline belongs to the following single-target layer");
    }
    {
        Fixture f;
        f.healthyFocus();
        check(ShadowMultiDot(&f.ai, &f.mem, f.snapshot) && casts.size() == 1,
              "healthy victim still allows ordinary multidot");
        check(casts.size() == 1 && casts[0].target == f.other.guid && casts[0].name == "shadow word: pain",
              "ordinary multidot retains secondary-target SWP selection");
    }
    {
        Fixture f;
        f.healthyFocus(); f.other.aura(SWP_HIGH, f.second.guid, 12000);
        check(ShadowMultiDot(&f.ai, &f.mem, f.snapshot) && casts.size() == 1
                  && casts[0].target == f.other.guid && casts[0].name == "shadow word: pain",
              "secondary target also needs this priest's own SWP");
    }
    {
        Fixture f;
        f.bot.victim = nullptr; f.snapshot.target = &f.focus;
        check(ShadowMultiDot(&f.ai, &f.mem, f.snapshot) && casts.size() == 1
                  && casts[0].target == f.focus.guid,
              "engaged target list remains usable without an autoattack victim");
    }
    {
        Fixture f;
        f.healthyFocus(); f.snapshot.engaged30 = 1;
        check(!ShadowMultiDot(&f.ai, &f.mem, f.snapshot) && casts.empty(),
              "one engaged target never starts multi-target pre-spread");
    }
    {
        Fixture f;
        f.healthyFocus(); f.snapshot.engaged30 = 1;
        f.bot.learned["mind flay"] = FLAY_RANK; f.mem.spFlayTicks = 3;
        ShadowWheel wheel;
        ShadowPlanBeat(&f.ai, &f.mem, f.snapshot, wheel);
        check(TickShadowBeat(&f.ai, &f.mem, f.snapshot, ThreatLevel::Open, wheel)
                  == ai::dpsfsm::TickResult::Acted && f.mem.spFlayTicks == 0,
              "a successful new Mind Flay resets ticks from the previous channel");
        check(casts.size() == 1 && casts[0].name == "mind flay",
              "the production beat actually starts the next filler channel");
    }
    {
        Fixture f;
        Spell flay = f.makeFlay();
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "an overdue DoT cannot cancel Mind Flay before its first landed tick");
        f.focus.GetSpellAuraHolder(FLAY_RANK)->aura.ticks = 1;
        check(ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "a landed Mind Flay tick allows maintenance of expired SWP");
        check(f.mem.spFlayTicks == 1, "landed Mind Flay tick is recorded once");
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "the interval before the next damage tick cannot cancel again");
    }
    {
        Fixture f;
        f.focus.aura(SWP_HIGH, f.bot.guid, 10000); f.focus.aura(VT, f.bot.guid, 2000);
        Spell flay = f.makeFlay(1);
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "a tick with 2000ms VT remaining cannot refresh it early");
        f.focus.GetSpellAuraHolder(VT)->duration = 1000;
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "VT becoming due between damage ticks preserves the next tick");
        f.focus.GetSpellAuraHolder(FLAY_RANK)->aura.ticks = 2;
        check(ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "the next landed tick yields when VT's actual cast window is due");
    }
    {
        Fixture f;
        f.focus.aura(SWP_HIGH, f.bot.guid, 1); f.focus.aura(VT, f.bot.guid, 10000);
        Spell flay = f.makeFlay(1);
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "one millisecond of SWP remaining still prevents early clipping");
    }
    {
        Fixture f;
        Spell flay = f.makeFlay(1, false);
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "another priest's channel aura cannot authorize clipping this cast");
    }
    {
        Fixture f;
        Spell flay = f.makeFlay(1);
        f.focus.GetSpellAuraHolder(FLAY_RANK)->aura.modifier.m_auraname = 0;
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "non-damage channel aura effects cannot supply a landed damage tick");
    }
    {
        Fixture f;
        Spell flay = f.makeFlay(1); f.mem.spec = Spec::Unknown;
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "other specializations do not gain shadow channel clipping");
        f.mem.spec = Spec::Shadow; flay.m_spellInfo = sServerFacade.LookupSpellInfo(VT);
        check(!ShadowChannelDotDue(&f.ai, &f.mem, &f.bot, &flay),
              "a different channeled spell is not treated as Mind Flay");
    }
    {
        Fixture f;
        Spell flay = f.makeFlay(1); f.bot.channel = &flay;
        f.mem.channelCheckAt = facts::now - 20;
        check(TickChannelReeval(&f.ai, &f.mem) && f.bot.channel == nullptr,
              "due DoT maintenance cuts at a landed tick despite generic one-second throttle");
        check(facts::reasons.size() == 1 && facts::reasons[0] == "shadow-dot-due",
              "production channel reevaluation reports the actual maintenance reason");
    }
    {
        Fixture f;
        f.healthyFocus(); Spell flay = f.makeFlay(); f.bot.channel = &flay; facts::hazard = true;
        check(TickChannelReeval(&f.ai, &f.mem) && f.bot.channel == nullptr,
              "hazard still cancels a channel before its first damage tick");
        check(facts::reasons.size() == 1 && facts::reasons[0] == "in-hazard",
              "existing hazard cancellation reason is preserved");
    }
    {
        Fixture f;
        Spell flay = f.makeFlay(1); f.bot.channel = &flay; facts::hazard = true;
        check(TickChannelReeval(&f.ai, &f.mem) && f.bot.channel == nullptr,
              "hazard and overdue DoT together still cancel the channel");
        check(facts::reasons.size() == 1 && facts::reasons[0] == "in-hazard",
              "hazard retains priority when maintenance is also due");
    }
    std::cout << (failures ? "FAIL " : "PASS ") << assertions << " shadow DoT behavior assertions; failures=" << failures << '\n';
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
