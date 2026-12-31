
#include "playerbot/playerbot.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/EncounterPullCountdown.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/strategy/PassiveMultiplier.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/CombatMovementState.h"
#include "PullStrategy.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/SpellTargetAdmission.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Movement/MoveSpline.h"
#include <sstream>

using namespace ai;

class PullStrategyActionNodeFactory : public NamedObjectFactory<ActionNode>
{
public:
    PullStrategyActionNodeFactory()
    {
        creators["pull start"] = &pull_start;
    }

private:
    static ActionNode* pull_start(PlayerbotAI* ai)
    {
        return new ActionNode("pull start",
            /*P*/ NULL,
            /*A*/ NULL,
            /*C*/ NextAction::array(0, new NextAction("pull action", ACTION_NORMAL), NULL));
    }
};

PullStrategy::PullStrategy(PlayerbotAI* ai, std::string pullAction, std::string prePullAction)
: Strategy(ai)
, pullActionName(pullAction)
, preActionName(prePullAction)
, pendingToStart(false)
, pullStartTime(0)
, petReactState(REACT_DEFENSIVE)
, petReactStateSaved(false)
{
    actionNodeFactories.Add(std::make_unique<PullStrategyActionNodeFactory>());

    if (!ai->GetBot())
        return;
}

bool PullStrategy::IsCloseBossPull(Unit* target) const
{
    return openingMode == OpeningMode::Automatic && IsBossOpening(target);
}

bool PullStrategy::IsBossOpening(Unit* target) const
{
    Player* bot = ai->GetBot();
    if (!target) target = GetTarget();
    return bot && ai->IsTank(bot) && bot->GetMap() && bot->GetMap()->IsDungeon()
        && target && partypos::IsBossLike(target);
}

std::string PullStrategy::GetPullActionName() const
{
    Player* bot = ai->GetBot();
    Unit* target = GetTarget();
    if (!target && manualPullTarget) target = ai->GetUnit(manualPullTarget);
    if (hydross::WalkInOpening(bot, target)) return "melee";
    if (openingMode == OpeningMode::Push)
    {
        switch (ai->GetBot()->getClass())
        {
            case CLASS_WARRIOR: return "charge";
            case CLASS_DRUID:
#ifdef MANGOSBOT_TWO
                return "feral charge - bear";
#else
                return "feral charge";
#endif
            case CLASS_PALADIN:
#ifdef MANGOSBOT_TWO
                return "judgement of light";
#else
                return "judgement";
#endif
            default: return "";
        }
    }
    if (IsCloseBossPull() && bot->getClass() == CLASS_WARRIOR && !alar::OpeningTank(bot, target))
    {
        Player* bot = ai->GetBot();
        Unit* target = GetTarget();
        if (!bot->IsInCombat() && target && bot->GetDistance(target) >= 8.0f && ai->HasSpell("charge")
            && (!bot->HasAura(2457) || ai->CanCastSpell("charge", target, 1, nullptr, true))) return "charge";
        return "melee";
    }
    std::string modPullActionName = pullActionName;

    // Select without CheckCast: target admission calls GetSpellName itself.
    // Once emission starts, keep the chosen spell despite its new cooldown.
    if (target && target->GetObjectGuid() == openingSpellTarget && !openingSpell.empty())
        return openingSpell;
    // Use the single-target seal/judgement opener when helpers need protection.
    if (bot->getClass() == CLASS_PALADIN && malacrass::SingleTargetOpening(bot, target))
        return "judgement";
    if (bot->getClass() == CLASS_PALADIN && ai->IsTank(bot) && target
        && (target->GetCreatureType() == CREATURE_TYPE_UNDEAD || target->GetCreatureType() == CREATURE_TYPE_DEMON)
        && ai->HasSpell("exorcism"))
    {
        uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "exorcism")->Get();
        SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
        if (spell && bot->IsSpellReady(id)
            && bot->GetPower(POWER_MANA) >= Spell::CalculatePowerCost(spell, bot)) return "exorcism";
    }

    // Select the faerie fire based on druid strategy
    if (ai->GetBot()->getClass() == CLASS_DRUID)
    {
        if (modPullActionName == "faerie fire")
        {
            if (ai->HasSpell("faerie fire (feral)") && (ai->HasStrategy("tank feral", BotState::BOT_STATE_COMBAT) || ai->HasStrategy("dps feral", BotState::BOT_STATE_COMBAT)))
            {
                modPullActionName = "faerie fire (feral)";
            }
        }
    }

    return modPullActionName;
}

