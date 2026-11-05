
#include "playerbot/playerbot.h"
#include "playerbot/strategy/PassiveMultiplier.h"
#include "PullStrategy.h"
#include "playerbot/ServerFacade.h"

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
{
    actionNodeFactories.Add(std::make_unique<PullStrategyActionNodeFactory>());

    if (!ai->GetBot())
        return;
}

std::string PullStrategy::GetPullActionName() const
{
    std::string modPullActionName = pullActionName;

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

std::string PullStrategy::GetPreActionName() const
{
    std::string modPullActionName = preActionName;

    // Select the faerie fire based on druid strategy
    if (ai->GetBot()->getClass() == CLASS_DRUID)
    {
        if (modPullActionName == "dire bear form")
        {
            if (GetPullActionName() == "faerie fire")
            {
                modPullActionName.clear();
            }
        }
    }

    return modPullActionName;
}

void PullStrategy::InitCombatTriggers(std::list<TriggerNode*>& triggers)
{
    triggers.push_back(new TriggerNode(
        "pull start",
        NextAction::array(0, new NextAction("pull start", ACTION_MOVE), new NextAction("pull action", ACTION_MOVE), NULL)));

    triggers.push_back(new TriggerNode(
        "pull end",
        NextAction::array(0, new NextAction("pull end", ACTION_MOVE), NULL)));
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
    // Check if the bot can perform the pull action

    // [2026-11-03 站长口径·更正] 起手 = **武器攻击**（throw 投掷 / shoot 弓枪弩），不是技能；
    //   关键是远程槽（slot=17）里有东西。投掷武器与弓/枪**同占 EQUIPMENT_SLOT_RANGED**
    //   ⇒ 直接看槽位非空即可（BIS 已给所有 (cls,spec) 补了 slot=17：弓/枪/弩/投掷/魔杖/图腾/神像/圣契）。
    bool const hasRangedWeapon =
        ai->GetBot()->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED) != nullptr;
    if (ai->GetBot()->getClass() != CLASS_DRUID && ai->GetBot()->getClass() != CLASS_PALADIN &&
        !hasRangedWeapon)
        return false;

    bool canPull = false;
    const std::string& pullAction = GetPullActionName();
    if (!pullAction.empty())
    {
        // Temporarily set the pull target to be used by the can do specific action method
        AiObjectContext* context = ai->GetAiObjectContext();
        Unit* previousTarget = GetTarget();
        SetTarget(target);

        canPull = ai->CanDoSpecificAction("pull action", true, false);
        // [2026-11-03 站长口径·更正] 起手按序：throw（投掷）不行 ⇒ 回退 shoot（弓/枪/弩），都是武器攻击
        if (!canPull && hasRangedWeapon && GetPullActionName() != "shoot")
            canPull = ai->CanDoSpecificAction("shoot", true, false);

        // Restore the previous pull target
        SetTarget(previousTarget);
    }

    return canPull;
}


void PullStrategy::OnPullStarted()
{
    bool const before = pendingToStart;
    pendingToStart = false;
    TracePull(TRACE_STARTED, GetTarget(), 1, -1, -1, before, pullStartTime);
}

void PullStrategy::OnPullEnded()
{
    pullStartTime = 0;
    SetTarget(nullptr);
}

void PullStrategy::RequestPull(Unit* target, bool resetTime)
{
    bool const before = pendingToStart;
    time_t const started = pullStartTime;
    SetTarget(target);
    pendingToStart = true;
    if(resetTime)
    {
        pullStartTime = time(0);
    }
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
        "moving=%u dist=%.2f range=%.2f mana=%u/%u engine=%u castlock=%u",
        bot->GetName(), (unsigned long long)bot->GetObjectGuid().GetRawValue(), bot->GetMapId(),
        bot->GetInstanceId(), now, names[phase], (unsigned long long)guid, target ? target->GetEntry() : 0,
        dbguid, GetPullActionName().c_str(), GetSpellName().c_str(), GetPreActionName().c_str(),
        result, detail, resetTime, uint32(pendingBefore), uint32(pendingToStart),
        (long long)startBefore, (long long)pullStartTime, uint32(sServerFacade.isMoving(bot)),
        target ? bot->GetDistance(target) : -1.0f, -1.0f, bot->GetPower(POWER_MANA),
        bot->GetMaxPower(POWER_MANA), uint32(ai->GetState()), uint32(ai->IsEngineCastLocked()));
}

float PullMultiplier::GetValue(Action* action)
{
    const PullStrategy* strategy = PullStrategy::Get(ai);
    if (strategy && strategy->HasTarget())
    {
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