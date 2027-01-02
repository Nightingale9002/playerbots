#pragma once
#include "playerbot/BossBurstPolicy.h"

#include "playerbot/playerbot.h"

#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/HazardModel.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/BotMovement.h"
#include "Movement/MoveSplineInit.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include "playerbot/EncounterPullCountdown.h"
#include "Combat/HostileRefManager.h"
#include "Spells/Spell.h"

#include "playerbot/encounters/maulgar/state_store.h"

namespace ai::maulgar
{
    constexpr uint32 MapId=565, Leader=18831;
    std::set<uint32> const& CouncilEntries();
    encountergroup::ReadyDuties BuildReadyDuties(std::vector<encountergroup::ReadyMember> roster);
}

namespace ai::maulgaropening { struct Opening; }

namespace ai::maulgarmovement {

    using Point = G3D::Vector3;

    void UpdateOffTanks(Player* scope, encountergroup::Plan& plan, Creature* olm);


    // [统一危险模型 2026-11-20 补课] 莫加尔原先自建了一套 Hazard（2D 圆 + 正面半平面 +
    // 线段相交），与 HazardModel 重复。现在统一使用 hazard::Hazard：来源、半径、角色豁免
    // 与点判定都走 HazardModel；莫加尔只保留“哪些技能要造危险”的清单和路径采样检查。
    using Hazard = hazard::Hazard;

struct RangedStaging
    {
        float maximum=0,minimum=0,mdMaximum=0,mdMinimum=0;
        uint32 spell=0,followSpell=0;
    };

struct Preparation
    {
        encountergroup::Plan plan;
        std::map<unsigned,Point> goals;
        std::map<unsigned,Point> firingGoals;
        Point raidAnchor;
        ObjectGuid target,driver;
        uint32 refreshed=0, lastWaitReport=0;
        std::uint64_t generation=0;
        bool solved=false,pendingObserved=false,opening=false;
        std::shared_ptr<maulgaropening::Opening> coordinator;
        std::uint64_t dutyGeneration=0;
    };


    using PreparationAccess=maulgarstate::Store<Preparation>::Access;

    bool Preparing(Player* bot);
    bool Opening(Player* bot);
    Creature* Boss(Player* bot,uint32 entry);
// 法术有效半径：取该法术所有 effect 的 DBC 半径最大值（统一口径，不再只看
    // effect0），再加莫加尔原有的 bot 身位与 2 码余量。Hazard.radius 的约定是
    // “含 bot 身位、不含固定余量”，所以构造 GroundAoe/SelfAuraAoe 时要把
    // HAZARD_MARGIN 扣回去，Reach() 会补上。
    float SpellRadius(uint32 spell);
    float Radius(Player* bot,uint32 spell);
    Hazard SpellHazard(WorldObject* source,hazard::HazardKind kind,uint32 spell,float radius);
    std::vector<Hazard> IdleHazards(Player* bot);
    std::vector<Hazard> CombatHazards(Player* bot);
    std::vector<Hazard> Hazards(Player* bot);
// 路径安全：统一由 hazard::HazardBlocks() 判定，沿路径按 0.5 码采样。
    // 保留原语义：起点已在危险内时只允许向外离开，且离开后不得再次进入。
    bool Safe(Player* bot,std::vector<Hazard> const& hazards,Movement::PointsArray const& path);
    Movement::PointsArray Remaining(Player* bot);
    void TraceRoute(Player* bot,char const* phase);
    bool RouteAroundHazards(Player* bot,std::vector<Hazard> const& hazards,Movement::PointsArray& path);
    bool PreparationRoute(Player* bot,Point const& goal,std::vector<Hazard> const& hazards,Movement::PointsArray& route);
    bool MisdirectionRanges(Player* hunter,Creature* target,Player* receiver,RangedStaging& ranges);
// Receiving anchors and the timed opener must prove the same firing point,
    // full boss approach coverage and complete route before anyone precasts.
    bool RangedStagingRoute(Player* bot,Creature* target,RangedStaging const& ranges,
        Player* receiver,Point const& tankPoint,Movement::PointsArray& bestPath,bool stationary=false);
// Only complete native paths (including navmesh-generated detours) reach
    // this helper. MovePath's waypoint generator drops that provenance and
    // navigates every segment again, which can truncate an admitted route.
    bool LaunchStagingRoute(Player* bot,Movement::PointsArray const& route);
    maulgarstate::Store<Preparation>& Preparations();
    maulgarstate::Key PreparationScope(Player* bot);
    PreparationAccess FindPreparation(Player* bot);
    bool PreparationTarget(Unit* target);
    PreparationAccess CurrentPreparation(Player* bot);
    bool Prepare(Player* driver,Unit* target);
    bool TickPreparation(PlayerbotAI* ai,bool& moving);

} // ai::maulgarmovement

namespace ai::maulgaropening {

    using maulgarmovement::Point;