std::string PullStrategy::GetSpellName() const
{
    std::string spellName = GetPullActionName();
    // Match range and reach prerequisites to the equipped ranged weapon.
    // GetPullActionName() remains unchanged: execution still tries throw, then shoot.
    if (spellName == "throw")
    {
        const Item* weapon = ai->GetBot()->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        if (weapon && weapon->GetProto())
        {
            switch (weapon->GetProto()->SubClass)
            {
                case ITEM_SUBCLASS_WEAPON_GUN:
                case ITEM_SUBCLASS_WEAPON_BOW:
                case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                    spellName = "shoot";
                    break;
                default:
                    break;
            }
        }
    }
    if (spellName == "shoot")
    {
        const Item* equippedWeapon = ai->GetBot()->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        if (equippedWeapon)
        {
            const ItemPrototype* itemPrototype = equippedWeapon->GetProto();
            if (itemPrototype)
            {
                switch (itemPrototype->SubClass)
                {
#ifdef MANGOSBOT_ZERO
                    case ITEM_SUBCLASS_WEAPON_GUN:
                    {
                        spellName += " gun";
                        break;
                    }

                    case ITEM_SUBCLASS_WEAPON_BOW:
                    {
                        spellName += " bow";
                        break;
                    }

                    case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                    {
                        spellName += " crossbow";
                        break;
                    }
#endif
                    case ITEM_SUBCLASS_WEAPON_THROWN:
                    {
                        spellName = "throw";
                        break;
                    }

                    default: break;
                }
            }
        }
    }

    return spellName;
}

float PullStrategy::GetRange() const
{
    if (IsCloseBossPull() && !alar::OpeningTank(ai->GetBot(), GetTarget()))
    {
        std::string const action = GetPullActionName();
        if (action == "charge") return 12.0f;
        if (action == "melee") return 1.5f;
        return 8.0f;
    }
    float range;

    // Try to get the pull action range
    if (ai->GetSpellRange(GetSpellName(), &range))
    {
        range -= CONTACT_DISTANCE;
    }
    else
    {
        // Set the default range if the range was not found
        range = (pullActionName == "shoot") ? ai->GetRange("shoot") : ai->GetRange("spell");
    }

    return range;
}

bool PullStrategy::UsesMeleeFallback(Unit* target) const
{
    if (openingMode != OpeningMode::Ranged || !target || target != GetTarget())
        return false;
    float maximum = 0.0f, minimum = 0.0f;
    return ai->GetSpellRange(GetSpellName(), &maximum, &minimum, target)
        && maximum > 0.0f && minimum > 0.0f
        && ai->GetBot()->GetDistance(target, true, DIST_CALC_NONE) < minimum * minimum;
}

std::string PullStrategy::GetPreActionName() const
{
    if (UsesMeleeFallback(GetTarget())) return "";
    if (GetPullActionName() == "exorcism") return "";
    if (openingMode == OpeningMode::Push && ai->GetBot()->getClass() == CLASS_WARRIOR)
        return ai->GetBot()->GetShapeshiftForm() == FORM_BATTLESTANCE ? "" : "battle stance";
    if (ai->GetBot()->getClass() == CLASS_PALADIN
        && (openingMode == OpeningMode::Push || GetPullActionName() == "judgement"))
    {
        // Push uses Judgement even when this strategy was created for Avenger's
        // Shield (which has no seal pre-action). An existing seal is sufficient.
        return ai->HasAnyAuraOf(ai->GetBot(), "seal of righteousness", "seal of wisdom",
            "seal of command", "seal of blood", "seal of vengeance", "seal of the crusader",
            "seal of justice", "seal of light", NULL) ? "" : "seal of righteousness";
    }
    if (IsCloseBossPull() && ai->GetBot()->getClass() == CLASS_WARRIOR)
        return GetPullActionName() == "charge" ? "battle stance" : "defensive stance";
    std::string modPullActionName = preActionName;

    // Select the faerie fire based on druid strategy
    if (ai->GetBot()->getClass() == CLASS_DRUID)
    {
        if (modPullActionName == "dire bear form")
        {
            // [2026-12-09 站长口径] 熊T开怪前置必须确保变熊：不在熊/巨熊形态就先变熊，
            //   开拉法术是 faerie fire（熊/猫版）也不能省掉形态，否则会以人形开怪。
            ShapeshiftForm const form = ai->GetBot()->GetShapeshiftForm();
            if (form == FORM_BEAR || form == FORM_DIREBEAR)
                modPullActionName.clear();
        }
    }

    return modPullActionName;
}

