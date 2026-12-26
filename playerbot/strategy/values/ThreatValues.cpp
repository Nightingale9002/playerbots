#include "playerbot/EncounterCombat.h"

#include "playerbot/playerbot.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "ThreatValues.h"

#include "playerbot/ServerFacade.h"
#include "Combat/ThreatManager.h"
#include "playerbot/CreatureThreatRules.h"
#include "playerbot/encounters/void_reaver/void_reaver.h"

using namespace ai;

float MyThreatValue::Calculate()
{
    Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, qualifier));
    
    if (target->GetObjectGuid() != lastTarget) //Reset history if we switched target.
        LogCalculatedValue::Reset();

    lastTarget = target->GetObjectGuid();
      
    return ThreatValue::GetThreat(bot, target);
}

float TankThreatValue::Calculate()
{
    Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, qualifier));

    return ThreatValue::GetTankThreat(ai, target, AttackAction::UsesRankedTankCeiling(target, ai->GetBot()) ? 1u : 0u);
}

uint8 ThreatValue::Calculate()
{
    if (qualifier == "aoe")
    {
        uint8 maxThreat = 0;
        std::list<ObjectGuid> attackers = context->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();
        for (std::list<ObjectGuid>::iterator i = attackers.begin(); i != attackers.end(); i++)
        {
            Unit* unit = ai->GetUnit(*i);
            if (!unit || !sServerFacade.IsAlive(unit))
                continue;

            uint8 threat = Calculate(unit);
            if (!maxThreat || threat > maxThreat)
                maxThreat = threat;
        }

        return maxThreat;
    }

    Unit* target = ai->GetUnit(AI_VALUE(ObjectGuid, qualifier));

    if (target && target->IsFriend(bot))
        target = target->GetTarget();

    return Calculate(target);
}

float ThreatValue::GetThreat(Player* player, Unit* target)
{
    if (!target || target->GetMapId() != player->GetMapId())
        return 0;

    if (dynamic_cast<Player*>(target) && (dynamic_cast<Player*>(target))->IsBeingTeleported())
        return 0;

    if (target->IsFriend(player))
        target = target->GetTarget();

    if (target->GetObjectGuid().IsPlayer())
        return 0;

    float botThreat = sServerFacade.GetThreatManager(target).getThreat(player);

    return botThreat;
}

float ThreatValue::GetTankThreat(PlayerbotAI* ai, Unit* target)
{
    return GetTankThreat(ai, target, 0);
}

float ThreatValue::GetTankThreat(PlayerbotAI* ai, Unit* target, uint32 rank)
{
    if (!target)
        return 0;

    if (target->IsFriend(ai->GetBot()))
        target = target->GetTarget();

    // [threat 2026-10-17] 友好目标换成它的当前目标后可能为空（例：治疗 bot 的 current target 是一个没选目标的队友）
    //   ⇒ 这里补一道空指针保护，避免下面 target->GetObjectGuid() 解引用空指针。
    if (!target)
        return 0;

    if (target->GetObjectGuid().IsPlayer())
        return 0;

    // A knock-away can demote the current victim before the next swing.
    if (!rank && target->GetMapId() == 550)
    {
        float ceiling = 0.0f;
        if (void_reaver::TankCeiling(ai->GetBot(), target, ceiling)) return ceiling;
    }

    // Ordinary damage uses the tank the enemy is actually attacking.
    // Before contact (or during an aggro loss), use the assigned or available tank below.
    auto* holder = dynamic_cast<Player*>(target->GetVictim());
    if (!rank && holder && holder->IsAlive() && holder->IsInWorld() && holder->IsInMap(target)
        && holder->GetGroup() && holder->GetGroup() == ai->GetBot()->GetGroup()
        && (PlayerbotAI::IsTank(holder) || encountergroup::IsOwner(holder, target)))
        return target->getThreatManager().getThreat(holder);

    float assignedThreat=0;
    if(encountercombat::TankThreat(ai->GetBot(),target,rank,assignedThreat))return assignedThreat;

    if (encountergroup::HasAssignedOwner(ai->GetBot(), target))
    {
        Player* owner = encountergroup::Owner(ai->GetBot(), target);
        float const assignedThreat = owner ? sServerFacade.GetThreatManager(target).getThreat(owner) : 0.0f;
        // [2026-12-10 站长口径] 指定 owner 还没上仇恨时不能直接把"坦克仇恨"判成 0：
        //   否则全团 DPS 会被永久按住（实测圣女/王子战出现 tank=0.000 hold=1）。
        //   退回下面按实际持有仇恨的坦克扫描，只有真的没人有仇恨才返回 0。
        if (assignedThreat > 0.0f) return assignedThreat;
    }

    Group* group = ai->GetBot()->GetGroup();
    if (!group)
        return 0;

    float maxThreat = -1.0f;
    std::vector<float> tankThreats;
    creaturecombat::ThreatRule const rule = creaturecombat::GetThreatRule(target->GetMapId(), target->GetEntry());
    // [2026-12-11 站长口径] 取消馆长(15691)的"第二仇恨/第二坦克名额"写死口径 —— 第二仇恨太慢，
    //   馆长、莫罗斯 15687、骷髅招待员 16471 一律走表（tank_rank=0 即关闭），格鲁尔 19044 不变。
    //   原实现：curator ? (UsesRankedTankCeiling(...) ? 2u : 0u) : rule.tankRank（把 rank 钉成 2）。
    if (!rank)
        rank = rule.tankRank;

    for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
    {
        Player* player = gref->getSource();
        if (!player || !sServerFacade.IsAlive(player) || !ai->IsSafe(player)
            || (player == ai->GetBot() && !ai->IsTank(ai->GetBot())))
            continue;

        if (ai->IsTank(player))
        {
            if (!player->IsInMap(target)) continue;
            if (rule.meleeTanksOnly && !target->CanReachWithMeleeAttack(player)) continue;
            float threat = sServerFacade.GetThreatManager(target).getThreat(player);
            if (maxThreat < threat)
                maxThreat = threat;
            if (rank > 1) tankThreats.push_back(threat);
        }
    }

    if (rank <= 1) return rank ? std::max(0.0f, maxThreat) : maxThreat;
    if (tankThreats.size() < rank) return 0.0f;
    std::sort(tankThreats.begin(), tankThreats.end(), std::greater<float>());
    return std::max(0.0f, tankThreats[rank - 1]);
}