    struct Step
    {
        uint32 entry=0,spell=0,followSpell=0,moveMs=0,castMs=0,flightMs=0,contactMs=0,begin=0;
        Movement::PointsArray path;
        bool tank=false,moved=false,sent=false;
        char const* wait="not-checked";
    };


    struct Opening
    {
        ObjectGuid driver;
        std::map<unsigned,Step> steps;
        std::map<unsigned,uint32> tanks; // receivers are not additional pull casters
        std::map<unsigned,unsigned> misdirection; // hunter -> physical tank
        std::map<unsigned,uint32> mdExpires,mdCharges;
        std::map<unsigned,uint32> entered;
        std::uint64_t token=0;
        uint32 started=0,mage=0,mageCombatAt=0,mageEntered=0,mageLaunched=0;
        uint32 pulseCount=0,lastPulse=0,traceAt=0;
        uint32 countdownUntil=0;
        bool planned=false,positioned=false,scheduled=false,finished=false,failed=false,mageFirst=true,reported=false,emitting=false;
        // 真人法坦没有 bot step；其实际施法/进战事件仍是 bot 起手的释放条件。
        bool mageExternal=false;
        unsigned emitter=0;
    };


    class OpeningAccess
    {
        maulgarmovement::PreparationAccess preparation;
        std::shared_ptr<Opening> opening;
    public:
        OpeningAccess()=default;
        explicit OpeningAccess(maulgarmovement::PreparationAccess value):
            preparation(std::move(value)),opening(preparation->coordinator) {}
        explicit operator bool() const {return bool(opening);}
        Opening* operator->() const {return opening.get();}
        Opening& operator*() const {return *opening;}
    };

    void Finish(Player* scope,Opening& state,char const* reason);
    OpeningAccess Current(Player* bot);
    bool WaitingForMage(Opening const& state,unsigned guid);
    void ReleaseMage(Opening& state,uint32 now);
    void NativeSpellLaunched(Unit* caster,SpellEntry const* spell,Unit* target);
    void NativeCombatStart(Unit* unit,Unit* enemy);
    Player* Member(Player* driver,unsigned guid);
    bool Salvation(SpellEntry const* spell);
    bool CancelSalvation(Player* member);
    bool Reserved(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target);
    bool AllowsAttack(Player* bot,Unit* caster,Unit* target);
    bool AllowsSpell(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target);
    float PathLength(Movement::PointsArray const& path);
    bool PlanStep(Player* bot,uint32 entry,bool tank,Step& step,bool stationary=false);
    void TraceState(Player* scope,Opening const& state,char const* phase);
    void Pulse(Unit& owner,std::uint64_t token);
    void Schedule(Player* driver,std::uint64_t token);
    bool Cast(Player* bot,Opening& state,uint32 spell,Unit* target,SpellCastResult* checkResult=nullptr);
    bool Start(Player* driver);
    bool OwnsAI(PlayerbotAI* ai);

} // ai::maulgaropening

namespace ai::maulgartarget {

    // These two ranged tanks must not be joined by melee or hunter pets.
    bool Allows(unsigned map, unsigned entry, bool melee, bool hunterPet);

} // ai::maulgartarget

namespace ai::maulgarcontrol {

    // Olm the Summoner's Wild Fel Stalkers are demons and belong to the warlock's
    // Banish for the whole encounter. The Maulgar plan has no control owner for
    // them, so the encounter itself names the banish as an assigned control duty;
    // otherwise the boss-focus damage path never runs the generic CC layer.
    bool Banishable(Unit* target);
    bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    Unit* FelStalkerToBanish(Player* bot);

} // ai::maulgarcontrol

namespace ai::maulgarmovement
{
    bool Blindeye(Unit const* target);
    bool CurseDuty(Player* bot, Unit* target);
    Unit* ShieldBurstTarget(Player* bot);
    bool PrioritizeFullHealth(Player* bot, Unit* target);
    bool TickMagePosition(PlayerbotAI* ai, encounterposition::Result& result);
    bool TickTankHealerPosition(PlayerbotAI* ai, encounterposition::Result& result);
    bool TickWhirlwind(PlayerbotAI* ai, std::function<void()> const& survival);
    bool TickFront(PlayerbotAI* ai);
    struct ShieldRequest { char const* name = nullptr; Unit* recipient = nullptr; Unit* target = nullptr; uint32 spell = 0; };
    using ShieldSpell = std::function<uint32(char const*)>;
    using ShieldReady = std::function<bool(uint32)>;
    using ShieldAura = std::function<int32(char const*)>;
    bool ShieldAction(PlayerbotAI* ai, ShieldRequest& request, ShieldSpell const& spell,
        ShieldReady const& ready, ShieldAura const& remains);
    void NoteShield(Player* bot, ShieldRequest const& request);
}

namespace ai::maulgarmovement
{
    bool TryShieldBurst(PlayerbotAI* ai, bossburst::Actions const& actions);
}

namespace ai::maulgarmovement { void NoteHealRejected(Player* bot, Unit* target, uint32 spell, uint32 result); }