void PullStrategy::InitCombatTriggers(std::list<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode(
        "pull approach",
        NextAction::array(0, new NextAction("reach pull", ACTION_MOVE + 1), NULL)));
    triggers.push_back(new TriggerNode(
        "pull start",
        NextAction::array(0, new NextAction("pull start", ACTION_MOVE), new NextAction("pull action", ACTION_MOVE), NULL)));

    triggers.push_back(new TriggerNode(
        "pull end",
        NextAction::array(0, new NextAction("pull end", ACTION_MOVE + 2), NULL)));
}

void PullStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    InitCombatTriggers(triggers);
}

void PullStrategy::InitCombatMultipliers(std::list<Multiplier*>& multipliers)
{
    multipliers.push_back(new PullMultiplier(ai));
}

void PullStrategy::InitNonCombatMultipliers(std::list<Multiplier*>& multipliers)
{
    InitCombatMultipliers(multipliers);
}

PullStrategy* PullStrategy::Get(PlayerbotAI* ai)
{
    return ai ? ai->GetStrategy<PullStrategy>("pull", BotState::BOT_STATE_COMBAT) : nullptr;
}

Unit* PullStrategy::GetTarget() const
{
    AiObjectContext* context = ai->GetAiObjectContext();
    return ai->GetUnit(AI_VALUE(ObjectGuid, "pull target"));
}

void PullStrategy::SetTarget(Unit* target)
{
    AiObjectContext* context = ai->GetAiObjectContext();
    SET_AI_VALUE(ObjectGuid, "pull target", target ? target->GetObjectGuid() : ObjectGuid());
}

bool PullStrategy::CanDoPullAction(Unit* target)
{
    if (IsCloseBossPull(target)) return target->IsAlive() && target->IsInWorld() && target->IsInMap(ai->GetBot());
    // Check whether this pull path is applicable; callers may still move into range or LOS.
    bool const hasRangedWeapon =
        ai->GetBot()->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED) != nullptr;
    if (ai->GetBot()->getClass() != CLASS_DRUID && ai->GetBot()->getClass() != CLASS_PALADIN &&
        !hasRangedWeapon)
        return false;

    bool canPull = false;
    const std::string& pullAction = GetPullActionName();
    if (!pullAction.empty())
    {
        Unit* previousTarget = GetTarget();
        SetTarget(target);
        canPull = ai->CanDoSpecificAction("pull action", true, false);
        if (!canPull && hasRangedWeapon && pullAction != "shoot")
            canPull = ai->CanDoSpecificAction("shoot", true, false);
        SetTarget(previousTarget);
    }
    return canPull;
}

bool PullStrategy::CanCastPullAction(Unit* target)
{
    if (IsCloseBossPull(target) && !alar::OpeningTank(ai->GetBot(), target)) return target->IsAlive() && target->IsInWorld()
        && target->IsInMap(ai->GetBot()) && ai->GetBot()->IsWithinLOSInMap(target, true)
        && ai->GetBot()->CanReachWithMeleeAttack(target);
    bool const hasRangedWeapon =
        ai->GetBot()->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED) != nullptr;
    if (ai->GetBot()->getClass() != CLASS_DRUID && ai->GetBot()->getClass() != CLASS_PALADIN &&
        !hasRangedWeapon)
        return false;

    const std::string& pullAction = GetPullActionName();
    if (pullAction.empty())
        return false;

    Unit* previousTarget = GetTarget();
    SetTarget(target);
    // PullAction::isPossible checks the actual spell state and its configured shoot fallback.
    bool const canCast = ai->CanDoSpecificAction("pull action", true, true);
    SetTarget(previousTarget);
    return canCast;
}


// Unthrottled state transitions, separate from the unchanged legacy TracePull policy.
static void TraceAdmissionPullState(PlayerbotAI* ai, char const* event, ObjectGuid oldTarget,
    bool oldPending, time_t oldStart, bool pending, time_t start, int reset = -1)
{
    if (!PlayerbotAI::PullAdmissionTraceEnabled()) return;
    AiObjectContext* context = ai->GetAiObjectContext();
    ObjectGuid const target = AI_VALUE(ObjectGuid, "pull target");
    uint64 const seq = ai->TracePullAdmission(event);
    sLog.outError("[PB-PULLSTATE] bot=%u seq=" UI64FMTD " traceId=" UI64FMTD " event=%s oldTarget=" UI64FMTD " newTarget=" UI64FMTD " pending=%d->%d startTime=" UI64FMTD "->" UI64FMTD " reset=%d",
        ai->GetBot()->GetGUIDLow(), seq, ai->GetPullAdmissionTraceId(), event,
        oldTarget.GetRawValue(), target.GetRawValue(), int(oldPending), int(pending), uint64(oldStart), uint64(start), reset);
}

