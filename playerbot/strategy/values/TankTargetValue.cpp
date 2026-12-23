
#include "playerbot/playerbot.h"
#include "playerbot/BotCombatRank.h"
#include "TankTargetValue.h"
#include "PossibleAttackTargetsValue.h"
#include "LeastHpTargetValue.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterGroupRuntime.h"
#include <cstring>

using namespace ai;

namespace
{
    // [2026-12-06 站长口径] 两坦各拉着不同的怪、又没有特殊职责时，把怪**拉到一起**：
    //   非主坦改打主坦的目标，自己那只怪会跟过来 ⇒ 几只怪自然并到主坦位置（便于顺劈/AOE）。
    //   主坦 = 组里正在拉 boss 的坦；没有 boss 时取 GUID 最小者（确定性）。
    //   特殊职责高于并怪：机制走位（partypos 机制槽）、encountergroup 指派、
    //   自己拉的是 boss（两个 boss 分拉）、目标过远（不跨房间拖怪）时都不并。
    Unit* StackAnchorVictim(Player* bot, Unit* own)
    {
        if (!bot || !own || !bot->GetGroup()) return nullptr;
        if (partypos::MechanicActiveFn active = partypos::MechanicActiveProvider())
            if (active(bot)) return nullptr;
        if (encountergroup::Active(bot) && encountergroup::HasAssignedOwner(bot, own)) return nullptr;

        Creature* ownCreature = own->GetTypeId() == TYPEID_UNIT ? static_cast<Creature*>(own) : nullptr;
        bool const ownBoss = ownCreature && ai::combatrank::IsWorldBoss(ownCreature);

        Player* anchor = nullptr;
        Unit* anchorVictim = nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* mate = ref->getSource();
            if (!mate || mate == bot || !mate->IsInWorld() || !mate->IsAlive() || mate->IsBeingTeleported()
                || !mate->IsInMap(bot) || !PlayerbotAI::IsTank(mate)) continue;
            Unit* victim = mate->GetVictim();
            if (!victim || victim == own || !victim->IsAlive() || !victim->IsInWorld() || !victim->IsInMap(bot)) continue;
            Creature* creature = victim->GetTypeId() == TYPEID_UNIT ? static_cast<Creature*>(victim) : nullptr;
            if (creature && ai::combatrank::IsWorldBoss(creature))
            {
                anchor = mate;
                anchorVictim = victim;
                break;
            }
            if (!anchor || mate->GetGUIDLow() < anchor->GetGUIDLow())
            {
                anchor = mate;
                anchorVictim = victim;
            }
        }
        if (!anchorVictim || !anchor) return nullptr;
        // 两个 boss 各自拉：保持分开，不并。
        if (ownBoss) return nullptr;
        if (bot->GetDistance(anchorVictim) > 40.0f) return nullptr;
        if (!PossibleAttackTargetsValue::AllowsTarget(anchorVictim, bot)) return nullptr;
        return anchorVictim;
    }
}

// [pull 2026-10-18 站长口径] 坦克"拿正在打队友的怪"的排序（FindTargetForTankStrategy::CheckAttacker）：
//   1) 真正在交战（有仇恨 / 正在打自己或队友）的怪优先于"只是被塞进 attackers 的远处目标"
//      （AttackersValue::AddTargetsOf 会把 current target / attack target 也塞进 "attackers"，
//        那些还没走到的远处目标对坦克仇恨是 0 ⇒ 只看 minThreat 时坦克会一直选回那个远处目标，
//        路上打它的怪永远轮不到，表现就是"无视路上的怪直接跑过去"）；
//   2) 近战怪优先于远程/法系怪（PossibleAttackTargetsValue::IsMeleeAttacker()）；
//   3) 距离自己（战斗触及距离）更近的优先；
//   4) 其余保持原判据：同层/可达（CanReachTarget）、优先级最低仇恨（minThreat）作为最后 tie-break。
//
// [aggro 2026-10-17 站长口径] 判据 (1)(2)(3) 现在与 DPS 链共用
//   PossibleAttackTargetsValue::IsEngagedAttacker() / IsMeleeAttacker()，两条链排序口径一致。
class FindTargetForTankStrategy : public FindNonCcTargetStrategy
{
public:
    FindTargetForTankStrategy(PlayerbotAI* ai) : FindNonCcTargetStrategy(ai)
    {
        minThreat = 0;
        resultTier = -1;
        resultMelee = false;
        resultDistance = 0.0f;
    }

public:
    bool NeedsPickup() const { return resultDuty > 0; }
    // 兜底攻击目标：队友坦拉着、我不接拉，但可以参与输出（见 CheckAttacker 的 taken-by-peer 分支）。
    Unit* AssistTarget() const { return assist; }