uint8 ThreatValue::Calculate(Unit* target)
{
    if (!target)
        return 0;

    if (target->IsFriend(bot))
        target = target->GetTarget();

    if (!target)
        return 0;

    if (target->GetObjectGuid().IsPlayer())
        return 0;

    if (!AttackAction::ShouldControlThreat(ai, bot, target)) return 0;

    Group* group = bot->GetGroup();
    if (!group)
        return 0;

    float botThreat, maxThreat;
    if (qualifier == "aoe")
    {
        botThreat = GetThreat(bot, target);
        bool const rankedTankCeiling = AttackAction::UsesRankedTankCeiling(target, ai->GetBot());
        if (rankedTankCeiling && AttackAction::WaitingForTankThreat(ai, bot, target)) return 100;
        maxThreat = GetTankThreat(ai, target, rankedTankCeiling ? 1u : 0u);
    }
    else
    {
        botThreat = AI_VALUE2(float, "my threat", qualifier);
        maxThreat = AI_VALUE2(float, "tank threat", qualifier);
    }

    if (maxThreat < 0)
        return 0;

    // calculate normal threat for fleeing targets
    bool fleeing = target->GetMotionMaster()->GetCurrentMovementGeneratorType() == FLEEING_MOTION_TYPE ||
        target->GetMotionMaster()->GetCurrentMovementGeneratorType() == TIMED_FLEEING_MOTION_TYPE;

    // [threat 2026-10-17 站长口径] "坦克还没建立仇恨"= maxThreat == 0（队里**确实有坦克**；
    //   没有坦克时 GetTankThreat() 返回 -1，上面已 return 0 ⇒ 同样"不压"，纯机器人小队不受影响）。
    //   口径分两种，行为与修复前**一致**，只是不再是未定义行为：
    //     * 目标**已进战斗**（且没在逃跑）⇒ 返回 100 = "该压"（原有口径，保留：坦克还没上仇恨就先别打）；
    //     * 目标**还没进战斗** ⇒ 明确返回 0 = "不压"（野外与仇恨反应动作零影响）。
    //       原代码这种情况没有分支，会掉到下面 botThreat * 100 / maxThreat 的 **0/0**：
    //       float 除零得 NaN（botThreat>0 时是 ±inf），隐式转 uint8 是未定义行为，实测取到 0；
    //       现在把结果**写死成 0**，与实测行为相同但已是明确定义。
    //   副本里"非坦克开场不许打坦克还没拉的怪"不再依赖这个值，而是两道**显式、与地图绑定**的门禁：
    //     * AttackAction::IsWaitingForTankThreat() —— 出手/选目标（所有 AttackAction 派生动作）
    //     * WaitForAttackStrategy::ShouldWait() 的副本门禁 —— 法系读条等"威胁类"动作
    if (maxThreat == 0)
        return (target->IsInCombat() && !fleeing) ? 100 : 0;

    // return low threat if mob if fleeing
    if (fleeing)
        return 0;

    return botThreat * 100 / maxThreat;
}