void PullStrategy::BeginFeedback(Player* requester, Unit* target)
{
    ClearFeedback();
    if (requester && requester->isRealPlayer())
    {
        feedbackRequester = requester->GetObjectGuid();
        feedbackTarget = target ? target->GetObjectGuid() : ObjectGuid();
    }
}

void PullStrategy::AllowManualPull(Unit* target, Player* requester, OpeningMode mode)
{
    ClearManualPull();
    Player* bot = ai->GetBot();
    if (target && ai->IsTank(bot) && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot))
    {
        ++playerPullCommandId;
        manualPullTarget = target->GetObjectGuid();
        manualPullAt = time(0);
        openingMode = mode;
        if (requester)
            manualPullRequester = requester->GetObjectGuid();
    }
}

void PullStrategy::ClearManualPull()
{
    openingSpell.clear();
    openingSpellTarget.Clear();
    dpsfsm::CancelCombatPush(ai);
    Player* bot = ai->GetBot();
    // A cleared manual pull must also release the movement lease it took. Leaving
    // ManualPull active blocks the next manual order (both intents use 110).
    bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPull);
    auto& st = ai::combatmovement::StateOf(bot);
    if (playerPullback || st.manualPullbackUntil)
    {
        playerPullback = false;
        st.manualPullbackUntil = 0;
        st.manualPullbackHeld.clear();
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPullback);
    }
    manualPullTarget.Clear();
    manualPullAt = 0;
    controlWaitAt = 0;
    manualPullRequester.Clear();
    acceptedPlayerPull = false;
    manualPullSpline = 0;
    manualPullDiagnosticAt = manualPullNoticeAt = 0;
    playerPullbackReturning = false;
    playerPullbackTrail.Clear();
    openingMode = OpeningMode::Automatic;
}

void PullStrategy::RequestPlayerPullback()
{
    Player* bot = ai->GetBot();
    playerPullback = true;
    playerPullbackReturning = false;
    playerPullbackMap = bot->GetMapId();
    playerPullbackInstance = bot->GetInstanceId();
    playerPullbackTrail.Begin({bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()});
}

void PullStrategy::RecordPlayerPullbackPath()
{
    if (!playerPullback || playerPullbackReturning) return;
    Player* bot = ai->GetBot();
    if (!bot->IsInWorld() || bot->IsBeingTeleported() || bot->GetTransport()
        || bot->GetMapId() != playerPullbackMap || bot->GetInstanceId() != playerPullbackInstance)
    {
        playerPullbackTrail.Clear();
        return;
    }
    auto const& movement = *bot->movespline;
    if (!movement.Initialized() || movement.isCyclic()) return;
    auto& motion = *bot->GetMotionMaster();
    bool const manualSpline = manualPullSpline && manualPullSpline == movement.GetId()
        && motion.OwnsBotMovement(MovementOwner::ManualPull);
    bool const targetChase = !movement.Finalized()
        && motion.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE
        && sServerFacade.GetChaseTarget(bot) == GetTarget();
    if (!manualSpline && !targetChase) return;
    auto const& spline = movement._Spline();
    std::vector<pullback::Point> path;
    for (int i = spline.first(); i <= spline.last(); ++i)
    {
        auto const& point = spline.getPoint(i);
        path.push_back({point.x, point.y, point.z});
    }
    playerPullbackTrail.Observe(movement.GetId(), path,
        std::size_t(std::max(0, movement.GetRawPathIndex() - spline.first())));
}

bool PullStrategy::GetPlayerPullbackReturnPath(std::vector<pullback::Point>& route)
{
    Player* bot = ai->GetBot();
    return playerPullbackReturning && playerPullback
        && playerPullbackTrail.ReturnPath({bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()}, route);
}

bool PullStrategy::IsManualPullTarget(Unit* target) const
{
    Player* bot = ai->GetBot();
    return target && manualPullTarget == target->GetObjectGuid() && manualPullAt
        && (HasPendingManualPull() || time(0) - manualPullAt < GetMaxPullTime())
        && ai->IsTank(bot) && bot->IsAlive()
        && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot);
}

bool PullStrategy::HasAcceptedPlayerPull() const
{
    return acceptedPlayerPull && IsManualPullTarget(GetTarget());
}