    virtual void CheckAttacker(Unit* creature, ThreatManager* threatManager) override
    {
        Player* bot = ai->GetBot();
        AiObjectContext* context = ai->GetAiObjectContext();

        if (!PossibleAttackTargetsValue::AllowsTarget(creature, bot)
            || kargath::DeferRearPickup(bot, creature)) return;
        PullStrategy* pull = PullStrategy::Get(ai);
        if (!(pull && pull->IsManualPullTarget(creature)) && IsCcTarget(creature)) return;

        if (!PossibleAttackTargetsValue::IsValid(creature, bot))
        {
            std::list<ObjectGuid> attackers = AI_VALUE(std::list<ObjectGuid>, "possible attack targets");
            if (std::find(attackers.begin(), attackers.end(), creature->GetObjectGuid()) == attackers.end())
                return;
        }

        // [pull 2026-10-18 站长口径] 不在同一层 / 走不到的怪不当坦克目标（它只会让坦克一路跑过去）。
        //   requireLos=false：战斗中目标被柱子暂时挡住不该丢，交给路网判据。
        if (!PossibleAttackTargetsValue::CanReachTarget(creature, bot, false))
            return;

        // [aggro 2026-10-17] 与 DPS 链共用同一套威胁分级（见 LeastHpTargetValue.h → FindDpsThreatTargetStrategy）：
        //   坦克也要优先去把"会加血 / 能打断可减输出"的怪**建立基础仇恨**，否则 DPS 一打它就 OT。
        const int tier = FindDpsThreatTargetStrategy::ThreatTier(creature, bot);
        const bool melee = PossibleAttackTargetsValue::IsMeleeAttacker(creature);
        const float distance = bot->GetDistance(creature, true, DIST_CALC_COMBAT_REACH);
        const float threat = threatManager->getThreat(bot);
        Unit* victim = creature->GetVictim();
        // [2026-11-20 站长口径·双坦分流] 归属判据统一在 `tanksplit::Decide()`（见 strategy/TankSplit.h）：
        //   队友坦只拉着 1 只 ⇒ 他的怪，我不选（保留 [2026-11-17] 的"不抢"口径）；
        //   他同时拉着 >=2 只 ⇒ **他超载**，这只允许我接（否则先手那名坦把两只都拉住后，
        //   另一名坦被这条判据永久挡在外面 ⇒ 两只怪的 victim 永远是同一个人）。
        //   单坦/队友坦不在附近 ⇒ why=single-tank，判据恒为"可以选"，与改动前一致。
        tanksplit::Verdict const split = tanksplit::Decide(bot, creature);
        if (!split.take)
        {
            // [2026-12-06 站长口径] **双坦打同一个目标**：队友坦拉着这只时，我不去"接拉"，
            //   但**必须照打**。原来这里直接 return ⇒ 非持有坦的 tank target 为空、整场站着不动
            //   （线上证据：`[TANK-SPLIT] tank=211 target=5320139 why=taken-by-peer owner=269`
            //   反复出现，同一场莫罗斯里 211/269 的持有权还在两人之间来回换）。
            //   这里只把"队友已拉、且他没有超载"的目标记成**兜底攻击目标**：不产生 pickup 职责
            //   （NeedsPickup 仍为 false），只有本 tick 既没有自己的目标、也没有 RTI 时才用它。
            if (std::strcmp(split.why, "taken-by-peer") == 0)
            {
                bool const better = !assist || tier > assistTier
                    || (tier == assistTier && distance < assistDistance);
                if (better)
                {
                    assist = creature;
                    assistTier = tier;
                    assistDistance = distance;
                }
            }
            return;
        }
        bool const otherTank = split.owner && split.owner != bot;
        bool const attackingFriend = victim && victim != bot && bot->IsFriend(victim) && !otherTank;
        // [2026-11-20 站长口径·双坦分流] 我手里已经有怪、而队里还有**空着的**坦克 ⇒ 这个新目标
        //   先让给他（救场不算：正在打队友的怪必须自己去）。队友坦 kGiveWayMs 内没接我照旧拉。
        if (!otherTank && !attackingFriend && threat <= 0.0f
            && tanksplit::GiveWayToIdlePeer(bot, creature))
            return;
        bool const engaged = PossibleAttackTargetsValue::IsEngagedAttacker(creature, bot);
        bool const needsThreat = engaged && !otherTank
            && !tanksplit::HasSecuredMob(*creature, *bot, tanksplit::ThreatLead(*creature, *bot));
        int const duty = attackingFriend ? 2 : (needsThreat ? 1 : 0);

        int const priority = PossibleAttackTargetsValue::CompareFocusPriority(creature, result, bot);
        if (!result || duty > resultDuty || (duty == resultDuty
            && (priority > 0 || (priority == 0 && IsBetter(duty, tier, melee, distance, threat)))))
        {
            resultDuty = duty;
            result = creature;
            resultTier = tier;
            resultMelee = melee;
            resultDistance = distance;
            minThreat = threat;
        }
    }

protected:
    bool IsBetter(int duty, int tier, bool melee, float distance, float threat) const
    {
        if (!result)
            return true;
        if (duty != resultDuty) return duty > resultDuty;

        // 0 级 = 未交战（只是被塞进候选的远处目标）；1 级以上 = 已交战。分级已含此语义。
        if (tier != resultTier)
            return tier > resultTier;

        if (melee != resultMelee)
            return melee;

        if (fabs(resultDistance - distance) > 0.5f)
            return distance < resultDistance;

        return (minThreat - threat) > 0.1f;
    }

protected:
    float minThreat;
    int resultDuty = 0;
    int resultTier;
    bool resultMelee;
    float resultDistance;
    Unit* assist = nullptr;
    int assistTier = -1;
    float assistDistance = 0.0f;
};