// Called only at the actual firing point. Gating ReachPullAction would
// strand both the tank and the controllers at the start of a long approach.
bool PullStrategy::WaitForOpeningControllers(Unit* primary)
{
    Player* tank = ai->GetBot();
    Group* group = tank->GetGroup();
    if (!group || !HasPendingManualPull() || !IsManualPullTarget(primary)
        || tank->IsInCombat() || primary->IsInCombat()) return false;
    // This boss has explicit helper assignments before combat. Use the
    // same bounded wait at firing range as a marked pack.
    if (IsBossOpening(primary) && !(primary->GetMapId() == malacrass::MapId
        && primary->GetEntry() == malacrass::Boss)) return false;
    uint32 const now = WorldTimer::getMSTime();
    // A stale mark or an unreachable controller must not lock a manual pull.
    if (controlWaitAt && WorldTimer::getMSTimeDiff(controlWaitAt, now) >= 2500) return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (!member || member == tank || !member->IsAlive() || !member->IsInWorld()
            || member->isRealPlayer() || !member->IsInMap(tank) || member->HasCharmer()) continue;
        Unit* mark = PossibleAttackTargetsValue::OpeningMark(member, primary);
        if (!mark || (member->IsWithinDistInMap(mark, 30.0f) && member->IsWithinLOSInMap(mark, true)))
            continue;
        if (!controlWaitAt) controlWaitAt = now ? now : 1;
        if (tank->IsMoving()) ai->StopMoving();
        member->GetPlayerbotAI()->WakeForManualCommand();
        return true;
    }
    return false;
}

char const* PullStrategy::GetManualPullFailure() const
{
    if (!HasPendingManualPull())
        return nullptr;
    Player* bot = ai->GetBot();
    Unit* target = GetTarget();
    if (!bot->IsAlive() || !target || !target->IsAlive() || !target->IsInWorld()
        || !target->IsInMap(bot) || !bot->CanAttackSpell(target)
        || (target->GetTypeId() == TYPEID_UNIT && target->GetCombatManager().IsInEvadeMode()))
        return "目标或自身状态已失效";
    return nullptr;
}

bool PullStrategy::RefreshManualPullOpener()
{
    if (!HasPendingManualPull()) return true;
    if (GetManualPullFailure()) return false;
    if (openingMode == OpeningMode::Push || UsesMeleeFallback(GetTarget())) return true;
    Player* bot = ai->GetBot();
    Unit* target = GetTarget();
    std::string const name = GetSpellName();
    uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
    SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
    if (!spell) return true; // Non-spell openers retain their existing action path.
    uint32 own = 0, category = 0, gcd = 0;
    bool permanent = false;
    bot->GetCooldownRemainingMs(*spell, own, category, gcd, permanent);
    if (own || category || gcd || permanent)
        ReportManualPullSpellFailure(name, target, SPELL_FAILED_NOT_READY, -1);
    return true;
}

void PullStrategy::ReportManualPullSpellFailure(std::string const& name, Unit* target, SpellCastResult result, int area,
    char const* waitReason)
{
    if (!HasPendingManualPull() || !target) return;
    uint32 const now = WorldTimer::getMSTime();
    if (manualPullDiagnosticAt && WorldTimer::getMSTimeDiff(manualPullDiagnosticAt, now) < 2000) return;
    manualPullDiagnosticAt = now ? now : 1;
    Player* bot = ai->GetBot();
    uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
    SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
    uint32 own = 0, category = 0, gcd = 0;
    bool permanent = false;
    if (spell) bot->GetCooldownRemainingMs(*spell, own, category, gcd, permanent);
    bool const gate = spell && (!Spell::BotCastGateProvider()
        || Spell::BotCastGateProvider()(bot, spell, nullptr, target, 0));
    bool const targetAllowed = PossibleAttackTargetsValue::AllowsTarget(target, bot);
    bool const affects = spelladmission::CanAffect(bot, spell, target);
    sLog.outError("[PULLSTATUS] %s opener=%s id=%u target=%u entry=%u res=%d area=%d nativeReady=%u nativeBotGate=%u targetAllowed=%u spellAffects=%u targetFlags=0x%x spellCD=%u category=%u categoryCD=%u gcdCategory=%u gcdCD=%u permanent=%u wait=%s",
        bot->GetName(), name.c_str(), id, target->GetGUIDLow(), target->GetEntry(), waitReason ? -1 : int(result), area,
        uint32(spell && bot->IsSpellReady(id)), uint32(gate), uint32(targetAllowed), uint32(affects),
        target->GetUInt32Value(UNIT_FIELD_FLAGS), own, spell ? spell->Category : 0, category,
        spell ? spell->StartRecoveryCategory : 0, gcd, uint32(permanent), waitReason ? waitReason : "cast-failed");
    std::ostringstream text;
    if (permanent) text << "开怪技能还不能用，恢复后我会继续。";
    else if (uint32 remaining = std::max(own, std::max(category, gcd)))
        text << "开怪技能还差" << (remaining + 999) / 1000 << "秒，我会接着开怪。";
    else if (waitReason) text << "暂时走不过去，正在找路。";
    else if (result == SPELL_FAILED_OUT_OF_RANGE) text << "目标太远，我再靠近一点。";
    else if (result == SPELL_FAILED_TOO_CLOSE) text << "目标太近，我改用近战开怪。";
    else if (result == SPELL_FAILED_LINE_OF_SIGHT) text << "被墙挡住了，我换个位置再拉。";
    else if (result == SPELL_FAILED_NO_POWER) text << "开怪技能的法力或能量不够。";
    else if (result == SPELL_FAILED_MOVING) text << "正在停下，站稳后开怪。";
    else if (result == SPELL_FAILED_STUNNED || result == SPELL_FAILED_FLEEING)
        text << "我被控制了，恢复后继续开怪。";
    else if (result == SPELL_FAILED_SILENCED) text << "我被沉默了，恢复后继续开怪。";
    else if (result == SPELL_FAILED_NOT_SHAPESHIFT || result == SPELL_FAILED_ONLY_SHAPESHIFT)
        text << "正在调整姿态，随后开怪。";
    else if (result == SPELL_FAILED_BAD_TARGETS || result == SPELL_FAILED_TARGETS_DEAD || !affects)
        text << "这个目标无法用当前技能拉到，请换一个目标。";
    else if (area == 0 || !gate || !targetAllowed)
        text << "现在不能安全开这个目标，请换个位置或目标。";
    else text << "这次没能放出开怪技能，我会继续尝试。";
    ReportStatus(text.str());
    if (!manualPullNoticeAt || WorldTimer::getMSTimeDiff(manualPullNoticeAt, now) >= 5000)
    {
        manualPullNoticeAt = now ? now : 1;
        if (Player* requester = sObjectMgr.GetPlayer(manualPullRequester))
            ai->TellPlayerNoFacing(requester, text.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
    }
}

void PullStrategy::ReportManualPullFailure(char const* reason) const
{
    if (Player* requester = sObjectMgr.GetPlayer(manualPullRequester))
    {
        ai->TellPlayerNoFacing(requester, std::string("已取消开怪：") + reason + "。",
            PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
    }
}

bool PullStrategy::IsManualPullMoving() const
{
    auto const* spline = ai->GetBot()->movespline;
    return manualPullSpline && !spline->Finalized() && spline->GetId() == manualPullSpline;
}

void PullStrategy::ClearFeedback()
{
    feedbackRequester.Clear();
    feedbackTarget.Clear();
    feedbackText.clear();
}

std::string PullStrategy::TakeFeedback()
{
    std::string text = feedbackText;
    ClearFeedback();
    return text;
}

void PullStrategy::ReportStatus(std::string const& text)
{
    if (feedbackRequester && feedbackText.empty())
        feedbackText = text;
}

void PullStrategy::ReportPreparationWait(Unit* target, char const* reason, std::string const& member)
{
    if (!feedbackRequester || !target || target->GetObjectGuid() != feedbackTarget) return;
    std::string const key = reason ? reason : "";
    std::string text;
    if (key == "dead") text = "尚未复活";
    else if (key == "regroup") text = "尚未归队，距离过远";
    else if (key == "casting") text = "仍在施法";
    else if (key == "mana") text = "仍在恢复法力";
    else if (key == "supply") text = "尚未完成补给准备";
    else if (key == "combat") text = "仍在战斗中";
    else if (key == "fsm-pending") text = "尚未完成开怪准备";
    else if (key == "request-no-active-prep" || key == "execute-no-active-prep")
        text = "开怪准备预约未生效或已过期，请重新发送 pull";
    else if (key == "request-driver-mismatch" || key == "execute-driver-mismatch")
        text = "当前开怪准备由另一名队员负责，请向开怪坦克下令";
    else if (key == "request-target-mismatch" || key == "execute-target-mismatch" || key == "execute-pending-mismatch")
        text = "当前准备目标与本次指令不一致，请重新发送 pull";
    else if (key == "execute-invalid-local-target" || key == "request-invalid-input" || key == "execute-invalid-input")
        text = "自身或目标已失效，无法起手";
    else if (key == "execute-prep-pending")
        text = "队伍尚未完成开怪准备";
    else if (key == "execute-raid-resources")
        text = "等待团员生命值和法力值均达到95%后开始倒数";
    else return;
    std::string const who = member == "offline" ? "离线队员" : member;
    ReportStatus((who.empty() ? "暂未起手：" : "暂未起手，等待 " + who + "：") + text + "。");
}

void PullStrategy::OnPullStarted()
{
    if (IsManualPullTarget(GetTarget()))
    {
        manualPullAt = time(0);
        Player* bot = ai->GetBot();
        auto plan = tanksplit::GetPullPlan(bot, true);
        if (plan.puller == bot->GetObjectGuid() && plan.target == GetTarget()->GetObjectGuid())
        {
            plan.at = WorldTimer::getMSTime();
            tanksplit::SetPullPlan(bot, plan);
        }
    }
    if (playerPullback && !playerPullbackReturning)
    {
        RecordPlayerPullbackPath();
        Player* bot = ai->GetBot();
        playerPullbackTrail.Finish({bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()});
        // The outbound and return owners have equal priority. Release only this
        // completed outbound phase before reserving the requested return.
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::ManualPull);
        bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::ManualPullback);
        playerPullbackReturning = true;
        auto& st = ai::combatmovement::StateOf(ai->GetBot());
        st.manualPullbackUntil = WorldTimer::getMSTime() + 30000;
        st.manualPullbackMoveAt = 0;
        sLog.outError("[PLAYER-PULLBACK] bot=%u map=%u inst=%u phase=return-after-pull walkedPoints=%u",
            bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), uint32(playerPullbackTrail.Size()));
    }
    AiObjectContext* context = ai->GetAiObjectContext();
    ObjectGuid const oldTarget = PlayerbotAI::PullAdmissionTraceEnabled() ? AI_VALUE(ObjectGuid, "pull target") : ObjectGuid();
    bool const before = pendingToStart;
    pendingToStart = false;
    manualPullRequester.Clear();
    manualPullSpline = 0;
    TraceAdmissionPullState(ai, "started", oldTarget, before, pullStartTime, pendingToStart, pullStartTime);
    TracePull(TRACE_STARTED, GetTarget(), 1, -1, -1, before, pullStartTime);
}