ObjectGuid TankTargetValue::Calculate()
{
    ObjectGuid rti = RtiTargetValue::Calculate();
    FindTargetForTankStrategy strategy(ai);
    Unit* target = FindTarget(&strategy);
    if (target && strategy.NeedsPickup()) return target->GetObjectGuid();
    Unit* marked = ai->GetUnit(rti);
    if (marked && PossibleAttackTargetsValue::AllowsTarget(marked, ai->GetBot())
        && !kargath::DeferRearPickup(ai->GetBot(), marked)) return rti;
    // [2026-12-06 站长口径] 并怪优先于"各打各的"：两坦各持不同目标、又没有特殊职责时，
    //   非主坦改打主坦的目标；自己那只怪有仇恨会跟过来 ⇒ 几只怪并到主坦位置，便于顺劈/AOE。
    //   pickup 职责（上面 NeedsPickup）优先，不抢拉；RTI/骷髅标记优先。
    if (Unit* own = ai->GetBot()->GetVictim() ? ai->GetBot()->GetVictim() : target)
        if (Unit* anchor = StackAnchorVictim(ai->GetBot(), own))
            return anchor->GetObjectGuid();
    if (target) return target->GetObjectGuid();
    // [2026-12-06 站长口径] 双坦同目标兜底：没有自己的目标时，以**攻击**方式加入队友坦拉着的怪，
    //   不改拉怪归属（NeedsPickup 仍为 false ⇒ 不触发抢拉/让位），只保证非持有坦不整场罚站。
    if (Unit* assist = strategy.AssistTarget())
    {
        if (PossibleAttackTargetsValue::AllowsTarget(assist, ai->GetBot()))
            return assist->GetObjectGuid();
    }
    return ObjectGuid();
}