void PullStrategy::OnPullEnded()
{
    encounterpull::CancelOpening(ai->GetBot());
    if (pendingToStart || playerPullback) ClearManualPull();
    acceptedPlayerPull = false;
    openingMode = OpeningMode::Automatic;
    ClearFeedback();
    AiObjectContext* context = ai->GetAiObjectContext();
    ObjectGuid const oldTarget = PlayerbotAI::PullAdmissionTraceEnabled() ? AI_VALUE(ObjectGuid, "pull target") : ObjectGuid();
    bool const before = pendingToStart;
    time_t const started = pullStartTime;
    pullStartTime = 0;
    // Ending or cancelling a pull must leave no pending start behind.
    // OnPullStarted() also clears this flag on the successful-start path;
    // cancellation/reset must establish the same idle-state invariant.
    pendingToStart = false;
    petReactStateSaved = false;
    SetTarget(nullptr);
    TraceAdmissionPullState(ai, "ended", oldTarget, before, started, pendingToStart, pullStartTime);
}

void PullStrategy::RequestPull(Unit* target, bool resetTime)
{
    if (!target || target->GetObjectGuid() != manualPullTarget) ClearManualPull();
    if (!target || target->GetObjectGuid() != feedbackTarget)
        ClearFeedback();
    AiObjectContext* context = ai->GetAiObjectContext();
    // Combat state belongs to the core: threat references and combat timers can
    // remain active even without a melee victim or attacker.
    ObjectGuid const oldTarget = PlayerbotAI::PullAdmissionTraceEnabled() ? AI_VALUE(ObjectGuid, "pull target") : ObjectGuid();
    bool const before = pendingToStart;
    time_t const started = pullStartTime;
    SetTarget(target);
    if (target && ai->GetBot()->getClass() == CLASS_PALADIN
        && (!pendingToStart || openingSpellTarget != target->GetObjectGuid()))
    {
        openingSpell.clear();
        openingSpellTarget.Clear();
        openingSpell = GetPullActionName();
        openingSpellTarget = target->GetObjectGuid();
    }
    pendingToStart = true;
    if (target && target->GetMapId()==delrissa::MapId && target->GetEntry()==delrissa::Boss
        && ai->GetBot()->GetGroup() && !before)
        for (GroupReference* ref=ai->GetBot()->GetGroup()->GetFirstMember(); ref; ref=ref->next())
            if (Player* member=ref->getSource(); member!=ai->GetBot() && delrissa::Member(member,ai->GetBot())
                && !member->isRealPlayer() && member->GetPlayerbotAI())
                member->GetPlayerbotAI()->WakeForManualCommand();
    if (target && !manualPullRequester.IsEmpty())
        acceptedPlayerPull = true;
    if(resetTime)
    {
        pullStartTime = time(0);
    }
    TraceAdmissionPullState(ai, "request", oldTarget, before, started, pendingToStart, pullStartTime, int(resetTime));
    TracePull(TRACE_REQUEST, target, 1, -1, resetTime, before, started);
}

void PullStrategy::TracePull(PullTracePhase phase, Unit* target, int result, int detail,
    int resetTime, bool pendingBefore, time_t startBefore)
{
    Player* bot = ai->GetBot();
    if (!bot || !bot->GetMap() || !bot->GetMap()->IsDungeon()) return;
    if (phase != TRACE_REQUEST && phase != TRACE_STARTED)
    {
        pendingBefore = pendingToStart;
        startBefore = pullStartTime;
    }
    uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
    uint64 const guid = target ? target->GetObjectGuid().GetRawValue() : 0;
    int const state = (result + 2) * 10000 + (detail + 2) * 16 +
        (resetTime + 1) * 4 + int(pendingBefore) * 2 + int(pendingToStart);
    PullTraceSlot& slot = pullTrace[phase];
    uint32 const age = WorldTimer::getMSTimeDiff(slot.at, now);
    if (slot.at && (age < 1000 ||
        (slot.target == guid && slot.state == state && age < 5000))) return;
    slot.at = now; slot.target = guid; slot.state = state;
    static char const* const names[] = { "request", "started", "start-action", "possible",
        "execute", "action-result", "fallback-result", "exit", "fallback-possible" };
    static_assert(sizeof(names) / sizeof(names[0]) == TRACE_COUNT, "pull trace phase labels must match slots");
    uint32 const dbguid = target && target->GetTypeId() == TYPEID_UNIT ?
        static_cast<Creature*>(target)->GetDbGuid() : 0;
    sLog.outError("[PULLCHAIN] %s bot=%llu map=%u inst=%u ms=%u phase=%s target=%llu entry=%u dbguid=%u "
        "action=%s spell=%s pre=%s result=%d detail=%d reset=%d pending=%u->%u start=%lld->%lld "
        "moving=%u dist=%.2f range=%.2f mana=%u/%u engine=%u",
        bot->GetName(), (unsigned long long)bot->GetObjectGuid().GetRawValue(), bot->GetMapId(),
        bot->GetInstanceId(), now, names[phase], (unsigned long long)guid, target ? target->GetEntry() : 0,
        dbguid, GetPullActionName().c_str(), GetSpellName().c_str(), GetPreActionName().c_str(),
        result, detail, resetTime, uint32(pendingBefore), uint32(pendingToStart),
        (long long)startBefore, (long long)pullStartTime, uint32(sServerFacade.isMoving(bot)),
        target ? bot->GetDistance(target) : -1.0f, -1.0f, bot->GetPower(POWER_MANA),
        bot->GetMaxPower(POWER_MANA), uint32(ai->GetState()));
}

float PullMultiplier::GetValue(Action* action)
{
    const PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy && strategy->HasTarget())
    {
        // This sequence owns its requester anchor; the legacy ranged return
        // position is the later casting spot and must not pull it forward again.
        if (strategy->IsPlayerPullback() && action->getName() == "return to pull position")
            return 0.0f;
        if ((action->getName() == "pull my target") ||
            (action->getName() == "pull rti target") ||
            (action->getName() == "reach pull") ||
            (action->getName() == "pull start") ||
            (action->getName() == "pull action") ||
            (action->getName() == "return to pull position") ||
            (action->getName() == "pull end"))
        {
            return 1.0f;
        }

        if (action->getRelevance() >= 100)
        {
            return 0.01f;
        }

        return 0.0f;
    }

    return 1.0f;
}

void PullBackStrategy::InitCombatTriggers(std::list<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode(
        "return to pull position",
        NextAction::array(0, new NextAction("return to pull position", static_cast<float>(ACTION_MOVE) + 5.0f), NULL)));
}

void PullBackStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    InitCombatTriggers(triggers);
}
