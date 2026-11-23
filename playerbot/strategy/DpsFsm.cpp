#include "playerbot/BossOpening.h"
#include "playerbot/KargathArena.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/strategy/actions/ReachTargetActions.h"
#include "playerbot/strategy/actions/PullActions.h"
#include "playerbot/strategy/triggers/PullTriggers.h"
#include "playerbot/strategy/paladin/PaladinActions.h"
#include "Movement/MoveSplineInit.h"
#include "Server/DBCStores.h"   // [2026-11-23] AOE 半径取 spellradius.dbc（sSpellRadiusStore）
#include "playerbot/playerbot.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/DpsFsmPolicy.h"
#include "playerbot/strategy/TankSplit.h"      // [2026-11-20 站长口径·双坦分流]
#include "playerbot/strategy/EmergencyFsmPolicy.h"
#include "playerbot/BehaviorAudit.h"
#include "playerbot/DungeonRoute.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/actions/DungeonActions.h"
#include "playerbot/strategy/actions/OffensiveDispelActions.h"
#include "playerbot/strategy/actions/PartyPositionActions.h"
#include "playerbot/strategy/actions/PositionAction.h"
#include "playerbot/strategy/values/AoeValues.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/AkilzonTactics.h"
#include "playerbot/CastAvoidance.h"
#include "playerbot/HealingThreatPause.h"
#include "playerbot/BossHealingThreat.h"
#include "playerbot/BotActionTrace.h"
#include "playerbot/strategy/shaman/ShamanShieldPolicy.h"
#include "playerbot/CuratorBurstPolicy.h"
#include "playerbot/CreatureThreatRules.h"
#include "playerbot/BossBurstControl.h"
#include "playerbot/FillDamagePolicy.h"
#include "playerbot/SpellTargetAdmission.h"
#include "Spells/SpellTargets.h"
#include "playerbot/strategy/generic/BurstStrategy.h"
// [2026-11-02 PERF] 共享扫描要**直接**做一次网格遍历（而不是每个 bot 各取一遍 `possible targets`），
//   过滤口径复用 PossibleTargetsValue::IsValid（与 `possible targets` 逐条一致）。
#include "playerbot/strategy/values/PossibleTargetsValue.h"
#include "playerbot/strategy/values/ThreatValues.h"
#include "playerbot/strategy/values/RtiTargetValue.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "Maps/Map.h"
#include "Entities/Bag.h"
#include "Entities/Pet.h"           // [2026-10-31 站长口径] 猎人宠物生命周期守卫要现场建宠物（Pet::Create）
#include "Entities/Totem.h"         // [2026-11-01 站长口径] 萨满图腾：GetTotem()/GetTotemDuration() 要完整类型
#include "Server/SQLStorages.h"     // sCreatureStorage：按 entry 取 CreatureInfo（hunter_pet_entry）
#include "Server/DBCStores.h"       // [2026-11-01 站长口径] sSpellRangeStore：填充候选的射程过滤
// [2026-10-31 根因] 宠物 AI 的选择由 `FactorySelector::selectAI` 按 UNIT_FLAG_PLAYER_CONTROLLED 决定：
//   带这个 flag 的 HUNTER_PET 才是 PetAI（每 tick 复检追击 + 自动施法），否则退化成 GuardianAI
//   （只在"主人被打"时 AttackStart，之后不管追击）。这里只用 dynamic_cast 打一行诊断日志。
#include "AI/BaseAI/PetAI.h"
#include "AI/BaseAI/GuardianAI.h"
#include "Movement/MoveSpline.h"    // 诊断用：pet->movespline->Finalized()（Unit.h 里只有前向声明）

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unordered_map>
#include <vector>

namespace ai
{
    namespace dpsfsm
    {
        static bool IsMeleeThreatToTank(Player* tank, Unit* enemy)
        {
            return enemy && enemy->IsAlive() && enemy->IsInWorld() && enemy->IsInMap(tank)
                && enemy->GetVictim() == tank && enemy->CanReachWithMeleeAttack(tank)
                && PossibleAttackTargetsValue::IsMeleeAttacker(enemy);
        }

        bool KeepTankFacing(Player* bot, Unit* target)
        {
            if (!bot->IsInCombat() || !PlayerbotAI::IsTank(bot))
                return false;
            if (ai::kargath::Active(bot) && ai::kargath::NeedsImmediatePickup(bot, target)) return false;
            if (ai::kargath::DeferRearPickup(bot, target)) return true;
            if (!bot->HasInArc(target)) return false;

            float const x = bot->GetPositionX(), y = bot->GetPositionY();
            float const facingTarget = bot->GetAngle(target);
            for (Unit* enemy : bot->getAttackers())
                if (enemy != target && IsMeleeThreatToTank(bot, enemy) && bot->HasInArc(enemy)
                    && !bot->HasInArcAt(x, y, facingTarget, enemy))
                    return true;
            return false;
        }

        void FaceForCombat(Player* bot, Unit* target)
        {
            if (bot && target && bot != target && bot->IsStopped()
                && !bot->IsNonMeleeSpellCasted(false, false, true)
                && !bot->HasInArc(target, 0.1f) && !KeepTankFacing(bot, target))
                bot->SetFacingToObject(target);
        }

        char const* StateName(State s)
        {
            switch (s)
            {
                case State::Idle:     return "Idle";
                case State::Approach: return "Approach";
                case State::Burn:     return "Burn";
                case State::Instant:  return "Instant";
                case State::Burst:    return "Burst";
                case State::Aoe:      return "Aoe";
                case State::Weave:    return "Weave";
                case State::Recover:  return "Recover";
                case State::Maintain: return "Maintain";
                case State::Execute:  return "Execute";
                // [2026-11-01 站长口径] 这两个状态早已在枚举里活着，但名字一直落在 "?" 上
                //   （术士 Prep 的日志就成了 `state=?`，验收脚本没法按状态切）；只补名字，不动行为。
                case State::Prep:     return "Prep";
                case State::Flee:     return "Flee";
                // [2026-11-01 站长口径] 治疗四状态（HealCore）
                case State::Dispel:    return "Dispel";
                case State::Emergency: return "Emergency";
                case State::Tank:      return "Tank";
                case State::Raid:      return "Raid";
                // [2026-11-01 站长口径] 坦克三状态（第 1 层）
                case State::Survival:  return "Survival";
                case State::Pickup:    return "Pickup";
                case State::Taunt:     return "Taunt";
                case State::ThreatRelief: return "ThreatRelief";
            }
            return "?";
        }

        char const* SpecName(Spec s)
        {
            switch (s)
            {
                case Spec::Unknown:       return "unknown";
                case Spec::Fire:          return "fire";
                case Spec::Frost:         return "frost";
                case Spec::Arcane:        return "arcane";
                case Spec::Affliction:    return "affliction";
                case Spec::Demonology:    return "demonology";
                case Spec::Destruction:   return "destruction";
                case Spec::Shadow:        return "shadow";
                case Spec::Discipline:    return "discipline";
                case Spec::Holy:          return "holy";
                case Spec::Balance:       return "balance";
                case Spec::Restoration:   return "restoration";
                case Spec::Elemental:     return "elemental";
                case Spec::Arms:          return "arms";
                case Spec::Fury:          return "fury";
                case Spec::Protection:    return "protection";
                case Spec::Combat:        return "combat";
                case Spec::Assassination: return "assassination";
                case Spec::Subtlety:      return "subtlety";
                case Spec::BeastMastery:  return "beast mastery";
                case Spec::Marksmanship:  return "marksmanship";
                case Spec::Survival:      return "survival";
                case Spec::Enhancement:   return "enhancement";
                case Spec::Feral:         return "feral";
                case Spec::Retribution:   return "retribution";
            }
            return "?";
        }
    }
}

namespace
{
    using ai::dpsfsm::Snapshot;
    using ai::dpsfsm::Spec;
    using ai::dpsfsm::State;

// [2026-10-29] 每个 bot 一份状态机记忆（按 guid）。不同副本线程可能并发，统一加锁。

    struct BotMem;

    Spec DetectSpecByTalentsImpl(PlayerbotAI* ai, BotMem* m);

    // ==================================================================================
    // [2026-11-01 站长口径] **HealCore** 的两块记忆（四治疗共用）
    // ----------------------------------------------------------------------------------
    // HealWatch —— 每个"病人"一份**受伤速率**窗口：预读的唯一输入。
    //   口径：`heal_rate_window_ms`(3000) 内的掉落速率（HP 点/秒）。只累计**血量下降**的增量，
    //   不累计回复（自己和别的治疗抬起来的血不算"受伤"）⇒ 自己治疗不会污染速率。
    //   窗口没走满 / 一直没掉血 ⇒ rate=0 ⇒ 退化回"掉血才加"（站长口径的兜底）。
    // HealPending —— 一次已经放出去、还没落地的治疗：落地后再读一次血量，结算
    //   `eff = min(理论治疗量, maxHp - 落地前hp)`。**这是估算值**（见 HealFlushPending 注释）。
    // ==================================================================================
    struct HealWatch
    {
        uint64 prevDamageTaken = 0; // Monotonic player damage counter at the last sample
        uint32 prevAt = 0;      // 上一次采样的毫秒时刻
        uint64 dmgAcc = 0;      // 本窗口累计实际承伤（HP 点）
        uint32 winStart = 0;    // 本窗口起点（毫秒）
        float  rate = 0.0f;     // 上一次结算出的受伤速率（HP 点/秒）
    };

    struct HealPending
    {
        bool   active = false;
        ObjectGuid tgt;
        uint32 spellId = 0;
        char   name[40] = {};
        int32  theory = 0;      // 理论治疗量（EffectBasePoints × 系数 + 治疗强度）
        uint32 startAt = 0;     // 开始施法的毫秒时刻
        uint32 castEndAt = 0;   // 预计落地时刻（startAt + 实际读条）
        uint32 preHp = 0;       // **落地前**最后一次采样到的血量（估算有效量的基准）
        float  hp0Pct = 0.0f;   // 施法开始时的血量百分比
        // [2026-11-08] 开场预读：只有这一种治疗允许在目标满血时起手，并且只有它
        //   会在"落地前仍然没人受伤"时被主动取消（普通/急救治疗一律不取消）。
        bool   opening = false;
        uint64 preDamageTaken = 0;  // 施法开始时的单调承伤计数（Player::damageTakenTotal）
    };

    // [2026-11-01 站长口径] **A. per-spell 伤害账本**（见 DmgSync / DmgLogTick 的说明）：
    //   一条"预计会让 botDamageDealt 增长的伤害事件"。发生时按 atMs 先后归因到 spellId。
    //   为什么需要"预计"：核心只给**累计总量**（`Player::botDamageDealt`，见 Unit.cpp → DealDamage
    //   里那段 `++bot->botDamageDealt`），没有逐技能伤害；而每次伤害落地都对应一个我们**自己排的**
    //   事件（直伤 = 读条结束即落地；DoT = 按 period 每 3 秒一跳）⇒ 用"事件时刻"把总量切开。
    struct DmgExpect
    {
        uint32 spellId = 0;
        uint32 atMs = 0;        // 预计落地时刻（WorldTimer 毫秒，1 起）
        DmgExpect() = default;
        DmgExpect(uint32 id, uint32 at) : spellId(id), atMs(at) {}
    };

    struct BotMem
    {
        uint32 guid = 0;
        State state = State::Idle;
        Spec spec = Spec::Unknown;
        time_t specCheckedAt = 0;
        std::map<std::string, uint32> ids;      // 技能名 �?已学会的最�?rank id
        std::set<std::string> unresolved;       // 只报一次的"没有这个技�?
        std::set<std::string> flags;            // 一次性判断结果（如是否有强化灼烧）

        time_t lastTrinketTry = 0;
        time_t sealAt = 0;       // 上一次成功挂圣印的时间（圣印 30 秒，不用每 tick 重挂）
        std::map<uint32, time_t> failUntil;   // 技能 id → 这个时间点之前别再试（施法被拒的退避）
        std::map<uint32, time_t> lastOk;       // 技能 id → 上次成功时间
        uint32 hbLast = 0;                     // 这只 bot 上次打心跳的时间
        bool insideFsm = false; // Scoped origin: native self-cast API is also used by this FSM.
        bool castThisTick = false;
        // [2026-10-31 站长口径] 本 tick 状态机**有意空着**（TickResult::Hold）：引擎这一手也不许动。
        //   生命周期 = 一个 tick：Tick 开头清零，返回后留到引擎读到为止（引擎的让位判断在 Tick 返回之后）。
        bool holdThisTick = false;
        // [2026-10-31 站长口径] [DPSFSM-THREAT] 诊断的节流（WorldTimer 毫秒，10 秒一条）
        uint32 lastThreatLog = 0;           // [2026-10-31 站长口径] [DPSFSM-THREAT] 诊断节流
        uint32 lastOwnDiag = 0;              // [2026-11-03] combat ownership diagnostic throttle
        // [2026-10-31 站长口径] [DPSFSM-MELEE] 诊断的节流（战士/盗贼共用一个字段：一只 bot 只会是其中一种）
        uint32 lastMeleeLog = 0;
        // [2026-11-23 站长口径] 打断/控制/引导三个切片的节流（毫秒，WorldTimer）
        uint32 kickAt = 0;          // 上次成功打断
        uint32 ccCastAt = 0;        // 上次成功交控制
        uint32 channelCheckAt = 0;  // 引导重判的 1 秒窗口
        uint32 closeDiagAt = 0;     // [DPSFSM-MELEE-CLOSE] 诊断节流
        bool policyLogged = false;
        bool behindWarned = false;
        bool coverageLogged = false;    // 覆盖率断言只打一次
        bool aoeLogDone = false;        // [2026-10-31 站长口径] 冰法 Aoe 的 [DPSFSM-AOE] 诊断只打一次
        std::set<std::string> rankWarned;   // [2026-10-31 站长口径] "没有这条 rank 链/rank 越界"只报一次
        bool modeLogged = false;        // [2026-10-31 S1] 决策模式日志只打一次
        int  mode = 0;                  // [2026-10-31 S1] 本 tick 解析出的 DecisionMode（存 int：
                                        //   枚举声明在 BotMem 之后；TickPolicy 直接读它，不再二次读 conf）
        uint64 encounterOpeningGuid = 0;
        uint32 encounterOpeningInstance = 0;
        uint32 encounterOpeningAt = 0;
        time_t lastBurst = 0;           // [2026-10-31 S2] 上次进入爆发的时间（"早用早 CD"的门）
        int  burstRounds = 0;           // [2026-10-31 站长口径] 冰法进入 Burst 的轮数：
                                        //   急冷(cold snap) 只在第 2 轮及以后放（第一轮先叠 buff/召水元素）
        time_t burstUntil = 0;          // [2026-10-31 站长口径] 本轮爆发的结束时刻：窗口内保持 Burst，
                                        //   让"冰冷血脉 → 饰品 → 水元素 → 急冷"能分几个 tick 依次放完
        // [2026-10-31 站长口径] 宠物（水元素/地狱火/猎人宠物/暗影魔…）是 17 个专精共用的输出单元：
        //   召唤失败只打一条诊断（别每 tick 刷屏），换了 bot 对象（重登）才允许再打一条。
        bool petLogDone = false;        // 宠物召唤失败的诊断只打一次
        Player* petLogBot = nullptr;    // 上次打诊断时的 bot 对象（重登后指针会变 ⇒ 重置一次）
        // [2026-10-31 站长口径] 猎人宠物生命周期守卫（mend/revive/call/create）的节流时间戳，
        //   单位毫秒（WorldTimer）。以前"宠物在不在"根本不归状态机管：召唤/复活全靠引擎，
        //   而假人场景引擎让位 ⇒ 猎人常常整场没有宠物（`[DUMMY] ... pet=0`）。
        uint32 petMendAt = 0;           // 上次尝试 mend pet
        uint32 petReviveAt = 0;         // 上次尝试 revive pet
        uint32 petCallAt = 0;           // 上次尝试 call pet（没有可召唤的宠物时别每 tick 重试）
        bool petCreateSkipLogged = false;   // skip-create(non-scenario) 只打一次
        // [2026-10-31] 猎人时间轴诊断只打一次：把 core 算出来的稳固读条/急速倍率留痕，
        //   方便判断"这一轮用的是 1500 回落值还是真实急速值"。
        bool steadyCastLogged = false;
        // [2026-10-31] 猎人计时器窗口诊断（`hunter_diag=1` 才开，2 秒一条）：取证"为什么没读稳固"
        uint32 hunterDiagAt = 0;
        uint32 hunterRangeMoveAt = 0;
        ObjectGuid tankApproachTarget;
        uint32 tankApproachAt = 0;
        uint32 tankSidestepAt = 0;
        uint32 tankSidestepSpline = 0;
        uint32 tankApproachSpline = 0;
        // [2026-10-31 实测结论] 本核心 **不递减** `m_attackTimer[RANGED_ATTACK]`
        //   （Unit::Update 只递减 BASE_ATTACK/OFF_ATTACK）⇒ getAttackTimer(RANGED_ATTACK)
        //   不会随时间下降，不能当"下一发平射还剩多久"。真实节奏由两个核心事实决定：
        //     ① 自动射击的冷却 = Player::AddCooldown 里 `RecoveryTime(0) + UNIT_FIELD_RANGEDATTACKTIME(2000)`；
        //     ② 每次施法/移动打断自动射击后重挂，核心 `_UpdateAutoRepeatSpell` 先走 0.5s 起手。
        //   所以这里用 `botSpellCounts[75]`（核心每发自动射击都会自增）反推"上一发时刻/观测周期"。
        uint32 autoShotCount = 0;
        uint32 autoShotAt = 0;
        uint32 autoShotInterval = 2000;
        bool autoRepeatWasPresent = false;
        uint32 engRuns = 0;
        uint32 dupDebuff = 0;       // [2026-10-30] 同类 debuff 已被更强/相等效果占住时仍施放的次数（互斥分析用）         // 引擎真正跑过的 tick 数（诊断白字缺口用）
        uint32 movTicks = 0;        // 在移动的 tick 数（移动会打断挥击）
        uint32 skipTicks = 0;       // 因为状态机放了技能而让位给状态机的 tick 数      // "需要背后但没站好"只记一次      // [2026-10-30] "策略里点名但没学会"的日志只打一次             // 本 tick 状态机是否真的放出了技能
        time_t lastEngageLog = 0;              // "咬不上去"日志节流
        time_t lastForeignVictimLog = 0;       // [2026-11-01·A] "打到了别人"（场景外目标）日志节流
        // [2026-11-07 站长口径] prio5 抢占记账（`TryPriorityPreempt()`）：
        //   已经抢过的目标**不再抢** ⇒ 同一个目标不会因为引擎把 victim 换回去而每 tick 来回抖。
        //   脱战（`!bot->IsInCombat()`）时清空 ⇒ 下一场战斗重新开始记；一场副本里最多几十个 guid。
        std::set<ObjectGuid> priorityPreempted;
        uint32 prio5Preempts = 0;              // 累计抢占次数（只做诊断，不参与决策）
        uint32 prio5FailLogAt = 0;             // "抢不动"日志的 10 秒节流（WorldTimer 毫秒）
        time_t lastBehindTry = 0;              // 上一次尝试绕背的时间（别每 tick 都动）
        time_t lastCloseTry = 0;               // 上一次"真够不着就贴上去"的时间
        time_t lastConsLog = 0;                // "自身中心 AoE 放不出"日志节流
        time_t lastPotionTry = 0;              // 上一次尝试喝药水的时间
        time_t lastSummary = 0;
        uint32 castCount = 0;
        std::map<std::string, time_t> prereqLast;   // [2026-10-31] 前置动作按名字记上次施放时间
                                                    //   （图腾必须 60 秒内不重铺；靠 spell id 不可靠）
        uint32 stuckSpellId = 0;      // [2026-10-31] 读条看门狗：当前卡住的法术
        time_t stuckSince = 0;        //                       开始卡住的时间

        uint32 tickCount = 0;
        // [2026-10-31 站长口径] 组动作（macro）的执行状态：价值引擎选中"整组"之后，
        //   这里只负责把选中的那组一步步走完。选择仍然只有价值引擎一处。
        int planId = 0;          // 0=无；1=奥法 3+3（legacy，DpsPolicy.inc）；2=奥法 3+3（mode=5，本文件）
        int planStep = 0;
        // [2026-10-31 站长口径] mode=5 的奥法 3+3：这一轮计划**打的是谁**（换目标/目标死 ⇒ 整组重来）。
        ObjectGuid planTarget;
        uint32 lastArcLog = 0;   // [DPSFSM-ARC] 诊断节流（WorldTimer 毫秒，10 秒一条）
        // [2026-10-31 站长口径] [DPSFSM-ARC] 的本轮窗口计数（打一条清一次）：
        //   arcHolds = 本窗口"有意空着"的 tick 数，arcCasts = 本窗口成功施法数。
        //   空转 GCD 是奥法 dps 的命门（60 秒 27 次 vs 39 次），没有这两个数就只能靠猜。
        uint32 arcHolds = 0;
        uint32 arcCasts = 0;
        // [2026-10-31 站长口径] `arc_diag=1` 时的分支取证（默认关）：本 tick 走了规则表里的哪一条。
        //   'S'=叠层 'F'=寒冰箭 'I'=瞬发 'B'=卡秒奥冲 'M'=蓝不足交回 'H'=Hold 'G'=读条中 '?'=其它状态
        //   [2026-11-01 站长口径] 追加 'C' = 其它读条填充（灼烧 / 奥术飞弹，由填充候选表选出）
        char arcBranch = '?';
        uint32 arcDiagAt = 0;    // 取证日志节流（1 秒一条）
        // 单体3+3：arc33Stacking表示已进入奥冲叠层阶段；planStep仅作诊断。
        bool arc33Stacking = false;
        uint8 arc33FrostCount = 0;
        uint32 lastGemTry = 0;   // 吃法力宝石的节流（没有宝石/还在 CD 时别每 tick 走一遍引擎）
        // [2026-10-31 站长口径] 有蓝职业（奥法/冰法）的耗蓝账本：每次**施法成功**累加 SpellEntry->manaCost。
        //   只写统计、不参与任何决策（改不了施法选择 ⇒ mode=1/2/3/4 的行为不变，只是多一条 [DPSFSM-MANA]）。
        uint64 manaSpent = 0;    // 开测以来累计法力消耗（技能面板消耗，不含 5 秒规则回蓝/药水回复）
        std::map<uint32, uint64> manaCounts; // 上次结算时 bot->botSpellCounts 的快照（id → 成功次数）
        uint32 lastManaLog = 0;  // [DPSFSM-MANA] 日志节流（WorldTimer 毫秒，10 秒一条）
        uint64 lastManaSpent = 0;// 上次打日志时的累计值（便于看出这一段涨了多少，也避免"没变化还刷屏"）
        // [2026-11-01 站长口径] [DPSFSM-FILL] 填充筛选日志的节流（WorldTimer 毫秒，10 秒一条）：
        //   要回答的是"这一手填充为什么是它"——窗口 W / 实际挑中 / 通过过滤的候选数。
        uint32 lastFillLog = 0;
        uint32 lastFillDiag = 0;
        // [2026-11-01 站长口径] `fill_dbg=1` 时候选读条日志的节流（1 秒一条，默认关）：
        //   验收要看的是"寒冰箭 cast≈2500"（旧口径 3000，丢了 SPELLMOD_CASTING_TIME）。
        uint32 lastFillDbg = 0;
        // [2026-11-01 站长口径] 术士·毁灭（mode=5）专用：
        //   lastWarlockLog —— [DPSFSM-WARLOCK] 的 10 秒节流（WorldTimer 毫秒）。
        //   lastCastId     —— 上一次**成功**施放的法术 id（日志里的 last=；CastChecked 成功路径统一记，
        //                      对所有职业只是多写一个字段，不改变任何决策）。
        //   engagedAt      —— 本次交战开始时刻；预测性碎裂使用 shatter_min_engage_ms。
        //   shatterUsed    —— 本场已交过碎裂，避免重复预防性交牌；紧急施放只受原生冷却约束。
        //   dot*           —— "目标预期存活"的采样（同一目标的血量斜率，见 WarlockDotLifetimeSec）。
        uint32 lastWarlockLog = 0;
        uint32 lastCastId = 0;
        uint32 engagedAt = 0;
        bool shatterUsed = false;
        // Only a successful FSM cast creates a recovery obligation. Never cancel
        // a player's/manual aura merely because the bot happens to have it.
        uint32 emergencyFeignSpell = 0;
        bool emergencyVanished = false;
        ObjectGuid emergencyBlindTarget;
        ObjectGuid dotTarget;
        float dotPrevHp = 100.0f;
        uint32 dotPrevAt = 0;
        int dotLastLifeSec = -1;
        float wlManaGap = 0.0f;   // 本 tick 的原始法力缺口（max - cur），[DPSFSM-WARLOCK] 与 life tap 共用
        // [2026-11-01 站长口径] 术士·痛苦/恶魔（mode=5，与毁灭共用 TickWarlockFsmCore）专用：
        //   wlDots    —— 当前目标身上这套 DoT/诅咒已挂几个（[DPSFSM-WARLOCK] 的 dots=，只统计不决策）。
        //   wlMulti   —— 本 tick 参与多目标铺场的敌人数（multidot_max 截断后；单目标恒 1，日志 multi=）。
        //   demoPetAt —— 宠物**第一次被看见在场**的毫秒时刻：恶魔牺牲的"不是刚召唤的"门用它，
        //                宠物不在场就归零（重召后从头计时，不会把召唤的 GCD 白扔）。
        int wlDots = 0;
        int wlMulti = 1;
        uint32 demoPetAt = 0;
        // [2026-11-08] 恶魔牺牲：增益在身上时不补宠（见 `SummonPetIfNeeded()`），只打一次诊断。
        uint32 demoSacSummonLogAt = 0;
        // [2026-11-08] 种子爆炸仇恨预算的诊断节流（30 秒 / 60 秒各一条，不按 tick 刷）。
        uint32 wlSeedThreatLogAt = 0;
        uint32 wlSeedRadiusLogAt = 0;
        // [2026-11-01 实测修正] 诅咒位的重放保护：放出去但读不到目标 debuff 时累计次数，
        //   连续 2 次仍读不到就退避 30 秒（实测一轮 18 次诅咒空转、dps 205、dots 恒 0）。
        int wlCurseTries = 0;
        int drFormFails = 0;   // [2026-11-02] 鸟德枭兽形态连续失败次数（>=3 放弃形态）
        uint32 wlCurseSkipUntil = 0;
        // [2026-11-01 站长口径] 牧师·暗影（mode=5，**GCD 时间轮**）专用：
        //   spBeat / spBeatAt —— 拍钟：`spBeat` 是"现在是第几拍"，`spBeatAt` 是**下一拍开始**的毫秒时刻。
        //                        一拍 = 一个 GCD(1.5s)；引导技（精神鞭笞 3s）额外再吃一拍。
        //   spMbReadyAt       —— 心爆"记账"的可再用时刻：核心没有"还剩多少毫秒"的公开接口
        //                        （`IsSpellReady` 只给 bool），轮上要算"距心爆还有几拍"就只能自己记；
        //                        CD 长度取自模板 `CategoryRecoveryTime` 经 `SPELLMOD_COOLDOWN`
        //                        （强化心爆天赋）修正，与核心 `Player::AddCooldown` 同一条判据。
        //                        **能不能放仍由 `Ready()` 决定**，记账只用于排拍。
        //   spWheelBeat       —— 上一次打 `[DPSFSM-WHEEL]` 的拍号（同一次撞车只报一行）。
        //   spDots / spBeatAct —— `[DPSFSM-PRIEST]` 的 dots=（当前目标挂了几个 DoT）与 beats=（本拍动作）。
        uint32 lastPriestLog = 0;
        int    spBeat = 0;
        uint32 spBeatAt = 0;
        uint32 spMbReadyAt = 0;
        int    spWheelBeat = -1;
        int    spDots = 0;
        char const* spBeatAct = "-";
        //   spDiagAt       —— [DPSFSM-PRIEST-DIAG] 的 10 秒节流（`sp_diag=1` 才打）。
        // [2026-11-01 站长口径] **`ids` 缓存体检提到通用层**（见 SpellId() 上面的 IdsHealthTick）：
        //   原先是暗牧路径专用的 `spIdsCheckedAt`，只救得了暗牧；同一个病（解析失败把 0 永久
        //   缓存 ⇒ 某个技能整场不放）存在于全部 20 个 DPS 专精，所以在通用层做。字段：
        //     idsCheckedAt —— 轮转体检的 5 秒节流（WorldTimer 毫秒；与 idsNegAt 分开计）；
        //     idsCursor    —— 下一次要检查的条目下标（**一次只查一条**，绝不全表扫描）；
        //     idsNegAt     —— 负缓存（解析成 0）**立刻重解析**的 5 秒节流；
        //     lastIdsLog   —— `[DPSFSM-IDS] <bot> reparse <name>` 的 5 秒节流（验收要看，但别刷屏）；
        //     holdIntent   —— 本 tick 专精**显式登记**的"有意空着"原因（`HoldWait()`）；
        //                     Tick() 的 Hold 通用兜底读它：没登记且 GCD 没锁 ⇒ 降级 Decline。
        uint32 idsCheckedAt = 0;
        uint32 idsCursor = 0;
        uint32 idsNegAt = 0;
        uint32 lastIdsLog = 0;
        char const* holdIntent = nullptr;
        uint32 spDiagAt = 0;
        // [2026-11-01 站长口径] 法师·火法（mode=5）专用（详见 DpsFsm.cpp 的“法师·火法”一节）：
        //   fireFbSinceScorch —— 自上次补灼烧以来**放出的火球数**：维护节奏的**主**判据
        //                        （叠满后每 scorch_refresh_fireballs(8) 发火球补一次 ≈ 24 秒）；
        //   fireScorchTries   —— 已放过几次灼烧（配合"从没见过 debuff"判定没有强化灼烧天赋）；
        //   fireScorchSeen    —— 真的见过层数 > 0（天赋在，debuff 会挂上）⇒ 静态事实缓存，不跨轮清；
        //   fireScorchPending / Before —— 刚补过一发灼烧、还没核对（被抵抗的判据）；
        //   fireScorchForce   —— 抵抗后的"**立刻**再补一次"（下一手直接补，不再等 8 个火球）；
        //   fireScorchResent  —— 本轮维护已经重补过一次（重补只做一次，不退化成链）；
        //   fireFlameToggle   —— 烈焰风暴 7 级 / 6 级交替计数（两级地面火池互不覆盖）；
        //   fireBurstDone     —— 三套爆发表里已经开过的轮次（位掩码：1 起手 / 2 尾轮 / 4 斩杀 / 8 急冷）；
        //   fireBurstRound / Want* —— 当前这一轮要放哪些牌（Burst 状态里按它出手）。
        uint32 lastFireLog = 0;
        int    fireFbSinceScorch = 0;
        int    fireScorchTries = 0;
        bool   fireScorchSeen = false;
        bool   fireScorchPending = false;
        int    fireScorchBefore = 0;
        bool   fireScorchForce = false;
        bool   fireScorchResent = false;
        int    fireFlameToggle = 0;
        int    fireBurstDone = 0;
        int    fireBurstRound = 0;
        bool   fireBurstWantIcy = false;
        bool   fireBurstWantComb = false;
        bool   fireBurstWantTrinket = false;
        // [2026-11-01 站长口径] 圣骑士·惩戒（mode=5）专用：
        //   retPrevSwingMs —— 上一次读到的 BASE 平砍计时（毫秒）。核心 `Unit::Update` 每 tick 递减
        //                     `m_attackTimer[BASE_ATTACK]`，平砍成功后会 `resetAttackTimer()` 跳回攻速
        //                     ⇒ "读数突然变大（> 旧读数 + 800ms）"就是刚过了一刀；用它记平砍数，
        //                     不维护任何影子计时器（RANGED 那个死值更不能用）。
        //   retSwings      —— 距上次圣印舞已经过去的平砍数（twist_every_swings 的输入）。
        //   retTwistCount  —— 本场累计舞次数（[DPSFSM-RET] 的 twists=，验收"真的切了"）。
        //   retEngagedAt   —— 本场交战开始的毫秒时刻（fight_length_est / burst_delay 用它判断"开打多久"）。
        //   retBurstUntil  —— 本轮爆发的结束时刻：窗口内保持 Burst，让"复仇之怒 → 饰品 → 药水"跨几个 tick 放完。
        //   retNeedSeal   —— 审判刚放完、下一轮圣印必须立刻补（审判会吃掉当前圣印）。
        //   retRestoreSeal—— 刚舞过（当前挂的是鲜血/正义），要回到命令圣印；只在**非窗口**时回切，
        //                     否则回切本身也会在 400ms 内触发一次双印，破坏"2 刀 1 舞"的节奏。
        //   retTarget      —— 本场的目标；换目标 = 换一场战斗（计数/计时全清）。
        uint32 lastRetLog = 0;
        uint32 retSwings = 0;
        uint32 retTwistCount = 0;
        int    retPrevSwingMs = -1;
        uint32 retEngagedAt = 0;
        uint32 retBurstUntil = 0;
        bool   retNeedSeal = false;
        bool   retRestoreSeal = false;
        ObjectGuid retTarget;
        // [2026-11-01 站长口径] 萨满·图腾子系统（元素/增强共用）—— **自己记账，不看槽位**。
        //   核心事实（KNOWN_ISSUES §10.53 实证）：施放图腾后 `GetTotemGuid(slot)` 仍是空的
        //   （召唤走 SPELL_EFFECT_SUMMON，没登记成玩家的图腾槽位）⇒ 一旦按槽位判空，
        //   每 tick 都认为"这槽没图腾"，GCD 全喂给图腾（实测 25 秒 20 次法力之泉、元素萨 dps 0~250）。
        //   ⇒ 每个槽登记三样：**什么时候插的**（totemCastAt）、**插的是哪个法术**（totemEntry，
        //     用来识别"换图腾组"）、**插在哪里**（totemPos，队伍移动 > totem_range 就重插）。
        //   totemExpireAt = totemCastAt + 该法术的 Duration（拿不到按 120 秒兜底），
        //   剩余 < totem_refresh_ms(3000) 就补 —— 四条判据见 DpsFsm.cpp → ShTotemNeed()。
        uint32 shTotemThreatAt = 0;
        uint32 shTotemThreatMap = 0;
        uint32 shTotemThreatInstance = 0;
        bool shFearFoe = false;
        bool shFearCasting = false;
        bool shSpellFoe = false;
        bool shEarthRescue = false;
        bool shFireBurst = false;
        uint32 bossPullPumpLogAt = 0;
        bool openingHoldThisTick = false;
        ObjectGuid bossPullAdmitted;
        time_t bossPullAdmittedRequest = 0;
        uint32 spreadLogAt = 0;
        uint32 spreadAdjustAt = 0;      // 上一次"就近分散"挪位（节流 1.5 秒）
        // Throttle for [DPSFSM-HEAL-EXCLUDE]: patients silently dropped by range/LOS.
        // 被距离/视野丢弃的病人此前完全无记录，导致"没奶"查不到原因。
        uint32 healExcludeAt = 0;
        // [2026-11-17] 馆长选球缓存（BuildSnapshot 每 tick 多次调用，500ms 才重扫一次）。
        ObjectGuid encounterFocus;
        bool openingMisdirectionCast = false;
        uint32 curatorPickAt = 0;
        ObjectGuid curatorPick;
        // [2026-11-19] 馆长无球判定：本实例内**所有存活光芒**（含不可达/无视野）
        //   都算数。只有 0 个时才允许对 Boss 开本职业既有爆发；有球绝不抢球目标。
        uint32 curatorBurstLogAt = 0;
        ObjectGuid totemObserved[MAX_TOTEM_SLOT];
        uint32 totemCastAt[MAX_TOTEM_SLOT] = {};
        uint32 totemEntry[MAX_TOTEM_SLOT] = {};
        uint32 totemExpireAt[MAX_TOTEM_SLOT] = {};
        float  totemPos[MAX_TOTEM_SLOT][3] = {};
        // 图腾舞（增强，可选）：空气槽 风怒 → 立刻优雅 → twist_period_ms(10s) 后换回风怒。
        //   phase 0=该挂风怒 / 1=风怒已挂、等切优雅 / 2=优雅期、等切回。
        int    twistPhase = 0;
        uint32 twistNextAt = 0;
        // 萨满诊断/验收字段（只用于日志，不参与决策）：
        uint32 lastShLog = 0;          // [DPSFSM-SH] 10 秒节流
        uint32 lastShDiag = 0;         // [DPSFSM-SH-DIAG] 10 秒节流（sh_diag=1 才打）
        bool   shClOk = false;         // 这一手是否走"闪电链优先"（蓝 ≥ cl_mana_min）
        int    shLightningShield = 0;  // 闪电盾层数（AuraStacks/charge 取大，见 ShLightningShieldStacks）
        uint32 lsCastAt = 0;           // 上一次补闪电盾的时刻（防"引擎水盾 ↔ 我方闪电盾"互顶时紧着补）
        // [2026-11-01 实测] **护盾归状态机**（`sh_ls_own`，方案 A）的两个验收计数：
        //   shLsCasts —— 本场真补上去的闪电盾次数（成功施法，含 Prep 里的第一次）；
        //   shLsGated —— 本场**占住施法闸门**的 tick 数（返回 Acted 但没施法 ⇒ 引擎的
        //                `m_fsmCastLock` 合上）：既含"盾没了、GCD 正锁着"的 tick，
        //                也含 ③-1 那条通用的"交回引擎前先占住闸门"。
        //   正式计数见 `[DPSFSM-SH-LS]`，不参与决策。
        uint32 shLsCasts = 0;
        uint32 shLsGated = 0;
        uint32 shEarthShocks = 0;      // 本场地震击次数（层数达标才震）
        uint32 shTotemCasts = 0;       // 本场补图腾次数（验收"图腾真的在补"）
        // [2026-11-01 站长口径] A. **脱战准备阶段**补过的图腾次数（`[DPSFSM-SH-PREP]` 的 #n）：
        //   开打前插了几个，就看正式计时前有几条 PREP 行 —— 这是 prep_seconds A/B 的直接证据。
        uint32 shPrepCasts = 0;
        // [2026-11-02 站长口径] **全职业开打前准备**（`DpsFsm.cpp → TickPrep()`）的记账：
        //   prepCasts    —— 本场准备动作成功次数（只写给日志/验收，不参与决策）；
        //   prepFailAt   —— item → 上次**放失败**的时刻：5 秒内不再重试这一项
        //                   （失败就跳过、继续下一项，绝不在准备阶段空转卡死整场）；
        //   prepSkipLogAt —— item → 上次打 `skip reason=` 日志的时刻（同一 bot 同一 item 10 秒最多一条，
        //                   但每个 item 的第一次失败一定可见 ⇒ 不静默）。
        uint32 prepCasts = 0;
        // Short-lived route intent, not an attack target. Only the owning FSM casts.
        ObjectGuid prepDriver;
        ObjectGuid prepTarget;
        uint32 prepMap = 0;
        uint32 prepInstance = 0;
        uint16 prepStage = 0;
        uint32 prepRequestedAt = 0;
        uint32 prepReadyAt = 0;
        uint32 prepWaitLogAt = 0;
        uint32 prepAdmissionLogAt = 0;
        bool prepWasReady = false;
        bool prepResourcesReady = false;
        bool prepRecovering = false;
        // Prep soft-barrier bookkeeping (driver side): first time a member blocked the
        // current prep window, the throttle for the timeout line, and the re-arm throttle
        // used when the 30 s window has lapsed.
        std::map<uint32, uint32> prepBlockedAt;
        uint32 prepTimeoutLogAt = 0;
        uint32 prepRearmAt = 0;
        uint32 prepRearmCount = 0;
        bool prepTimedOut = false;
        bool prepManaSkipLogged = false;
        std::set<uint32> prepResetLogged;
        // [2026-11-05 修复·德鲁伊准备形态死锁] **稳定原形态意图**（两字节，只在准备/恢复路径用）：
        //   prepRole     —— 1=猫 2=熊（0=还没有证据）。只由正面证据写入（见 `DrResolveRole()`）；
        //                   **FORM_NONE / 脱形态 / 死亡 / 窗口过期都不是证据**，不能把熊降级成猫。
        //                   这是“熊角色”的唯一稳定来源：脱形态喝水/补 MotW 后仍按它回巨熊，
        //                   `TankKindOf()` 也读它（否则坦克图会跟着形态一起消失）。
        //   prepOrigForm —— 为补 buff / 喝水**主动脱掉**、还要补回来的那个形态（ShapeshiftForm；0=没有）。
        uint8 prepRole = 0;
        uint8 prepOrigForm = 0;
        std::map<std::string, uint32> prepFailAt;
        uint32 lastCombatUpkeepAt = 0;
        std::map<std::string, uint32> prepSkipLogAt;
        // [2026-11-02 站长口径·不许兜底] 准备项的**累计失败次数**：只用于 `[DPSFSM-PREP-FAIL]`
        //   日志的 fails=<n> 字段（10 秒一条，带 id/ready/can/res/form/mana/auras 根因判据）。
        //   **不**做"失败 N 次就放弃/降级"—— 放不出来就每 tick 继续试 + 长鸣，把问题暴露出来。
        std::map<std::string, uint32> prepFails;
        // 本场（= 同一个目标）的一次性开手：Aoe 起手只放一次火元素新星；开门准备只做一次
        bool   shAoeNova = false;
        ObjectGuid shTarget;
        uint32 shEngagedAt = 0;
        // 风怒武器 3 秒 ICD 的**观测值**（核心不暴露 proc 冷却，只能看 proc 法术的冷却边沿；
        //   -1 = 还没观测到 / 没附风怒武器）。只做日志，不做微延迟对齐。
        int    wfIcdMs = -1;
        int    wfLastProcAt = 0;
        uint32 wfProcs = 0;
        bool   wfReadyPrev = true;
        // [2026-11-01 站长口径] 德鲁伊 · 野性（猫，mode=5）—— **能量跳相位的排程机**专用记忆。
        //   状态的核心不是"现在有多少能量"，而是"距离下一跳回能还有多久"（能量 2 秒一跳、20 点）。
        //   核心**没有** `m_regenTimer` 的公开接口（Unit.h 里是 protected）⇒ 相位只能观测：
        //   本 tick 的能量比上一 tick 多、且增量是"一跳的量"（5~50）⇒ 记一次回能跳。
        //     drTickAt     —— 最近一次观测到回能跳的毫秒时刻；
        //     drTickPeriod —— 观测到的跳间隔（默认 2000ms；假人服 Rate.Energy 不是 1 时以观测为准）；
        //     drEnergyPrev —— 上一 tick 的能量读数（跳的检测用）；
        //     drShifts     —— 本场成功变身次数（[DPSFSM-DRUID] 的 powershifts=，验收"真的变了"）；
        //     drFuror      —— 有没有"激怒"（Furor）天赋：**没有就不变身**（变身会把能量清零、却不给 40）；
        //                     判据与核心同一条：被动 dummy aura 的 SpellIconID == 238；
        //     drShiftAt    —— 上一次变身的毫秒时刻（形态 1 秒冷却/日志用）。
        uint32 drTickAt = 0;
        int    drTickPeriod = 2000;
        int    drEnergyPrev = -1;
        uint32 drShifts = 0;
        uint32 drLastLog = 0;
        bool   drFuror = false;
        bool   drFurorChecked = false;
        uint32 drShiftAt = 0;
        ObjectGuid drTarget;
        uint32 drEngagedAt = 0;
        int    drFurorLoggedPeriod = 0;   // 首次确定 furor/period 的诊断只打一次
        uint32 drDiagAt = 0;              // `dr_diag=1` 时"等一跳/变身"判据的取证节流（2 秒一条）
        // [2026-11-01 实测] `powershift_min_mana_pct`（默认 35）的判据结果：
        //   1 = 变完还剩 >= 该比例（允许变身）/ 0 = 会被蓝量门挡住（这次改成等一跳）。
        //   只用于 `[DPSFSM-DRUID] ... shiftGate=` 的 A/B 取证，不参与别的决策。
        int    drShiftGate = 0;
        // [2026-11-01 站长口径] B. 猫德**主动回蓝**的验收计数（只写日志与报告，不参与决策）：
        //   drPotions    —— 本轮喝法力药水次数（`mana_potion_pct` 阈值）；
        //   drInnervates —— 本轮给自己放激活次数（`innervate_pct` 阈值）。
        uint32 drPotions = 0;
        uint32 drInnervates = 0;
        // [2026-11-01 站长口径] **治疗（HealCore，四治疗共用）** —— 只装"病人状态 + 统计"，
        //   配置（技能名/阈值）在 HealCfgFor() 那张表里，不在这里。
        //   healWatch   —— guid → 受伤速率窗口（预读的唯一输入，见 HealWatch 注释）；
        //   healPending —— 已经放出去、还没落地的**一次**治疗（治疗都是单目标，不需要队列）；
        //   healCasts/healEff/healTheory/healOver —— 本场累计（验收数字，只写不参与决策）；
        //   hps*Win     —— 最近 10 秒窗口的累计（[DPSFSM-HPS] 用，打一条清一次）；
        //   lastHealLog / lastHpsLog —— 两条日志各自的节流（WorldTimer 毫秒）；
        //   healTargetGuid —— 本 tick 选中的病人（只用于日志/诊断，不跨 tick 做决策）。
        std::map<uint32, HealWatch> healWatch;
        HealPending healPending;
        uint32 healCasts = 0;
        uint32 healEff = 0;
        uint32 healTheory = 0;
        uint32 healOver = 0;
        uint32 hpsWinStart = 0;
        uint64 hpsCoreRawStart = 0;
        uint64 hpsCoreEffectiveStart = 0;
        uint32 hpsWinEff = 0;
        uint32 hpsWinTheory = 0;
        uint32 hpsWinOver = 0;
        uint32 hpsWinCasts = 0;
        uint32 lastHealLog = 0;
        uint32 lastHpsLog = 0;
        uint32 healTargetGuid = 0;
        // [2026-11-05][DISC] 戒律牧专属生存层（TickHealDiscLead）的诊断节流：
        //   `discLogAt` = 上一条 `[DPSFSM-DISC]` 的毫秒时刻（3 秒一条，绝不刷每 tick）；
        //   只写日志，不参与任何决策。
        uint32 discLogAt = 0;
        // [2026-11-01 站长口径] **奶德 HoT 模型** 专用记忆（其它治疗恒 0，不参与决策）：
        //   hotLastLog —— [DPSFSM-HOT] 的 10 秒节流；
        //   hotRolls   —— 本场"补花次数"（lifebloom 真正放出去的次数，验收"三花不断档"）；
        //   hotTgt     —— 最近一次补花/铺 HoT 的目标（只给日志用）；
        //   hotNsUsed  —— 自然迅捷+治疗之触 交出去过几次（验收救急路径有没有走到）。
        uint32 hotLastLog = 0;
        uint32 hotRolls = 0;
        uint32 hotTgt = 0;
        uint32 hotNsUsed = 0;
        // [2026-11-01 站长口径] 坦克常驻 HoT/护盾（大地之盾）上一次**真的挂上去**的时刻：
        //   只用来做"最多每 tank_hot_recast_ms 挂一次"的节流，防止读取口径出岔子时把 GCD 全烧在重挂上。
        uint32 healTankHotAt = 0;
        // [2026-11-08] **开场预读（opening）**：坦克 pull pending/started 或实际接战
        //   时，在坦克还满血的时候先起一发直疗。判据只读 pull 信号/接战信号，
        //   不等 HP 缺口、也不等 3 秒受伤速率窗口。
        //   enemy/patient 用 guid 跨 tick 保存；phase 变化（pending→started→engaged）
        //   允许每个阶段各预读一次，避免 pending 太早被取消后再也接不上。
        ObjectGuid healOpeningPatient;
        ObjectGuid healOpeningEnemy;
        uint32 healOpeningAt = 0;        // 本次 opening 第一次被看见的时刻
        uint32 healOpeningLastSeen = 0;  // 最近一次仍有效的时刻（失效 3 秒后清状态）
        uint8  healOpeningPhase = 0;     // 1=pending 2=started 3=engaged
        uint8  healOpeningUsedPhase = 0; // 已经为哪个阶段起过预读
        uint32 healOpeningCancelAt = 0;  // 最近一次取消预读的时刻（诊断节流）
        bool   healOpeningLogged = false;
        // [2026-11-08] 仇恨门宠物暂停：记录身份和原动作限制；1.5秒无刷新后撤销本次限制。
        //   `MeleeAttackStop` 本身不清 victim；这里只暂停宠物，不永久改成被动。
        uint32 offenseSuspendAt = 0;
        bool   offensePetStateSaved = false;
        uint8  offensePetStatePrev = 0; // bits: original actions-disabled / combat-script status
        ObjectGuid offensePetGuid;
        // [2026-11-01 站长口径] **坦克（第 1 层：仇恨/生存/嘲讽/加怪）** 专用记忆。
        //   Survival 的输入是**受伤速率**，不是当前血量 ⇒ 自己按血量差做速率估计：
        //     tankHpAt / tankHp —— 上一次采样的毫秒时刻与血量；
        //     tankDmgRate       —— 观察到掉血的速率（HP 点/秒，2 秒时间常数的 EMA：
        //                          停手/被加血后 2 秒内自然衰减，不会被一次尖刺钉死）。
        //   其余都是验收计数（只写日志与报告，不参与决策）。
        uint32 tankHpAt = 0;
        uint32 tankHp = 0;
        float  tankDmgRate = 0.0f;
        uint32 tankLastLog = 0;         // [DPSFSM-TANK] 10 秒节流
        uint32 tankTaunts = 0;
        uint32 tankPickups = 0;
        ObjectGuid tankInterceptTarget;
        uint32 tankInterceptStartedAt = 0;
        uint32 tankInterceptAttemptAt = 0;
        uint32 tankSurvivals = 0;
        // [2026-11-01 站长口径·防护骑] 嘲讽**来源**计数（验收字段 `taunt=rd|reckoning` 的出处）：
        //   tankTauntRd     —— righteous defense 放出去的总次数（= direct + help）；
        //   tankTauntRdDir  —— 其中"按站长口径直接对敌人放"成功（核心支持重定向后这一段自然增长）；
        //   tankTauntRdHelp —— 其中"对正在被打的友方目标放"成功（TBC 核心的真实语义）；
        //   tankTauntReck   —— hand of reckoning 放出去（TBC 库里没有这个 id ⇒ 正常恒 0）。
        //   tankLastTauntSrc —— 最近一次成功嘲讽的来源短名（只给 [DPSFSM-TANK] 用）。
        uint32 tankTauntRd = 0;
        uint32 tankTauntRdDir = 0;
        uint32 tankTauntRdHelp = 0;
        uint32 tankTauntReck = 0;
        char const* tankLastTauntSrc = "none";
        uint32 tankRdLogAt = 0;         // "对敌人直接放被拒"诊断的 30 秒节流
        // [2026-11-01 站长口径·防护骑] **"可能不存在"的两个技能只解析一次**：
        //   `hammer of the righteous`(53595) 与 `hand of reckoning`(62124) 在 TBC 库里都不存在，
        //   `SpellId()` 的负缓存每 5 秒会重解析一次并打一条 `[DPSFSM-IDS] reparse`（实测刷屏）。
        //   这两个 id 一个场景内不会变 ⇒ 解析一次记下来（0 = 不会/不存在，之后直接跳过）。
        bool palOptIdsDone = false;
        uint32 palHammerId = 0;
        uint32 palReckId = 0;
        // 防护骑保命技"为什么没放出去"的节流（**按法术 id 分**：DP 与圣疗同一 tick 都会失败，
        //   共用一个时间戳会把第二条说明吞掉 —— 实测圣疗的失败原因一次都没打出来过）。
        std::map<uint32, uint32> tankSurvLogAt;

        // ---- [2026-11-01 站长口径] A. per-spell 伤害账本 ----
        //   数据来源（**真值**）：`Player::botDamageDealt`（核心 Unit.cpp → DealDamage 里对 bot 的
        //   累计伤害），`Player::botMeleeHits`（免伤事件里"没有 spellInfo"的那一部分 = 白字/无模板）。
        //   拆分方式（**估算**）：按下面 `dmgExpect` 里自己排的落地事件把总量切开 ——
        //   直伤在"读条结束"落地，DoT 按 period 每跳一次。归因不上的部分单列 `dmgUnattributed`，
        //   所以 `pct` 之和 + 白字 + unattributed = 100（绝不把差额平摊给某个技能）。
        uint64 dmgSeenTotal = 0;                    // 上次采样到的 botDamageDealt
        uint64 dmgSeenMelee = 0;                    // 上次采样到的 botMeleeHits
        uint32 dmgSeenAt = 0;                       // 上次采样时刻（毫秒；0 = 还没采过，需要对齐基线）
        std::map<uint32, uint64> spellCountsSeen;   // botSpellCounts 的快照（id → 成功次数）
        std::map<uint32, uint64> dmgBySpell;        // spellId → 已归因伤害（id=0 = 白字/无模板）
        std::map<uint32, uint64> hitsBySpell;       // spellId → 已归因的伤害事件数（DoT 按"跳"计）
        uint64 dmgUnattributed = 0;                 // 归因不上的伤害（触发/饰品/别人的来源）
        uint32 dmgSoft = 0;                         // 软归因次数（预测时刻偏了，见 DmgSync ⑤）
        uint32 dmgSoftMaxGap = 0;                   // 软归因里最大的一次偏差（毫秒，只用于判断精度）
        std::vector<DmgExpect> dmgExpect;           // 待落地的伤害事件（不保证有序，入队时按需排序）
        uint32 lastDmgLog = 0;                      // [DPSFSM-DMG] 的 10 秒节流
        // ---- [2026-11-01 站长口径] B. NearbyEnemy 的日志节流 ----
        uint32 lastNearLog = 0;                     // [DPSFSM-NEAR] 的 10 秒节流
        // ---- [2026-11-02 PERF] 三道闸门 + 300ms 缓存 + 度量 ----
        //   闸门 B：上次**真正做出决策**的时刻（毫秒）。读条/GCD 那两 tick 不推进它 ——
        //   否则 GCD 一转好还要再白等 100ms。
        uint32 lastDecisionMs = 0;
        //   本 tick 是否过了全部闸门（只给度量用：avg_us 只统"真决策"，不被早退稀释）
        bool decisionThisTick = false;
        //   闸门 C：快照里那批**贵数据**（pack/engaged/仇恨/nearby）的统一缓存（300ms）。
        //   ⚠️ 缓存带 target 指纹：换目标必须立刻重算（仇恨/nearby 都是"对当前目标"的口径）。
        uint32 scanCacheAt = 0;
        bool scanCacheValid = false;
        ObjectGuid scanCacheTarget;
        int cPack10 = 0, cPack30 = 0, cEng10 = 0, cEng30 = 0;
        // [2026-11-23 站长口径] AOE 口径改成"技能能打到的怪"后的缓存值
        int cAoe10 = 0, cAoe30 = 0;
        float cMyThreat = 0.0f, cTankThreat = 0.0f;
        bool cTankAlive = false;
        std::vector<Snapshot::NearbyEnemy> cNearby;
        //   度量（`[DPSFSM-PERF]` 每 30 秒一条）：
        //     perfSumUs/perfMaxUs —— 决策耗时（微秒，std::chrono）；perfDecisions —— 决策次数；
        //     perfScans —— 这只 bot **实际**发动过的扫描次数（共享刷新 + 回退自扫）。
        uint32 perfLogAt = 0;
        uint64 perfSumUs = 0;
        uint32 perfMaxUs = 0;
        uint32 perfDecisions = 0;
        uint32 perfScans = 0;
        // [2026-11-02 站长口径] **调度延迟**：状态机两次被调用的间隔（ms）。
        //   这才是"并发把一个 bot 拖慢多少"的直接指标：世界线程过载时，单次决策再便宜也没用，
        //   因为 bot 根本轮不到，决策间隔会从 100ms 涨到秒级。
        uint32 perfLastCallMs = 0;
        uint64 perfGapSum = 0;
        uint32 perfGapMax = 0;
        uint32 perfGapCount = 0;
    };

    std::mutex s_disabledMutex;
    // [2026-11-02] 最近一次"有 bot 在战斗"的时刻（ms），给战斗内更密更新用
    std::atomic<uint32> s_lastCombatMs{0};
    std::map<uint32, std::set<ObjectGuid>> s_scenarioTargets;   // guid → 这一轮"自己的"假人
    std::map<uint32, uint32> s_scenarioRun;                      // guid → 登记它的 runId
    // [2026-11-01 站长口径] guid → 已经做过"轮间重置"的 runId。单独一张表而不是复用 s_scenarioRun：
    //   s_scenarioRun 在 ClearScenarioTargets / 空目标集时会被抹掉，抹掉后再登记同一个 runId 会
    //   被误判成"新一轮"而二次重置（多打一条 [DPSFSM-RESET]）。runId 单调递增，这张表只增不减。
    std::map<uint32, uint32> s_resetRun;
    // [2026-11-01 站长口径] 治疗场景：治疗者 guid → 病人集合 / 主坦 guid / 登记它的 runId。
    //   与 s_scenarioTargets 分开，是因为语义不同（"要治谁" ≠ "要打谁"），而且治疗者
    //   往往**没有**敌对目标 —— 复用同一张表会让 EngageScenarioTarget 把治疗者拽去咬人。
    std::map<uint32, std::set<ObjectGuid>> s_healTargets;
    std::map<uint32, uint32> s_healTank;
    std::map<uint32, uint32> s_healRun;
    // [2026-11-01 站长口径] 坦克场景标记：guid 这一轮按**坦克图**跑（熊德靠它区分"猫/熊"）。
    //   与 s_scenarioTargets 独立：坦克可能这一轮还没有敌对目标（Prep 补姿态/变熊）。
    std::set<uint32> s_scenarioTank;
    // [2026-11-01 站长口径] **准备窗口**（`prep_seconds`）：guid → 窗口结束的绝对毫秒
    //   （`WorldTimer::getMSTime()` 口径）。窗口内状态机不接战、只跑 Prep（萨满 = 四槽图腾）。
    //   只有 SimScenario 会登记 ⇒ 副本里恒空，行为与以前完全一致。
    std::map<uint32, uint32> s_scenarioPrep;
    std::map<uint32, uint32> s_petLogAt;                         // [2026-10-31] guid → 上次打 [DPSFSM-PET] 周期日志的毫秒时刻
    std::map<uint32, uint32> s_petStuckAt;                       // [2026-10-31] guid → "在追但贴不上且没在动"的起始毫秒时刻
    std::map<uint32, uint32> s_armsDiagAt;                       // [2026-11-01] guid → [DPSFSM-ARMS-DIAG] 的 10 秒节流

    std::mutex s_memMutex;
    std::unordered_map<uint32, std::unique_ptr<BotMem>> s_mem;

    // [2026-11-08 站长口径] **队伍级集火**：集火是团队行为，不是每个 bot 各自抢。
    //   坦克选中目标（按 ai_playerbot_priority_target 排序）后发布到这里，其余 DPS 跟随，
    //   避免"各抢各的"把火力摊到不同怪上（实测 557：召唤者 18313 一直没人打）。
    //   key = (mapId << 32) | instanceId，避免不同副本实例互相串。
    std::mutex s_focusMutex;
    std::map<uint64, std::pair<ObjectGuid, uint32>> s_focusTarget;

    inline uint64 FocusKey(Map* map)
    {
        if (!map)
            return 0;
        return (uint64(map->GetId()) << 32) | uint64(map->GetInstanceId());
    }

    inline void PublishGroupFocus(Map* map, Unit* target, uint32 nowMs)
    {
        if (!map)
            return;
        std::lock_guard<std::mutex> lock(s_focusMutex);
        s_focusTarget[FocusKey(map)] = std::make_pair(
            target ? target->GetObjectGuid() : ObjectGuid(), nowMs ? nowMs : 1);
    }

    inline Unit* GetGroupFocus(Map* map, uint32 nowMs, uint32 maxAgeMs)
    {
        if (!map)
            return nullptr;
        ObjectGuid guid;
        uint32 at = 0;
        {
            std::lock_guard<std::mutex> lock(s_focusMutex);
            auto it = s_focusTarget.find(FocusKey(map));
            if (it == s_focusTarget.end())
                return nullptr;
            guid = it->second.first;
            at = it->second.second;
        }
        if (!guid || !at)
            return nullptr;
        if (WorldTimer::getMSTimeDiff(at, nowMs ? nowMs : 1) > maxAgeMs)
            return nullptr;
        return map->GetUnit(guid);
    }

    BotMem* Mem(uint32 guid)
    {
        std::lock_guard<std::mutex> lock(s_memMutex);
        std::unique_ptr<BotMem>& slot = s_mem[guid];
        if (!slot)
        {
            slot.reset(new BotMem());
            slot->guid = guid;
        }
        return slot.get();
    }

    double TP(BotMem* m, char const* key, double def)
    {
        (void)m;
        (void)key;
        return def;
    }

    // ==========================================================================
    // [2026-10-31 S1] 决策模式：**一个键取代四个布尔**
    //   旧口径 value / policy / pselect / pauto 是历史叠加出来的：
    //     - pselect 只在 policy=1 时被读；pauto 又只在 pselect=1 时被读
    //       ⇒ 4 个布尔理论 16 态，实际有意义的只有 4 种（另有 value 引擎 1 种）。
    //     - 典型哑弹：pauto=1 但 pselect=0 完全不生效；policy 没开时 pselect/pauto 全废。
    //   新口径只有一个键 `mode`（数值，便于 Optuna 当 categorical 采样）：
    //     0 legacy            手写 Tick<Class>（现默认）
    //     1 table             策略表，顺序"第一条能放就放"
    //     2 table_scored      策略表 + 表内两遍打分
    //     3 table_scored_book 2 + 法术书表外候选（w_offtable 打折后参与同一把尺子）
    //     4 value             价值引擎（TickValue）
    //   旧四键仍会被读一次做**自动迁移**，并打一条 WARN 告诉该写 `mode=N`；
    //   tuner 的 `k=v` 里也常直接带旧键，所以兼容层保留到调参脚本改完再删。
    // 详见 dev/DESIGN_dps_fsm.md §1。
    // ==========================================================================
    // 名字避开 ai::Engine（经典策略引擎），别让两个 Engine 在同一命名空间打架。
    enum class DecisionMode { Fsm = 5 };

    char const* DecisionModeName(DecisionMode)
    {
        return "fsm";
    }

    bool ModeIsScored(DecisionMode)
    {
        return false;
    }

    bool ModeIsBook(DecisionMode)
    {
        return false;
    }

    DecisionMode ResolveMode(BotMem*, bool& derivedFromLegacy)
    {
        derivedFromLegacy = false;
        return DecisionMode::Fsm;
    }

    int   AoEPack(BotMem* m)  { return int(TP(m, "aoe_pack", 3.0)); }
    bool KargathSingleTarget(Player* bot)
    {
        return ai::kargath::Active(bot) && !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot);
    }
    // [2026-11-02 修·副本拉整间房] AoE 判据读哪一列：
    //   `aoe_require_engaged`（默认 1）= 只数**已进战**；设 0 = 回旧行为（pack，含站桩怪）。
    //   诊断日志仍然打 pack10/pack30 原值，不混用。
    int AoeCount10(Snapshot const& s, BotMem* m)
    {
        if (KargathSingleTarget(s.bot)) return 0;
        return s.aoe10;
    }
    int AoeCount30(Snapshot const& s, BotMem* m)
    {
        if (KargathSingleTarget(s.bot)) return 0;
        return s.aoe30;
    }
    float AoERange(BotMem* m) { return float(TP(m, "aoe_range", 11.0)); }
    float BurstHp(BotMem* m)  { return float(TP(m, "burst_hp", 20.0)); }

    // 名字 → id：先问引擎（它已经处理了中英文/DBC 名称匹配），再顶到"已学会的最高 rank"。

    // 省蓝等级 > 1 时引擎会给最低 rank，所以这里一定要自己往上爬 spell_chain。

    // [2026-10-30 修] 兜底：直接按名字扫 bot 自己的法术表，取**最高 rank**。
    //   为什么需要它：引擎的 "spell id" 值（SpellIdValue）会过滤 `IsPassiveSpell`，而姿态(战斗/狂暴姿态)、
    //   图腾这类"形态/召唤"法术正是被过滤掉的一类 ⇒ 值返回 0 ⇒ 状态机整条技能表静默失效
    //   （实测：狂暴战整场 0 次旋风斩，日志只有一句"没有可用技能 'berserker stance'"）。
    uint32 ScanSpellbookByName(Player* bot, char const* name)
    {
        SpellEntry const* best = nullptr;
        for (PlayerSpellMap::const_iterator itr = bot->GetSpellMap().begin(); itr != bot->GetSpellMap().end(); ++itr)
        {
            uint32 const id = itr->first;
            if (itr->second.state == PLAYERSPELL_REMOVED || itr->second.disabled)
                continue;
            SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
            if (!entry || !entry->SpellName[0])
                continue;
            if (stricmp(entry->SpellName[0], name) != 0)
                continue;
            if (!best || sSpellMgr.IsSpellHigherRankOfSpell(id, best->Id)
                || (!sSpellMgr.IsSpellHigherRankOfSpell(best->Id, id) && entry->spellLevel > best->spellLevel))
                best = entry;
        }
        return best ? best->Id : 0;
    }

    // ==================================================================================
    // [2026-11-01 站长口径] **法术缓存体检（通用层）** —— 三个"整轮静默报废"的病之一。
    //
    //   现状：`BotMem::ids` 是"名字 → id"的**永久**缓存，`SpellId()` 解析失败时缓存的是 **0**
    //   （负缓存）。假人场景每轮 respec（`arms`/`dummy` 的 respec=1），若某次解析正好落在
    //   "天赋正在重排、法术书是空的"那一瞬，0 就被永久记下来 ⇒ 之后整轮（甚至整场）都认为
    //   "没学会这个法术" ⇒ 该技能永远不放。暗牧那轮已经加过 5 秒一次的体检，但**只在暗牧路径**。
    //   现在提到这里，对所有专精生效（`SpellId()` 是唯一入口）。
    //
    //   两条闸，保证开销可控（绝不每 tick 全表扫描）：
    //     ① **轮转体检** `IdsHealthTick()`：5 秒节流，每次**只查一条**（`idsCursor` 轮转），
    //        判据 = "缓存值 0" 或 "该 id 已不在法术书"（respec 换了 rank / 丢了法术）⇒ 删掉重解析；
    //     ② **负缓存即时修** `SpellId()`：命中缓存值是 0 时，5 秒节流后立刻删掉重解析一次
    //        （轮转要等好几窗口才轮到，整轮 45 秒里很可能永远等不到）。
    //   两条路径都打 `[DPSFSM-IDS] <bot> reparse <name>`（5 秒节流）—— 验收就是看它在跑。
    // ==================================================================================
    void IdsNoteReparse(BotMem* m, Player* bot, char const* name, uint32 safeNow)
    {
        if (!m || !bot || !name)
            return;
        if (m->lastIdsLog && WorldTimer::getMSTimeDiff(m->lastIdsLog, safeNow) < 5000)
            return;
        m->lastIdsLog = safeNow;
        sLog.outError("[DPSFSM-IDS] %s reparse %s", bot->GetName(), name);
    }

    // 轮转体检：5 秒一次、一次只查一条（成本可忽略）。被删掉的条目下一 tick 由 SpellId() 重解析。
    void IdsHealthTick(Player* bot, BotMem* m)
    {
        if (!m || !bot || !bot->IsInWorld() || m->ids.empty())
            return;
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (m->idsCheckedAt && WorldTimer::getMSTimeDiff(m->idsCheckedAt, safeNow) < 5000)
            return;
        m->idsCheckedAt = safeNow;

        uint32 idx = m->idsCursor;
        if (idx >= uint32(m->ids.size()))
            idx = 0;
        std::map<std::string, uint32>::iterator it = m->ids.begin();
        for (uint32 i = 0; i < idx && it != m->ids.end(); ++i)
            ++it;
        if (it == m->ids.end())
            return;
        // 游标前进一格（下个窗口查下一条）。条目被删时游标归零：表变了，从头来更稳。
        m->idsCursor = idx + 1;

        if (it->second && bot->HasSpell(it->second))
            return;                     // 正缓存且仍在法术书：这条是健康的

        std::string const name = it->first;
        m->ids.erase(it);
        m->idsCursor = 0;
        IdsNoteReparse(m, bot, name.c_str(), safeNow);
    }

    uint32 SpellId(PlayerbotAI* ai, Player* bot, BotMem* m, char const* name, bool warn = true)
    {
        // [2026-11-01 站长口径] 体检放在**唯一入口**：任何专精第一次问某个名字都会顺带体检一条。
        IdsHealthTick(bot, m);

        auto it = m->ids.find(name);
        if (it != m->ids.end())
        {
            if (it->second)
                return it->second;

            // 负缓存（解析成 0）：5 秒节流后**立刻**丢掉重解析一次（轮转体检太慢，等不到）。
            //   节流未到点就先按 0 返回（与改造前的行为一致，不会每 tick 去扫法术书）。
            uint32 const nowMs = WorldTimer::getMSTime();
            uint32 const safeNow = nowMs ? nowMs : 1;
            if (m->idsNegAt && WorldTimer::getMSTimeDiff(m->idsNegAt, safeNow) < 5000)
                return 0;
            m->idsNegAt = safeNow;
            m->ids.erase(it);
            IdsNoteReparse(m, bot, name, safeNow);
        }

        bool const groupBuff = strncmp(name, "greater blessing of ", 20) == 0
            || strcmp(name, "prayer of fortitude") == 0 || strcmp(name, "gift of the wild") == 0
            || strcmp(name, "arcane brilliance") == 0;
        uint32 id = groupBuff ? ScanSpellbookByName(bot, name) : 0;
        if (!id)
            if (auto* value = ai->GetAiObjectContext()->GetValue<uint32>("spell id", name))
                id = value->Get();

        if (!id)
            id = ScanSpellbookByName(bot, name);

        if (id)
        {
            for (uint32 next = sSpellMgr.GetNextSpellInChain(id); next; next = sSpellMgr.GetNextSpellInChain(next))
                if (bot->HasSpell(next))
                    id = next;
            if (!bot->HasSpell(id))
                id = 0;
        }

        m->ids[name] = id;
        if (!id && warn && m->unresolved.insert(name).second)
            sLog.outError("[DPSFSM] %s(%s) 没有可用技�?'%s'", bot->GetName(), ai::dpsfsm::SpecName(m->spec), name);
        return id;
    }

    // [2026-10-31 站长口径] **按指定 rank 取法术 id**：先拿到"已学会的最高 rank"（复用 SpellId），
    //   再顺着 cmangos 的法术链往回退到第 rank 级（rank 从 1 开始数）。
    //   为什么要它：省蓝/控场场景要的常常不是满级技能（1 级暴风雪减速效果一样、蓝耗低得多），
    //   而 SpellId 一律顶到最高 rank ⇒ 以前只能放满级的。
    //   兜底：该法术没有链（GetSpellChainNode 为空）或 rank 越界时，返回最高 rank 的 id，并只打一条日志
    //         （别每 tick 刷屏）。
    uint32 SpellIdAtRank(PlayerbotAI* ai, BotMem* m, char const* name, uint32 rank, bool warn = true)
    {
        Player* bot = ai->GetBot();
        uint32 const top = SpellId(ai, bot, m, name, warn);
        if (!top)
            return 0;

        if (rank < 1)
            rank = 1;

        // 链上没有这个法术（GetSpellChainNode 为空 ⇒ GetSpellRank 返回 0）：不是多 rank 技能，别退。
        SpellChainNode const* node = sSpellMgr.GetSpellChainNode(top);
        uint32 const topRank = node ? uint32(node->rank) : 0;
        if (!topRank)
        {
            if (rank > 1)
            {
                std::string const key = std::string(name) + "#nochain";
                if (m->rankWarned.insert(key).second)
                    sLog.outError("[DPSFSM-RANK] %s 技能 '%s' 没有 rank 链（id=%u），只能用最高 rank，忽略 rank=%u",
                        bot->GetName(), name, top, rank);
            }
            return top;
        }
        if (rank > topRank)
        {
            std::string const key = std::string(name) + "#oob";
            if (m->rankWarned.insert(key).second)
                sLog.outError("[DPSFSM-RANK] %s 技能 '%s' 只有 %u 级（最高 id=%u），rank=%u 越界，按最高 rank 放",
                    bot->GetName(), name, topRank, top, rank);
            return top;
        }

        // 往回退：GetPrevSpellInChain 一路走到第 rank 级（rank=1 走到链首）
        uint32 cur = top;
        uint32 curRank = topRank;
        while (curRank > rank)
        {
            uint32 const prev = sSpellMgr.GetPrevSpellInChain(cur);
            if (!prev)
                break;
            cur = prev;
            curRank = sSpellMgr.GetSpellRank(cur);
            if (!curRank)
                break;
        }
        return cur;
    }

    // [2026-10-29 站长口径] **有些技能不吃 GCD**（下一个平砍附带 / 无 GCD 的爆发技），
    //   不能因为"公共冷却没转完"就把它们跳过。命中这些名字时绕过 GCD 检查。
    bool NoGcd(char const* name)
    {
        static char const* kNOCD[] = {
            "heroic strike", "cleave", "maul", "swipe", "thunder clap",       // 下一次平砍附带
            "auto shot",                                                       // 自动射击
            "cold blood", "presence of mind", "arcane power", "icy veins",     // 法师/盗贼爆发
            "tiger's fury", "berserk", "kill command", "shamanistic rage",     // 德/猎/萨爆发
            "bloodlust", "heroism", "use trinket",
        };
        for (char const* k : kNOCD)
            if (strcmp(name, k) == 0)
                return true;
        return false;
    }

    // 自身 buff 的**剩余时间**（毫秒）：圣印 / 切割 / 节能施法这类都靠它做状态
    int AuraRemain(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        uint32 id = SpellId(ai, s.bot, m, name, false);
        if (!id)
            return 0;
        SpellAuraHolder* holder = s.bot->GetSpellAuraHolder(id);
        if (!holder)
            return 0;
        int const dur = holder->GetAuraDuration();
        return dur < 0 ? 999999 : dur;    // 永久 buff
    }

    bool Ready(Player* bot, uint32 id)
    {
        // IsSpellReady 同时覆盖：技能自身冷�?/ 分类冷却 / 公共冷却 / 沉默封锁
        return id && bot->HasSpell(id) && bot->IsSpellReady(id);
    }

    bool GcdActive(Player* bot, uint32 id)
    {
        SpellEntry const* entry = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
        return entry && bot->HasGCD(entry);
    }

    // [2026-11-01 站长口径] **这一 tick 的 GCD 是不是真的锁着**（Hold 通用兜底的判据）。
    //   两来源：
    //     ① `s.casting`：正在读条/引导（此时谁也插不了技能）；
    //     ② `WorldObject::HasGCD(nullptr)` = "GCD 分类表里还有条目没到期" ——
    //        核心 `WorldObject::UpdateCooldowns()` 每 tick 会把过期的 GCD 删掉，所以
    //        非空 ⇔ 确实还有一类 GCD 在转（`HasGCD(entry)` 是按 StartRecoveryCategory 查的同一张表）。
    //   为什么不用 `s.gcd`：那是 Snapshot 里的字段，只有奥法那条路径按"填充技"算过，
    //   别的专精恒 false ⇒ 拿它当兜底判据会让所有 Hold 都被降级，等于把猎人平射窗口直接废掉。
    bool GcdLocked(Snapshot& s)
    {
        if (s.casting)
            return true;
        return s.bot && s.bot->HasGCD(nullptr);
    }

    // [2026-11-01 站长口径] 专精**显式登记**"这一手有意空着"的唯一入口（真正放不出的场合别用）。
    //   只有"等资源 / 等相位 / 等平射窗口 / 等走位"这类**明知这一手放不出、但引擎插一脚会打乱
    //   节奏**的场景才登记；技能表解析失败、条件不满足、真没技能可放，一律别登记 ⇒
    //   Tick() 的兜底会把 Hold 降级成 Decline，把走位/喝水/魔杖还给引擎。
    //   病根：一拍什么都放不出就 Hold ⇒ 引擎整 tick 被挡（实测暗牧/平衡整轮 45 秒 0 施法 0 伤害）。
    ai::dpsfsm::TickResult HoldWait(BotMem* m, char const* why)
    {
        if (m)
            m->holdIntent = why;
        return ai::dpsfsm::TickResult::Hold;
    }

    // [2026-11-02 站长口径·**不许兜底**] 准备项放不出来时：**持续尝试**（下一 tick 照试），
    //   并且每 10 秒打一条带"原因 + 累计次数 + 上次状态"的错误日志；同时把根因判据全部抖出来，
    //   便于直接定位（SpellId 是否为 0、是否就绪、CanCastSpell 结果码、当前形态、蓝量、身上光环名单）。
    //   绝不做"连续 N 次就放弃/改人形"的静默降级 —— 那只会把问题藏起来。
    void PrepLogCastFail(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* item, uint32 fails,
        ai::dpsfsm::State lastState)
    {
        Player* bot = s.bot ? s.bot : (ai ? ai->GetBot() : nullptr);
        if (!bot || !m)
            return;
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const now = nowMs ? nowMs : 1;
        std::string const key = std::string("fail:") + item;
        uint32& last = m->prepSkipLogAt[key];
        if (last && WorldTimer::getMSTimeDiff(last, now) < 10000)
            return;
        last = now;

        uint32 const id = SpellId(ai, bot, m, item, false);
        SpellCastResult res = SPELL_FAILED_DONT_REPORT;
        bool const can = id
            ? ai->CanCastSpell(id, bot, 0, false, nullptr, false, false, false, &res) : false;
        std::string auras;
        for (auto const& itr : bot->GetSpellAuraHolderMap())
        {
            SpellAuraHolder* holder = itr.second;
            SpellEntry const* proto = holder ? holder->GetSpellProto() : nullptr;
            if (!proto || !proto->SpellName[0])
                continue;
            if (auras.size() > 180)
                break;
            if (!auras.empty())
                auras += ",";
            auras += proto->SpellName[0];
        }
        sLog.outError("[DPSFSM-PREP-FAIL] %s spec=%s item=%s fails=%u reason=%s last=%s "
            "id=%u ready=%d can=%d res=%d form=%u mana=%.0f auras=[%s]",
            bot->GetName(), ai::dpsfsm::SpecName(m->spec), item, fails,
            id ? "castfailed" : "notlearned", ai::dpsfsm::StateName(lastState),
            id, (id && bot->IsSpellReady(id)) ? 1 : 0, can ? 1 : 0, int(res),
            uint32(bot->GetShapeshiftForm()), bot->GetPowerPercent(), auras.c_str());
    }

    // [2026-11-02 根因·实测] `[DPSFSM-PREP-FAIL]` 抓到的暗牧/鸟德/防骑"castfailed"其实都是
    //   `res=63 SPELL_FAILED_NOT_READY`（GCD/分类冷却还差一点点），下一 tick 就能放出去
    //   （日志实测：`fails=1` 后紧跟 `shadowform ok`）。这类是**瞬时未就绪**，不是"学不会/光环错了"，
    //   所以：不计入 fails、不打 FAIL 长鸣（只记 skip reason=cooldown），下一 tick 照常重试。
    //   真正的故障（核心拒绝/前置不满足）仍然每 10 秒一条 `[DPSFSM-PREP-FAIL]`，带完整根因判据。
    bool PrepFailureTransient(PlayerbotAI* ai, Player* bot, uint32 id)
    {
        if (!ai || !bot || !id)
            return false;
        SpellCastResult res = SPELL_FAILED_DONT_REPORT;
        ai->CanCastSpell(id, bot, 0, false, nullptr, false, false, false, &res);
        return res == SPELL_FAILED_NOT_READY;
    }

    void PrepNoteOk(BotMem* m, char const* item)
    {
        if (m && item)
            m->prepFails.erase(item);
    }

    // 某目标身上这个法术（任意 rank）的叠层总数
    int AuraStacks(PlayerbotAI* ai, Player* bot, BotMem* m, char const* name, Unit* u)
    {
        if (!u)
            return 0;
        uint32 id = SpellId(ai, bot, m, name, false);
        if (!id)
            return 0;
        int total = 0;
        uint32 first = sSpellMgr.GetFirstSpellInChain(id);
        for (uint32 cur = first ? first : id; cur; cur = sSpellMgr.GetNextSpellInChain(cur))
        {
            if (u->HasAura(cur))
                total += int(u->GetAuraCount(cur));
        }
        return total;
    }

    // [2026-11-01 站长口径] **目标身上**某个 DoT/诅咒的剩余时间（毫秒），任意 rank。
    //   与 AuraRemain() 的区别：那个只看施法者**自己**身上的 buff；DoT 续期判据要的是**目标**的
    //   剩余时间 —— "剩余 < refresh_dot 就补"，而不是"没挂才补"。旧口径（AuraStacks()==0 才补）
    //   会让 DoT 断档：到期的那一刻才想补，读条时间 + 反应延迟里目标身上是空的。
    //   0 = 没挂（或没学会该法术）；999999 = 永久 debuff。
    //   按法术链遍历的理由与 AuraStacks() 相同：bot 身上的 rank 与目标身上挂着的 rank 未必一致。
    int TargetAuraRemain(PlayerbotAI* ai, Player* bot, BotMem* m, char const* name, Unit* u)
    {
        if (!u)
            return 0;
        uint32 id = SpellId(ai, bot, m, name, false);
        if (!id)
            return 0;
        int best = 0;
        uint32 first = sSpellMgr.GetFirstSpellInChain(id);
        for (uint32 cur = first ? first : id; cur; cur = sSpellMgr.GetNextSpellInChain(cur))
        {
            SpellAuraHolder* holder = u->GetSpellAuraHolder(cur);
            if (!holder)
                continue;
            int const dur = holder->GetAuraDuration();
            int const remain = dur < 0 ? 999999 : dur;   // 永久 debuff
            if (remain > best)
                best = remain;
        }
        return best;
    }

    // [2026-11-01 站长口径] `out`（可选）= 同一份过滤口径下的**敌人列表**（痛苦术多目标铺腐蚀要用）。
    //   传 nullptr 时行为与以前逐字节一致（只数个数），所以 pack10/pack30 的调用点一个都没动。
    // [2026-11-02 修·副本拉整间房] 一只怪是不是"已经进战"：
    //   · 自己身上带 UNIT_FLAG_IN_COMBAT（被打了 / 正在打人）；
    //   · 或者已经有 victim（在追着谁打）。
    //   站桩不动、没进战的怪**不算** —— 这就是把整间房拉过来的根源。
    bool IsEngagedHostile(Unit* u)
    {
        if (!u)
            return false;
        if (u->IsInCombat())
            return true;
        return u->GetVictim() != nullptr;
    }

    // ==========================================================================
    // [2026-11-02 PERF·共享扫描] 一个副本实例 300ms 只做一次"可能的敌对目标"扫描
    // --------------------------------------------------------------------------
    // 病根（实测）：bot AI 全在 mangosd **世界线程**里跑，而 `BuildSnapshot` 每 tick 至少 4 次
    //   `CountHostilesNear`，每次都要重新取一遍 `possible targets` —— 那是
    //   `Cell::VisitAllObjects` 全网格遍历 + 每单位 `PossibleTargetsValue::IsValid()`
    //   （含 `CanFreeAttack`）。250 bot 时决策延迟从 ~0.5s 涨到数秒 ⇒ 治疗/坦克反应不过来
    //   （同图 600s 死 2~3 → 900s 死 365）。
    //
    // 做法（站长口径 ②）：
    //   · key = **`mapId << 32 | instanceId`** —— 不同副本实例**绝不共用**；换图/换实例 = 换 key，
    //     旧条目自然失效（另加时间过期，见 scan_interval_ms）；
    //   · 一批里**第一个到达的 bot 抢刷新权**做一次网格遍历，其余 bot 直接读同一份 guid 列表；
    //   · 每个消费者用**自己的**地图把 guid 解成 Unit*，再按**自己的**距离 / 场景目标 / 进战过滤
    //     —— 过滤口径与旧 `possible targets` 那份逐条一致（IsValid 是同一个函数）；
    //   · 为什么存 guid 不存 Unit*：怪的指针可能在 300ms 内失效（despawn），guid 每次现解更安全；
    //   · 距离护栏：扫描半径 `scan_radius`(默认 60)，只有 `距离(自己, 扫描中心) + need <= scan_radius`
    //     才敢复用 —— 保证"我可能看到的怪"一个不漏；够不上就**回退**自己扫一次（宁可贵，不丢怪），
    //     而且回退时**不**抢刷新权（否则 25 个 bot 互相覆盖，谁也复用不到）。
    // ==========================================================================
    struct SharedScan
    {
        uint32 atMs = 0;
        float cx = 0.0f, cy = 0.0f, cz = 0.0f;
        std::vector<ObjectGuid> units;
    };
    std::mutex s_scanMutex;
    std::map<uint64, SharedScan> s_scanByInstance;

    uint64 InstanceScanKey(Player* bot)
    {
        return (uint64(bot->GetMapId()) << 32) | uint64(bot->GetInstanceId() & 0xFFFFFFFFu);
    }

    void ScanHostilesOnce(Player* bot, float radius, std::vector<ObjectGuid>& out)
    {
        std::list<Unit*> targets;
        MaNGOS::AnyUnitInObjectRangeCheck check(bot, radius);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(targets, check);
        Cell::VisitAllObjects(bot, searcher, radius);
        for (std::list<Unit*>::iterator it = targets.begin(); it != targets.end(); ++it)
        {
            Unit* u = *it;
            if (!u || u->GetTypeId() != TYPEID_UNIT)
                continue;
            // 与 `possible targets` 逐条一致：存活 / 敌对 / 可攻击 / 可见（非战斗目标才查视线）/ 可自由接近
            if (!ai::PossibleTargetsValue::IsValid(u, bot, false))
                continue;
            out.push_back(u->GetObjectGuid());
        }
    }

    // 取（必要时刷新）本实例的共享敌对列表；false = 用不了共享（调用方回退旧路径）。
    bool SharedHostiles(PlayerbotAI* ai, Player* bot, float need, std::vector<Unit*>& out)
    {
        if (!ai || !bot || !bot->IsInWorld() || !bot->GetMap() || ai->GetBot() != bot)
            return false;
        BotMem* m = Mem(bot->GetGUIDLow());
        uint32 nowMs = WorldTimer::getMSTime();
        if (!nowMs)
            nowMs = 1;
        uint32 const interval = uint32(TP(m, "scan_interval_ms", 300.0));
        if (!interval)                        // 0 = 关掉共享扫描（A/B 用，回旧路径）
            return false;
        float const radius = float(TP(m, "scan_radius", 60.0));
        if (need > radius || radius <= 0.0f)
            return false;

        Map* map = bot->GetMap();
        uint64 const key = InstanceScanKey(bot);

        std::lock_guard<std::mutex> lock(s_scanMutex);
        SharedScan& e = s_scanByInstance[key];
        bool const fresh = (e.atMs != 0 && WorldTimer::getMSTimeDiff(e.atMs, nowMs) < interval);
        if (fresh)
        {
            float const dx = bot->GetPositionX() - e.cx;
            float const dy = bot->GetPositionY() - e.cy;
            float const dz = bot->GetPositionZ() - e.cz;
            float const lim = radius - need;
            if (dx * dx + dy * dy + dz * dz > lim * lim)
                return false;                 // 离扫描中心太远：为保证不漏怪，自己去扫（不抢刷新权）
        }
        else
        {
            // 抢到刷新权：锁内做一次网格遍历（~一次老 `possible targets` 的代价 / 300ms / 实例）
            e.atMs = nowMs;
            e.cx = bot->GetPositionX();
            e.cy = bot->GetPositionY();
            e.cz = bot->GetPositionZ();
            e.units.clear();
            ScanHostilesOnce(bot, radius, e.units);
            ++m->perfScans;
        }

        out.clear();
        out.reserve(e.units.size());
        for (size_t i = 0; i < e.units.size(); ++i)
        {
            if (Unit* u = map->GetUnit(e.units[i]))
                out.push_back(u);
        }
        return true;
    }

    int CountHostilesNear(PlayerbotAI* ai, Player* bot, float range, std::vector<Unit*>* out = nullptr,
                          bool engagedOnly = false)
    {
        // [2026-10-29 崩溃修] 不在世界里的 bot 调 GetMap() 会触发核心断言 m_currMap 直接关服
        if (!bot || !bot->IsInWorld())
            return 0;
        // 假人场景声明过目标集时，只数这些目标（否则会把邻居测点的假人算进 AoE 判断）
        std::set<ObjectGuid> scenario;
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            auto it = s_scenarioTargets.find(bot->GetGUIDLow());
            if (it != s_scenarioTargets.end())
                scenario = it->second;
        }
        if (!bot || !bot->GetMap() || !ai)
            return 0;

        // [2026-11-02 PERF] 候选列表优先走**共享扫描**（一个实例 300ms 一次）；
        //   够不上（离扫描中心太远 / 共享被关）才回退旧路径：自己取一遍 `possible targets`。
        std::vector<Unit*> list;
        if (!SharedHostiles(ai, bot, range, list))
        {
            auto* value = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible targets");
            if (!value)
                return 0;
            ++Mem(bot->GetGUIDLow())->perfScans;
            for (ObjectGuid const& guid : value->Get())
            {
                if (Unit* u = bot->GetMap()->GetUnit(guid))
                    list.push_back(u);
            }
        }

        int n = 0;
        for (Unit* u : list)
        {
            if (!u || !u->IsAlive() || u->GetTypeId() != TYPEID_UNIT)
                continue;
            if (bot->GetDistance(u) > range)
                continue;
            if (!sServerFacade.IsHostileTo(bot, u))
                continue;
            // [2026-11-02 修] engagedOnly = 只数"已经进战"的怪。假人场景
            //   （scenario 非空 = 本轮声明的目标）照旧全算 —— 假人不还手，
            //   按 IsInCombat 过滤会把声明的目标全数成 0（把 17 专精测试打废）。
            if (engagedOnly && scenario.empty() && !IsEngagedHostile(u))
                continue;
            if (!scenario.empty() && !scenario.count(u->GetObjectGuid()))
                continue;
            if (out)
                out->push_back(u);
            ++n;
        }
        return n;
    }

    // [2026-11-02 修·副本拉整间房] 只数"已经进战"的敌对（AoE 判据专用）。
    //   假人场景仍按声明目标算（见 CountHostilesNear 的 scenario 口径）。
    int CountEngagedHostilesNear(PlayerbotAI* ai, Player* bot, float range)
    {
        return CountHostilesNear(ai, bot, range, nullptr, true);
    }

    // ==========================================================================
    // [2026-11-08 站长口径·仇恨门收手] 停掉"已经有了的输出"，**保留目标**。
    // --------------------------------------------------------------------------
    // 为什么不能用 `Unit::AttackStop`（本轮引入的错）：
    //   · `AttackStop(targetSwitch=false, includingCast=true)` 里 `includingCast` 是
    //     **无差别** `InterruptNonMeleeSpells(false)` ⇒ 治疗/增益/召唤读条一起被砍
    //     （站长口径明令：仇恨门不许打断治疗友方动作）；
    //   · 同一个函数把 `m_attacking` 清空（`GetVictim()` 就是它）⇒ 下一 tick 仇恨门
    //     `WaitingForTankThreat(ai, bot, bot->GetVictim())` 拿到 nullptr，**再也查不到这只怪**；
    //     而引擎的 AttackAction 会按它自己的 `current target` 值重新 `Attack()` ⇒
    //     "打一下 → 停 → 再打一下"的抖动，且 FSM 每次都要重新建快照/重新找目标。
    //
    // 正确做法（两个核心原语，都很便宜）：
    //   · `Unit::MeleeAttackStop(victim)`：只清 `UNIT_STAT_MELEE_ATTACKING`。
    //     `Player::Update` 的挥砍入口就是 `if (hasUnitState(UNIT_STAT_MELEE_ATTACKING))`，
    //     宠物走 `UnitAI::DoMeleeAttackIfReady()` 的同一判据 ⇒ 挥砍停住、`m_attacking` 保留，
    //     威胁表/目标/战斗状态全都不动。
    //   · 普通/引导/自动射击：敌对单位目标，或无单位/自身目标的负面法术才打断。
    //     友方治疗、正面增益与治疗引导保持；保留victim供放行后恢复。
    // ==========================================================================
    static bool SuspendUnitOffense(Unit* u)
    {
        if (!u || !u->IsAlive())
            return false;

        bool did = false;

        // ① 挥砍：停 swing，但不清 victim（见上面的取舍）
        if (u->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
        {
            u->MeleeAttackStop(u->GetVictim());
            did = true;
        }

        // Include automatic ranged fire as well as normal casts and channels.
        static CurrentSpellTypes const kTypes[] = {
            CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL, CURRENT_AUTOREPEAT_SPELL
        };
        for (CurrentSpellTypes type : kTypes)
        {
            Spell* cur = u->GetCurrentSpell(type);
            if (!cur || !cur->m_spellInfo)
                continue;
            // SpellCastTargets caches raw pointers only for creation/Update.
            // A despawned flare can leave an autorepeat target pointer dangling.
            ObjectGuid const targetGuid=cur->m_targets.getUnitTargetGuid();
            Unit* castTarget=ObjectAccessor::GetUnit(*u,targetGuid);
            if(castTarget && (!castTarget->IsInWorld() || castTarget->GetMap()!=u->GetMap()))castTarget=nullptr;
            if(targetGuid && !castTarget && std::getenv("BOT_KARA_AUDIT"))
                sLog.outError("[OFFENSE-TARGET-EXPIRED] caster=%u spell=%u result=unresolved_by_guid",u->GetGUIDLow(),cur->m_spellInfo->Id);
            bool const hostileTarget = castTarget && sServerFacade.IsHostileTo(u, castTarget);
            bool const harmfulArea = (!castTarget || castTarget == u) && !IsPositiveSpell(cur->m_spellInfo);
            if (!hostileTarget && !harmfulArea)
                continue;                       // Preserve friendly heals, buffs and channels.
            u->InterruptNonMeleeSpells(false, cur->m_spellInfo->Id);
            did = true;
        }

        return did;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **B. NearbyEnemy 列表**（多目标 DoT / AoE 选牌的底层数据）
    // --------------------------------------------------------------------------
    // 只给"真的需要多目标"的专精算：暗牧 / 痛苦术 / 鸟德 / 元素萨 / 火法。
    //   其它专精 `BuildNearbyEnemies()` 第一行就 return ⇒ 空表、**零每 tick 开销**。
    // 过滤口径**复用**现成的 `possible targets`（`CountHostilesNear`：敌对 + 存活 + 射程内 +
    //   假人场景只数自己这一轮声明的目标），不新造一套扫描。
    // 排序 = **绝对血量降序**（血最多的死得最慢 ⇒ 铺上去的 DoT 跳得最多），取前 `nearby_max`(8)。
    // ==========================================================================
    bool IsNearbySpec(Spec sp)
    {
        switch (sp)
        {
            case Spec::Shadow:
            case Spec::Affliction:
            case Spec::Balance:
            case Spec::Elemental:
            case Spec::Fire:
                return true;
            default:
                return false;
        }
    }

    // 这个专精的"关键 DoT"（最多 3 个）；`dots` / `dotRemain` / `dotFull` 都按这份表算。
    int NearbyDotNames(Spec sp, char const* out[Snapshot::kNearbyDotMax])
    {
        for (int i = 0; i < Snapshot::kNearbyDotMax; ++i)
            out[i] = nullptr;
        switch (sp)
        {
            case Spec::Shadow:
                out[0] = "shadow word: pain";
                out[1] = "vampiric touch";
                return 2;
            case Spec::Affliction:
                out[0] = "corruption";
                out[1] = "siphon life";
                out[2] = "unstable affliction";
                return 3;
            case Spec::Balance:
                out[0] = "moonfire";
                out[1] = "insect swarm";
                return 2;
            case Spec::Elemental:
                out[0] = "flame shock";
                return 1;
            case Spec::Fire:
                // 火法没有"能读到剩余时间"的 DoT（点燃不是 aura）⇒ 这张表只用来选 AoE 牌。
                return 0;
            default:
                return 0;
        }
    }

    bool HasGroupTank(Player* bot)
    {
        Group* group = bot->GetGroup();
        if (!group)
            return false;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member != bot && member->IsAlive() && member->IsInMap(bot) && PlayerbotAI::IsTank(member))
                return true;
        }
        return false;
    }

    // 这只怪的仇恨档位是不是 Open —— 与 EvalThreat 同一份三档口径，只是换成"这只怪"的威胁值。
    //   没有坦克 / 不在副本 / 假人场景独占 ⇒ 恒 Open（绝不因为"没仇恨"把铺场卡住）。
    bool NearbyThreatOpen(BotMem* m, Snapshot& s, float myThreat, float tankThreat, bool tankAlive)
    {
        if (!tankAlive || tankThreat <= 0.0f)
            return true;
        if (!s.bot || !s.bot->GetMap())
            return true;
        if (!s.bot->GetMap()->IsDungeon() && !s.bot->GetMap()->IsRaid())
            return true;
        if (dpsfsm::SkipEngine(s.bot->GetGUIDLow()))
            return true;
        return myThreat < tankThreat * float(TP(m, "threat_throttle", 0.80));
    }

    void BuildNearbyEnemies(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        // 三道门，缺一不可：
        //   ① 只给 mode=5（显式状态图）填 —— mode=1/2/3/4 与 legacy 连**日志**都不许多一条
        //      （硬要求：不改它们的可观察行为。实测漏了这条时 fire:mode=3 也会打 [DPSFSM-NEAR]）；
        //   ② 只在需要多目标的专精里填；
        //   ③ 世界/地图正常。
        if (!m || m->mode != int(DecisionMode::Fsm) || !IsNearbySpec(m->spec))
            return;
        if (!ai || !s.bot || !s.bot->IsInWorld())
            return;
        int const cap = int(TP(m, "nearby_max", 8.0));
        if (cap <= 0)
            return;
        std::vector<Unit*> list;
        CountHostilesNear(ai, s.bot, float(TP(m, "nearby_range", 30.0)), &list);
        if (list.empty())
            return;
        std::sort(list.begin(), list.end(), [](Unit* a, Unit* b)
        {
            if (!a || !b)
                return b != nullptr;            // 空指针排到最后，绝不因为一只坏对象崩掉排序
            if (a->GetHealth() != b->GetHealth())
                return a->GetHealth() > b->GetHealth();     // 绝对血量降序
            return a->GetObjectGuid() < b->GetObjectGuid();
        });
        if (int(list.size()) > cap)
            list.resize(size_t(cap));

        char const* dotNames[Snapshot::kNearbyDotMax] = { nullptr, nullptr, nullptr };
        int const nNames = NearbyDotNames(m->spec, dotNames);
        bool const tankAlive = HasGroupTank(s.bot);

        s.nearby.reserve(list.size());
        for (Unit* u : list)
        {
            if (!u || !u->IsAlive())
                continue;
            Snapshot::NearbyEnemy e;
            e.guid = u->GetObjectGuid();
            e.hp = u->GetHealth();
            e.hpPct = u->GetHealthPercent();
            e.dist = s.bot->GetDistance(u);
            // 双方仇恨都从**怪的**威胁表读（读 bot 自己那张表恒 0，见 BuildSnapshot 的修正注释）
            e.myThreat = u->getThreatManager().getThreat(s.bot);
            bool const rankedTankCeiling = AttackAction::UsesRankedTankCeiling(u, s.bot);
            e.tankAlive = tankAlive;
            e.tankThreat = tankAlive ? ThreatValue::GetTankThreat(ai, u, rankedTankCeiling ? 1u : 0u) : 0.0f;
            int learned = 0;
            int present = 0;
            for (int i = 0; i < nNames; ++i)
            {
                if (!dotNames[i] || !SpellId(ai, s.bot, m, dotNames[i], false))
                    continue;                   // 没学会（天赋没点）⇒ 这个 DoT 不参与"满没满"
                ++learned;
                int const remain = TargetAuraRemain(ai, s.bot, m, dotNames[i], u);
                e.dotRemain[i] = remain > 0 ? remain : 0;
                if (remain > 0)
                    ++present;
            }
            e.dots = present;
            e.dotFull = (learned > 0 && present >= learned);
            e.threatOpen = NearbyThreatOpen(m, s, e.myThreat, e.tankThreat, e.tankAlive);
            if (rankedTankCeiling || (u->GetMapId() == 532 && ai::curatorburst::IsCuratorBoss(u->GetEntry())))
            {
                if (!AttackAction::ShouldControlThreat(ai, s.bot, u))
                    e.threatOpen = true;
                else if (rankedTankCeiling)
                {
                    e.threatOpen = !AttackAction::WaitingForTankThreat(ai, s.bot, u)
                        && NearbyThreatOpen(m, s, e.myThreat, e.tankThreat, e.tankAlive);
                }
            }
            s.nearby.push_back(e);
        }
    }

    // [DPSFSM-NEAR] <bot> n=<数量> top=<guid:hp%:myThreat/tankThreat,...>（前 3 个即可）
    //   10 秒一条；只在 `nearby` 非空（= 多目标专精且视野里有敌人）时打。
    void NearbyLogTick(BotMem* m, Snapshot& s)
    {
        if (!m || !s.bot || s.nearby.empty())
            return;
        uint32 nowMs = WorldTimer::getMSTime();
        if (!nowMs)
            nowMs = 1;
        if (m->lastNearLog && WorldTimer::getMSTimeDiff(m->lastNearLog, nowMs) < 10000)
            return;
        m->lastNearLog = nowMs;
        int const n = int(s.nearby.size());
        int const top = n < 3 ? n : 3;
        std::string sTop;
        char buf[96];
        for (int i = 0; i < top; ++i)
        {
            Snapshot::NearbyEnemy const& e = s.nearby[size_t(i)];
            snprintf(buf, sizeof(buf), "%s%u:%.0f:%.0f/%.0f",
                i ? "," : "", e.guid.GetCounter(), double(e.hpPct),
                double(e.myThreat), double(e.tankThreat));
            sTop += buf;
        }
        sLog.outError("[DPSFSM-NEAR] %s n=%d top=%s", s.bot->GetName(), n, sTop.c_str());
    }

    // ==========================================================================
    // [2026-10-31 站长口径] 猎人时间轴（平射计时器模型）的**取数**：
    //   平射隐藏施法 0.5s（受急速）｜平射独立冷却 (武器速度−0.5)s（受急速）
    //   ｜GCD 1.5s（不受急速）｜稳固读条 1.5s 基础、**受急速**。
    //   不写急速挡位表：每 tick 现算 steady_window = 实际稳固读条 + autoshot_land。
    // ==========================================================================
    bool IsHunterSpec(Spec sp)
    {
        return sp == Spec::BeastMastery || sp == Spec::Marksmanship || sp == Spec::Survival;
    }

    // 远程攻速倍率（<1 = 有急速/箭袋加速）。
    //   核心在 `Spell::prepare → GetSpellCastTime(spell != nullptr)` 里对
    //   `USES_RANGED_SLOT` 技能（稳固/瞄准都是）用 `m_modAttackSpeedPct[RANGED_ATTACK]` 缩放，
    //   而那个成员是 protected，模块侧拿不到 ⇒ 用同一份数据的等价关系反推：
    //     · ApplyAttackTimePercentMod 对 `UNIT_FIELD_BASEATTACKTIME` 与 m_modAttackSpeedPct **同步**缩放；
    //     · Unit::GetAttackTime() = 字段 / m_modAttackSpeedPct ⇒ 比值恒为未急速的武器速度；
    //     · 所以 倍率 = 字段 / GetAttackTime()。
    float HunterRangedSpeedMod(Player* bot)
    {
        if (!bot || !bot->IsInWorld())
            return 1.0f;
        uint32 const base = bot->GetAttackTime(RANGED_ATTACK);
        float const field = bot->GetFloatValue(
            static_cast<uint16>(UNIT_FIELD_BASEATTACKTIME) + static_cast<uint16>(RANGED_ATTACK));
        if (!base || field <= 0.0f)
            return 1.0f;
        float const mod = field / float(base);
        if (mod <= 0.05f || mod > 1.5f)     // 异常值 ⇒ 当没有急速，别把窗口算翻
            return 1.0f;
        return mod;
    }

    // 当前急速下某个远程读条技的**实际**读条毫秒。取不到返回 0（调用方回落到 TP 默认值）。
    //   注意 `GetSpellCastTime(entry, bot)`（无 Spell 对象）本身**不加急速**，但会把核心对猎人远程
    //   技能的 +500ms 工具条口径算进去（稳固的 CastingTimeIndex 是 1000 ⇒ 这里返回 1500）；
    //   急速那一层由上面的远程攻速倍率补上，与 Spell 对象路径一致（稳固是 IS_ABILITY + RANGED_SLOT）。
    int HunterRangedCastMs(PlayerbotAI* ai, BotMem* m, char const* name)
    {
        if (!ai || !ai->GetBot())
            return 0;
        uint32 const id = SpellId(ai, ai->GetBot(), m, name, false);
        if (!id)
            return 0;
        SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
        if (!entry)
            return 0;
        uint32 const base = GetSpellCastTime(entry, ai->GetBot());
        if (!base)
            return 0;
        int const ms = int(float(base) * HunterRangedSpeedMod(ai->GetBot()) + 0.5f);
        if (ms < 300 || ms > 6000)
            return 0;
        return ms;
    }

    // ==========================================================================
    // [2026-11-02 PERF] 猎人自动射击时间轴的**观测**单独抽出来
    // --------------------------------------------------------------------------
    // 为什么：闸门 A（读条/GCD 中）会跳过整张快照，而平射恰好发生在 GCD 窗口里。
    //   观测窗口一旦被拉长到两发，`autoShotInterval` 就记成 ~4s ⇒ `autoRemainMs` 全错
    //   ⇒ 猎人 Maintain 的排程（"这一手能塞进平射窗口吗"）整体漂移。
    //   所以这一小段（只读两个计数，极便宜）在**所有** tick 上都要跑，包括被闸门挡住的 tick。
    // ==========================================================================
    void HunterObserveAutoShot(Player* bot, BotMem* m)
    {
        if (!bot || !m)
            return;
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        uint32 const shotCount = uint32(bot->botSpellCounts[75]);
        bool const repeatPresent = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr;
        if (shotCount != m->autoShotCount)
        {
            // 观测周期：只有 ≥1000ms 的间隔才算"平射冷却"（核心 2s，打断后约 2.5s）；
            //   重挂后第一发的 ~500ms 起手不算周期，观测完把间隔恢复成核心默认 2000。
            if (m->autoShotCount && m->autoShotAt)
            {
                uint32 const delta = WorldTimer::getMSTimeDiff(m->autoShotAt, safeNow);
                if (delta >= 1000 && delta <= 6000)
                    m->autoShotInterval = delta;
                else if (delta < 1000)
                    m->autoShotInterval = 2000;
            }
            m->autoShotCount = shotCount;
            m->autoShotAt = safeNow;
        }
        else if (repeatPresent && !m->autoRepeatWasPresent)
        {
            // 刚重挂上：核心先走 0.5s 起手（m_AutoRepeatFirstCast），第一发约 500ms 后
            m->autoShotAt = safeNow;
            m->autoShotInterval = 500;
        }
        m->autoRepeatWasPresent = repeatPresent;
    }


    // Target changes belong to the decision step, never the read-only snapshot.
    // A flare is eligible only when it can be hit from the current position.
    static bool TryCuratorFocus(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai->GetBot();
        if (!bot->IsInWorld() || !bot->IsInCombat() || bot->GetMapId() != 532 || !bot->GetGroup())
        { m->curatorPickAt = 0; m->curatorPick.Clear(); return false; }
        Creature* boss = nullptr;
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* c = it->second;
            if (c && c->IsAlive() && c->IsInWorld() && c->GetEntry() == 15691
                && c->IsInCombat() && partypos::EngagedByParty(bot, c)) { boss = c; break; }
        }
        if (!boss) { m->curatorPickAt = 0; m->curatorPick.Clear(); return false; }
        if (PlayerbotAI::IsHeal(bot)) return true;
        Unit* pick = boss;
        float nearest = std::numeric_limits<float>::max();
        bool const tank = PlayerbotAI::IsTank(bot);
        bool const melee = tank || ai->IsMelee(bot);
        bool const burnPhase = ai::bossburst::CuratorBurnPhase(bot, boss);
        // Stick to the flare already being killed. Re-picking "nearest" every tick
        // abandons a flare sitting at a few hundred HP the moment the next one
        // spawns, so no flare ever dies and its chain damage keeps ticking. The
        // stickiness is dropped as soon as the flare is gone, out of reach or out
        // of line of sight, which keeps the no-chase rule intact.
        if (!tank && !burnPhase && !m->curatorPick.IsEmpty())
        {
            Unit* sticky = bot->GetMap()->GetUnit(m->curatorPick);
            if (ai::bossburst::CanHitCuratorFlare(bot, sticky, melee))
            {
                pick = sticky;
                nearest = std::sqrt(bot->GetDistance(sticky, true, DIST_CALC_NONE));
            }
        }
        if (!tank && !burnPhase && pick == boss)
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* c = it->second;
            if (!ai::bossburst::CanHitCuratorFlare(bot, c, melee)) continue;
            float const distance = std::sqrt(bot->GetDistance(c, true, DIST_CALC_NONE));
            if (distance < nearest || (distance == nearest && c->GetObjectGuid() < pick->GetObjectGuid()))
            { nearest = distance; pick = c; }
        }
        if (!tank && !burnPhase)
            if (Unit* marked = encountertactics::ManualFocus(bot)) pick = marked;
        if (std::getenv("BOT_KARA_AUDIT") && m->curatorPick != pick->GetObjectGuid())
            sLog.outError("[KARA-PICK] tick=%u guid=%u entry=%u targetGuid=%u melee=%u nearest=%.3f x=%.3f y=%.3f z=%.3f",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), pick->GetEntry(), pick->GetGUIDLow(), uint32(melee),
                pick == boss ? -1.0f : nearest, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
        m->curatorPickAt = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        m->curatorPick = pick->GetObjectGuid();
        Unit* previous = bot->GetVictim();
        if (previous != pick)
        {
            // Do not finish an offensive cast at the previous target after a target switch.
            if (bot->IsNonMeleeSpellCasted(false, false, true)) bot->InterruptNonMeleeSpells(false);
            bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            behavoraudit::Note(bot, behavoraudit::Kind::Target, burnPhase && pick == boss ? "curator_burn" : "curator_nearest", "in_place");
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(pick, melee);
            ai->GetAiObjectContext()->GetValue<ObjectGuid>("old target")->Set(previous ? previous->GetObjectGuid() : ObjectGuid());
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(pick->GetObjectGuid());
        return true;
    }

    static bool TrySoaringEagleFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        bool const hunter = bot->getClass() == CLASS_HUNTER;
        if (!hunter && bot->getClass() != CLASS_WARLOCK) return false;
        Creature* boss = ai::akilzon::ActiveBoss(bot);
        if (!boss || !partypos::EngagedByParty(bot, boss) || ai::akilzon::OpeningHeld(bot, boss))
            return false;

        Unit* previous = bot->GetVictim();
        Unit* target = boss;
        auto const eagles = ai::akilzon::LiveEagles(boss);
        if (!hunter && eagles.size() >= ai::akilzon::SeedPackSize)
        {
            SpellEntry const* blast = sServerFacade.LookupSpellInfo(ai::akilzon::SeedExplosion);
            float const radius = blast ? GetSpellRadius(sSpellRadiusStore.LookupEntry(blast->EffectRadiusIndex[EFFECT_INDEX_0])) : 0.0f;
            Unit* seedTarget = nullptr;
            size_t bestCount = ai::akilzon::SeedPackSize - 1;
            auto consider = [&](Unit* center)
            {
                if (center->HasAura(ai::akilzon::Seed)) return;
                size_t count = 0;
                for (Creature* eagle : eagles)
                    if (eagle == center || center->IsWithinDistInMap(eagle, radius))
                        ++count;
                if (count <= bestCount || !ai->CanCastSpell(ai::akilzon::Seed, center, 0)) return;
                bestCount = count;
                seedTarget = center;
            };
            if (radius > 0.0f)
            {
                consider(boss);
                for (Creature* eagle : eagles)
                    if (PossibleAttackTargetsValue::AllowsTarget(eagle, bot))
                        consider(eagle);
            }
            if (seedTarget && ai->CastSpell(ai::akilzon::Seed, seedTarget))
            {
                sLog.outDebug("[ZA] Akilzon seed instance=%u bot=%u center=%u live=%zu cluster=%zu",
                    bot->GetInstanceId(), bot->GetGUIDLow(), seedTarget->GetGUIDLow(), eagles.size(), bestCount);
                return true;
            }
        }
        if (hunter && !eagles.empty())
        {
            // Pick off exposed eagles while the warlock handles the clustered ones.
            SpellEntry const* blast = sServerFacade.LookupSpellInfo(ai::akilzon::SeedExplosion);
            float const radius = blast ? GetSpellRadius(sSpellRadiusStore.LookupEntry(blast->EffectRadiusIndex[EFFECT_INDEX_0])) : 0.0f;
            float distance = std::numeric_limits<float>::max();
            for (Creature* eagle : eagles)
            {
                if (!PossibleAttackTargetsValue::AllowsTarget(eagle, bot)) continue;
                size_t neighbours = 0;
                for (Creature* other : eagles)
                    if (eagle == other || eagle->IsWithinDistInMap(other, radius))
                        ++neighbours;
                if (neighbours >= ai::akilzon::SeedPackSize) continue;
                float const candidate = eagle == previous ? -1.0f : bot->GetDistance(eagle);
                if (candidate < distance)
                {
                    target = eagle;
                    distance = candidate;
                }
            }
        }

        auto* context = ai->GetAiObjectContext();
        if (previous != target)
        {
            if (!bot->CanAttack(target) || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
            if (bot->IsNonMeleeSpellCasted(false, false, true)) return true;
            if (!bot->Attack(target, false)) return false;
            context->GetValue<ObjectGuid>("old target")->Set(previous ? previous->GetObjectGuid() : ObjectGuid());
            if (hunter && target != boss)
                sLog.outDebug("[ZA] Akilzon hunter instance=%u bot=%u eagle=%u live=%zu",
                    bot->GetInstanceId(), bot->GetGUIDLow(), target->GetGUIDLow(), eagles.size());
        }
        context->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }
    // Reuse the class burst actions during Curator's Evocation or enrage. The normal
    // action path still checks resources, cooldowns and target range.
    static std::vector<std::string> const& EncounterBurstActions(PlayerbotAI* ai, BotMem* m)
    {
        static std::mutex mutex;
        static std::map<std::pair<uint8, int>, std::vector<std::string>> cache;
        std::pair<uint8, int> const key(ai->GetBot()->getClass(), int(m->spec));
        std::lock_guard<std::mutex> lock(mutex);
        auto it = cache.find(key);
        if (it != cache.end())
            return it->second;
        std::vector<std::string> names;
        BurstStrategy burst(ai);
        std::list<TriggerNode*> nodes;
        burst.InitTriggers(nodes, BotState::BOT_STATE_COMBAT);
        for (TriggerNode* node : nodes)
        {
            if (!node) continue;
            names.push_back(node->getName());
            delete node;
        }
        if (ai->GetBot()->getClass() == CLASS_MAGE) names.push_back("icy veins");
        if (ai->GetBot()->getClass() == CLASS_HUNTER) names.push_back("bestial wrath");
        names.push_back("use trinket");
        return cache.emplace(key, std::move(names)).first->second;
    }

    static bool TryCuratorBurst(PlayerbotAI* ai, BotMem* m)
    {
        if (!ai || !m)
            return false;
        Player* bot = ai->GetBot();
        Unit* target = bot ? bot->GetVictim() : nullptr;
        if (!target || !target->IsAlive() || target->GetTypeId() != TYPEID_UNIT
            || !ai::bossburst::CuratorBurnPhase(bot, target))
            return false;
        Creature* boss = bot->GetMap()->GetCreature(target->GetObjectGuid());
        bool const engaged = boss && boss->IsInCombat() && partypos::EngagedByParty(bot, boss);
        if (!ai::curatorburst::BossBurstEligible(bot->IsInCombat(), bot->IsAlive(),
            PlayerbotAI::IsHeal(bot), ai::curatorburst::IsCuratorBoss(target->GetEntry()),
            boss && boss->IsAlive(), engaged))
            return false;
        // The ordinary offensive hold still wins: a burst cast must not jump the
        // tank threat gate during Evocation.
        if (AttackAction::WaitingForTankThreat(ai, bot, target))
            return false;
        std::vector<std::string> const& names = EncounterBurstActions(ai, m);
        if (names.empty())
            return false;
        uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        bool const quiet = m->curatorBurstLogAt
            && WorldTimer::getMSTimeDiff(m->curatorBurstLogAt, now) < 10000;
        bool logged = false;
        for (std::string const& name : names)
        {
            if (ai->DoSpecificAction(name, Event("curator burst"), true))
            {
                m->curatorBurstLogAt = now;
                sLog.outError("[KARA-BURST] inst=%u guid=%u class=%u evocation=1 eligible=1 spell=%s result=success",
                    bot->GetInstanceId(), bot->GetGUIDLow(), uint32(bot->getClass()), name.c_str());
                return true;
            }
            if (!quiet)
            {
                logged = true;
                sLog.outError("[KARA-BURST] inst=%u guid=%u class=%u evocation=1 eligible=1 spell=%s result=blocked",
                    bot->GetInstanceId(), bot->GetGUIDLow(), uint32(bot->getClass()), name.c_str());
            }
        }
        if (logged)
            m->curatorBurstLogAt = now;
        return false;
    }

    static bool TryPrinceBurst(PlayerbotAI* ai, BotMem* m, bool groupHaste)
    {
        Player* bot = ai->GetBot();
        if (bot->GetMapId() != 532 || !bot->IsInCombat() || bot->HasAura(30843)
            || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        if (groupHaste && bot->getClass() != CLASS_SHAMAN) return false;

        Unit* prince = bot->GetVictim();
        if (groupHaste && (!prince || prince->GetEntry() != 15690))
        {
            auto& store = bot->GetMap()->GetObjectsStore();
            for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
                if (it->second && it->second->GetEntry() == 15690 && partypos::EngagedByParty(bot, it->second))
                { prince = it->second; break; }
        }
        if (!prince || prince->GetEntry() != 15690 || !partypos::EngagedByParty(bot, prince)
            || !bossburst::PrinceBurstReady(prince->GetHealthPercent())) return false;

        auto const cast = [&](std::string const& name)
        {
            if (!ai->DoSpecificAction(name, Event("prince burst"), true)) return false;
            sLog.outError("[PRINCE-BURST] inst=%u guid=%u hp=%.2f action=%s",
                bot->GetInstanceId(), bot->GetGUIDLow(), prince->GetHealthPercent(), name.c_str());
            return true;
        };
        if (groupHaste)
        {
            if (bot->HasAura(2825) || bot->HasAura(32182)) return false;
            return cast("heroism") || cast("bloodlust");
        }

        bool const melee = ai->IsMelee(bot);
        float const range = partypos::UsableCombatRange(bot, prince,
            melee ? partypos::ROLE_MELEE : partypos::ROLE_RANGED, false);
        bool const inRange = melee ? bot->IsWithinDistInMap(prince, range)
            : bot->IsInMap(prince) && bot->GetDistance(prince, true, DIST_CALC_COMBAT_REACH) <= range;
        if (!inRange || !bot->IsWithinLOSInMap(prince)
            || AttackAction::WaitingForTankThreat(ai, bot, prince)) return false;
        for (std::string const& name : EncounterBurstActions(ai, m))
            if (cast(name)) return true;
        return false;
    }

    // [2026-11-23 站长口径] **AOE 口径 = "AOE 技能能打到的怪"**（替代"以 bot 为圆心 10/30 码"）。
    //   每个专精挑出它真正会放的那一发 AOE（TBC 法术名，`SpellId()` 解析 rank）：
    //     big=false  → 自身周围技（旋风/奥爆/奉献/冰环…），圆心 = bot
    //     big=true   → 远程/落点技（暴风雪/烈焰风暴/种子/飓风/乱射…），圆心 = 当前击杀目标
    //   半径一律取 DBC `spellradius`；解析不到才回落到旧值（10/30）。
    char const* SpecAoeSpellName(Player* bot, BotMem* m, bool big)
    {
        switch (bot->getClass())
        {
            case CLASS_MAGE:
                if (m->spec == Spec::Arcane) return big ? "blizzard" : "arcane explosion";
                if (m->spec == Spec::Fire)   return big ? "flamestrike" : "blast wave";
                return big ? "blizzard" : "frost nova";
            case CLASS_WARLOCK:
                if (m->spec == Spec::Affliction) return big ? "seed of corruption" : "hellfire";
                return big ? "rain of fire" : "hellfire";
            case CLASS_PRIEST:
                return big ? "holy nova" : "holy nova";
            case CLASS_DRUID:
                if (m->spec == Spec::Feral) return "swipe";
                return big ? "hurricane" : "hurricane";
            case CLASS_SHAMAN:
                return "chain lightning";
            case CLASS_HUNTER:
                return "volley";
            case CLASS_WARRIOR:
                return big ? "thunder clap" : "whirlwind";
            case CLASS_ROGUE:
                return "blade flurry";
            case CLASS_PALADIN:
                return "consecration";
            default:
                return nullptr;
        }
    }

    float AoeRadiusForSpec(Player* bot, BotMem* m, bool big, float fallback)
    {
        PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
        if (!ai) return fallback;
        char const* name = SpecAoeSpellName(bot, m, big);
        if (!name) return fallback;
        uint32 const id = SpellId(ai, bot, m, name, false);
        SpellEntry const* sp = sServerFacade.LookupSpellInfo(id);
        if (!sp) return fallback;
        float radius = 0.0f;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!sp->EffectRadiusIndex[i]) continue;
            SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(sp->EffectRadiusIndex[i]);
            if (entry && float(entry->Radius) > radius) radius = float(entry->Radius);
        }
        // 命中按"半径 + 目标体积"判，这里给 1.5 码余量，避免贴边目标漏数。
        return radius > 0.0f ? radius + 1.5f : fallback;
    }

    // 这一发 AOE 是"落点技"（暴风雪/烈焰风暴/种子/飓风/乱射）还是"自身周围技"
    //   （奥爆/奉献/旋风/神圣新星/横扫）。前者圆心=当前击杀目标，后者圆心=bot 自己。
    bool AoeUsesGroundTarget(PlayerbotAI* ai, Player* bot, BotMem* m, bool big)
    {
        if (!ai) return false;
        char const* name = SpecAoeSpellName(bot, m, big);
        if (!name) return false;
        uint32 const id = SpellId(ai, bot, m, name, false);
        SpellEntry const* sp = sServerFacade.LookupSpellInfo(id);
        return sp && (sp->Targets & TARGET_FLAG_DEST_LOCATION);
    }

    void BuildSnapshot(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        Player* bot = ai->GetBot();
        s.bot = bot;
        s.target = (bot->GetVictim() && bot->GetVictim()->IsAlive()) ? bot->GetVictim() : nullptr;
        s.selfHp = bot->GetHealthPercent();

        // 主资源：法力职业看蓝 %；怒战看怒气、盗�?猫德看能量（都换算成占满值的 %，同时保留原始值）
        uint32 const maxMana = bot->GetMaxPower(POWER_MANA);
        if (maxMana)
            s.power = 100.0f * float(bot->GetPower(POWER_MANA)) / float(maxMana);
        else
            s.power = 100.0f;

        s.rage = int32(bot->GetPower(POWER_RAGE));
        s.energy = int32(bot->GetPower(POWER_ENERGY));
        s.combo = s.target && bot->GetComboTargetGuid() == s.target->GetObjectGuid()
            ? bot->GetComboPoints() : 0;

        if (!maxMana)
        {
            // 物理职业用怒气/能量�?资源"
            uint32 const maxRage = bot->GetMaxPower(POWER_RAGE);
            if (maxRage)
                s.power = 100.0f * float(s.rage) / float(maxRage);
            else
                s.power = float(s.energy);
        }

        // [2026-10-30 修] IsNonMeleeSpellCasted 的第三参 skipAutorepeat 默认 false ⇒ 自动射击
        //   （CURRENT_AUTOREPEAT_SPELL）也算"正在读条"。猎人自动射击一直挂着 ⇒ s.casting 恒 true
        //   ⇒ TickHunter 在 `if (s.casting) return true` 就返回：稳固射击/猎人印记/毒蛇钉刺整场 0 次
        //   （实测 marks 40 秒 casts=19、top 只有 75:18 = 自动射击的重复登记）。自动射击不是"读条"，跳过它。
        s.casting = bot->IsNonMeleeSpellCasted(false, false, true);
        s.moving = bot->IsMoving();
        s.silenced = bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_SILENCED);

        if (s.target)
        {
            s.targetHp = s.target->GetHealthPercent();
            s.dist = bot->GetDistance(s.target);
        }

        // ==================================================================
        // [2026-11-02 PERF] 闸门 C：**贵数据统一 300ms 缓存**（站长口径：与真人反应时间同量级）
        //   贵 = 敌对计数（老路径 = 每项一次全网格遍历）、仇恨、nearby 列表（每只怪还要刷 DoT 剩余）。
        //   便宜且必须每 tick 新的（血量/资源/读条/距离/猎人时间轴）在上面已经现算。
        //   ⚠️ 缓存带 target 指纹：换目标必重算（threat/nearby 都是"对当前目标"的口径）。
        //   ⚠️ 救急判断（低血/近身）不走这里：它们读的是上面那几个直接字段，不受缓存影响。
        //   `snapshot_cache_ms=0` 可整体回滚成旧行为（每 tick 全量算）。
        // ==================================================================
        uint32 const snapNowMs = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        uint32 const cacheMs = uint32(TP(m, "snapshot_cache_ms", 300.0));
        ObjectGuid const snapTargetGuid = s.target ? s.target->GetObjectGuid() : ObjectGuid();
        bool const countsFresh = cacheMs && m->scanCacheValid && m->scanCacheAt
            && m->scanCacheTarget == snapTargetGuid
            && WorldTimer::getMSTimeDiff(m->scanCacheAt, snapNowMs) < cacheMs;
        if (countsFresh)
        {
            s.pack10 = m->cPack10;
            s.pack30 = m->cPack30;
            s.engaged10 = m->cEng10;
            s.engaged30 = m->cEng30;
            s.aoe10 = m->cAoe10;
            s.aoe30 = m->cAoe30;
            s.myThreat = m->cMyThreat;
            s.tankThreat = m->cTankThreat;
            s.tankAlive = m->cTankAlive;
        }
        else
        {
            // [2026-11-23 站长口径] AOE 计数改成"这一发 AOE 能打到几只"：
            //   一次 60 码扫描算出全部六个数（旧的 pack/engaged 保留给诊断与别的判据，
            //   aoe10/aoe30 才是 AoeCount10/30 的输入）。比以前 4 次独立扫描更省。
            std::vector<Unit*> near;
            CountHostilesNear(ai, bot, 60.0f, &near, false);
            bool const engagedOnly = (TP(m, "aoe_require_engaged", 1.0) >= 1.0);
            Unit* const center10 = bot;
            Unit* const center30 = (s.target && s.target->IsAlive() && AoeUsesGroundTarget(ai, bot, m, true))
                ? s.target : bot;
            float const radius10 = AoeRadiusForSpec(bot, m, false, 10.0f);
            float const radius30 = AoeRadiusForSpec(bot, m, true, 30.0f);
            int pack10 = 0, pack30 = 0, eng10 = 0, eng30 = 0, aoe10 = 0, aoe30 = 0;
            for (Unit* u : near)
            {
                if (!u) continue;
                bool const engaged = IsEngagedHostile(u);
                float const toBot = bot->GetDistance(u);
                if (toBot <= 10.0f) { ++pack10; if (engaged) ++eng10; }
                if (toBot <= 30.0f) { ++pack30; if (engaged) ++eng30; }
                if (engagedOnly && !engaged) continue;
                if (bot->IsInMap(u) && center10->GetDistance(u) <= radius10) ++aoe10;
                if (bot->IsInMap(u) && center30->GetDistance(u) <= radius30) ++aoe30;
            }
            s.pack10 = pack10;
            s.pack30 = pack30;
            s.engaged10 = eng10;
            s.engaged30 = eng30;
            s.aoe10 = aoe10;
            s.aoe30 = aoe30;

            // Read both threat values on this target. Share tank selection with the attack gate.
            s.myThreat = 0.0f;
            s.tankThreat = 0.0f;
            s.tankAlive = s.target && HasGroupTank(bot);
            if (s.target)
            {
                s.myThreat = s.target->getThreatManager().getThreat(bot);
                if (s.tankAlive)
                    s.tankThreat = ThreatValue::GetTankThreat(ai, s.target,
                        AttackAction::UsesRankedTankCeiling(s.target, bot) ? 1u : 0u);
            }
            m->cPack10 = s.pack10;
            m->cPack30 = s.pack30;
            m->cEng10 = s.engaged10;
            m->cEng30 = s.engaged30;
            m->cAoe10 = s.aoe10;
            m->cAoe30 = s.aoe30;
            m->cMyThreat = s.myThreat;
            m->cTankThreat = s.tankThreat;
            m->cTankAlive = s.tankAlive;
            m->scanCacheTarget = snapTargetGuid;
            m->scanCacheAt = snapNowMs;
            m->scanCacheValid = true;
        }

        // [2026-10-31] 猎人时间轴字段：只在猎人 spec 计算（别的职业不碰这几个成员，
        //   保持默认值 0/1500/false，避免每 tick 多做几次法术/光环查询）。
        if (IsHunterSpec(m->spec))
        {
            // 到下一发自动射击的剩余毫秒。
            //   ⚠️ `getAttackTimer(RANGED_ATTACK)` 在本核心是**死值**（见 BotMem 里的取证注释），
            //   只保留原始值进诊断；真正可用的剩余时间由"自动射击计数 + 观测周期"反推。
            uint32 const rawTimer = bot->getAttackTimer(RANGED_ATTACK);
            uint32 const nowMs = WorldTimer::getMSTime();
            uint32 const safeNow = nowMs ? nowMs : 1;
            bool const repeatPresent = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr;
            // [2026-11-02 PERF] 观测逻辑抽到 HunterObserveAutoShot()（闸门 A 的 tick 也要跑它）
            HunterObserveAutoShot(bot, m);

            s.autoRemainMs = int(bot->GetAutoRepeatRemainingMs());

            int const steady = HunterRangedCastMs(ai, m, "steady shot");
            s.steadyCastMs = steady ? steady : int(TP(m, "steady_cast_ms", 1500.0));

            s.multiReady = Ready(bot, SpellId(ai, bot, m, "multi-shot", false));
            s.arcaneReady = Ready(bot, SpellId(ai, bot, m, "arcane shot", false));
            s.killCommandReady = Ready(bot, SpellId(ai, bot, m, "kill command", false));

            if (!m->steadyCastLogged)
            {
                m->steadyCastLogged = true;
                sLog.outError("[DPSFSM-HUNTER] %s spec=%s autoRemain=%dms(observed interval=%ums rawTimer=%ums) "
                    "steadyCast=%dms(%s) rangedMod=%.3f weapon=%ums hasted=%.0f multi=%d arcane=%d kc=%d dist=%.1f",
                    bot->GetName(), ai::dpsfsm::SpecName(m->spec), s.autoRemainMs, m->autoShotInterval,
                    rawTimer, s.steadyCastMs, steady ? "core" : "fallback", HunterRangedSpeedMod(bot),
                    bot->GetAttackTime(RANGED_ATTACK),
                    double(bot->GetFloatValue(static_cast<uint16>(UNIT_FIELD_BASEATTACKTIME)
                        + static_cast<uint16>(RANGED_ATTACK))),
                    s.multiReady ? 1 : 0, s.arcaneReady ? 1 : 0, s.killCommandReady ? 1 : 0, s.dist);
            }
        }

        // [2026-11-01 站长口径] **B. NearbyEnemy**：只在多目标专精里填（别的专精第一行就 return），
        //   紧随其后打 [DPSFSM-NEAR]（10 秒节流、前 3 只）。放在快照的最后，是为了让"填表"与
        //   "用表"看到**同一份**局面（多目标铺场直接读 s.nearby，不再自己去扫一遍）。
        //   [2026-11-02 PERF] 与上面同一份 300ms 缓存：每只怪还要刷一遍 DoT 剩余（`TargetAuraRemain`
        //   按法术链逐个 GetSpellAuraHolder），250 bot 时这笔账比网格遍历还贵。
        if (countsFresh)
            s.nearby = m->cNearby;
        else
        {
            BuildNearbyEnemies(ai, m, s);
            m->cNearby = s.nearby;
        }
        NearbyLogTick(m, s);
    }

    void LogTransition(PlayerbotAI* ai, BotMem* m, Snapshot& s, State next)
    {
        if (m->state == next)
            return;
        Player* bot = s.bot;
        sLog.outError("[DPSFSM] %s %-13s %s -> %-8s hp=%3.0f%% res=%3.0f%% tgt=%3.0f%% pack=%d/%d dist=%4.1f cast=%d gcd=%d",
            bot->GetName(), ai::dpsfsm::SpecName(m->spec), ai::dpsfsm::StateName(m->state), ai::dpsfsm::StateName(next),
            s.selfHp, s.power, s.targetHp, s.pack10, s.pack30, s.dist, s.casting ? 1 : 0, s.gcd ? 1 : 0);
        m->state = next;
        if (next == State::Idle)
            m->castCount = 0;
    }

    // ==========================================================================
    // [2026-10-31 站长口径] 有蓝职业（奥法/冰法）的耗蓝账本（DPM 用）
    //   `spent` 只根据**真的施法成功**的记录累加，单价一律取 `SpellEntry->manaCost`
    //   （拿不到 entry 就跳过，绝不按蓝量百分比瞎估）。这里只记账，不做任何条件判断，
    //   所以 mode=1/2/3/4 的施法路径行为不变（只多一行统计）。
    //
    //   结算点 = 核心的 `Player::botSpellCounts`（id → 成功施法次数），**按次数差结算**，
    //   而不是在每个施法函数里各写一遍 `manaSpent += ...`：
    //     · mode=5 的 CastChecked / TryCastAt / CastIdAt / CastSelfCentered 每次成功都会
    //       `PlayerbotAI::RecordSpellCast` ⇒ 计数 +1；
    //     · mode=1/2/3 的评分路径走 `dpsvalue::CastId`（DpsValue.inc，不在本次允许改动的文件里），
    //       它同样只调 `RecordSpellCast` ⇒ 只有按"成功次数差"结算才能一次覆盖两条路径，
    //       也不会因为两处都 + 而重复计数。
    //   粒度 = 相邻两次 Sync（Tick 每 tick 调一次），但只包含真实成功的施法，不含"施法被拒"。
    // ==========================================================================
    void SyncManaSpent(BotMem* m, Player* bot)
    {
        if (!m || !bot)
            return;
        if (m->spec != Spec::Arcane && m->spec != Spec::Frost)
            return;
        for (std::map<uint32, uint64>::const_iterator it = bot->botSpellCounts.begin();
            it != bot->botSpellCounts.end(); ++it)
        {
            uint32 const id = it->first;
            uint64 const total = it->second;
            uint64& seen = m->manaCounts[id];
            if (total <= seen)
            {
                if (total < seen)       // 计数被重置（重登/重置统计）⇒ 重新对齐，不补差额
                    seen = total;
                continue;
            }
            uint64 const fresh = total - seen;
            seen = total;
            SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
            if (!entry)                 // 拿不到法术模板 ⇒ 跳过，不瞎估
                continue;
            m->manaSpent += uint64(entry->manaCost) * fresh;
        }
    }

    // [DPSFSM-MANA] <bot> spent=<累计法力消耗> pct=<当前蓝量%>：10 秒一条节流（不是每 tick 打）。
    //   由 Tick() 在本 tick 末尾统一调用（mode=5 走完 FSM / mode=1/2/3 走完策略表之后），
    //   两种模式的统计口径一致，可以直接横向比 DPM。
    void ManaLogTick(BotMem* m, Player* bot)
    {
        if (!m || !bot)
            return;
        if (m->spec != Spec::Arcane && m->spec != Spec::Frost)
            return;
        SyncManaSpent(m, bot);          // 先结算本 tick 之前新增的成功施法
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (m->lastManaLog && WorldTimer::getMSTimeDiff(m->lastManaLog, safeNow) < 10000)
            return;
        m->lastManaLog = safeNow;
        m->lastManaSpent = m->manaSpent;
        sLog.outError("[DPSFSM-MANA] %s spent=%llu pct=%.0f",
            bot->GetName(), (unsigned long long)m->manaSpent, bot->GetPowerPercent());
    }

    // ==========================================================================
    // [2026-11-01 站长口径] A. per-spell 伤害日志（BIS 的"套装占比 × 提升"要用**真实占比**）
    // --------------------------------------------------------------------------
    // 核心给的是**累计总量**，没有逐技能伤害：唯一写入点是 `Unit.cpp → Unit::DealDamage()`
    //   里那段 `static_cast<Player*>(dealer)->botDamageDealt += damage;`
    //   （`botSpellCounts` 只有**次数**，这也是 `[DUMMY] top=id:次数` 只有次数的原因）。
    //   所以这里做两件事：
    //   ① **真值**：每 tick 采 `botDamageDealt` 的增量 —— 真的是这个 bot 本体打出的伤害
    //      （含直伤/DoT/触发；**不含宠物/图腾**：它们走 `botPetDamageDealt` 另一本账，故意不混）；
    //   ② **拆分（估算）**：施法成功时自己排"落地时刻"（直伤 = 读条结束即落地；DoT = 每 period
    //      一跳），增量到了就归因给**最早到点**的那条事件。
    //   ⇒ 每个技能的 `dmg` 是它自己的真伤害，`pct` 的分母是**同一个**总量，所以同一轮里
    //      `Σpct(技能) + white_pct + unattributed_pct ≈ 100`（汇总行见 DmgLogLines 的 total= 行）。
    //   已知误差（不掩饰、也不平摊）：
    //     · 同一 tick 里有两条事件同时落地（例如白字 + 瞬发技）⇒ 这块增量整块记给其中一条；
    //     · DoT 落地时刻按 `dot_tick_ms`(3000) 排，读条/延迟会让实际跳点漂移 ±几百毫秒
    //       （容差 `dmg_attr_tol`，默认 1200ms 内算命中）；
    //     · 触发/饰品/来源不明的伤害没有事件 ⇒ 进 `unattributed`，绝不平摊到某个技能上。
    // ==========================================================================

    // 这个法术会不会**直接**造成伤害（只用来决定"要不要排落地事件"；buff/姿态/诅咒不排）。
    bool SpellHasDirectDamage(SpellEntry const* e)
    {
        if (!e)
            return false;
        return IsSpellHaveEffect(e, SPELL_EFFECT_SCHOOL_DAMAGE)
            || IsSpellHaveEffect(e, SPELL_EFFECT_WEAPON_DAMAGE)
            || IsSpellHaveEffect(e, SPELL_EFFECT_WEAPON_PERCENT_DAMAGE)
            || IsSpellHaveEffect(e, SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL)
            || IsSpellHaveEffect(e, SPELL_EFFECT_NORMALIZED_WEAPON_DMG)
            || IsSpellHaveEffect(e, SPELL_EFFECT_HEALTH_LEECH)
            || IsSpellHaveEffect(e, SPELL_EFFECT_POWER_DRAIN);
    }

    // 这个法术会不会挂**周期性伤害**（痛/触/腐蚀/献祭/月火/烈焰震击…）。
    bool SpellHasPeriodicDamage(SpellEntry const* e)
    {
        if (!e)
            return false;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (e->Effect[i] != SPELL_EFFECT_APPLY_AURA)
                continue;
            uint32 const aura = e->EffectApplyAuraName[i];
            if (aura == SPELL_AURA_PERIODIC_DAMAGE || aura == SPELL_AURA_PERIODIC_DAMAGE_PERCENT
                || aura == SPELL_AURA_PERIODIC_LEECH)
                return true;
        }
        return false;
    }

    // 预测读条（毫秒）—— 只用来排"落地时刻"，不参与任何决策。
    //   ⚠️ `GetSpellCastTime(entry, nullptr)` 返回的是**基础**读条：核心只在有 `Spell` 对象的路径上
    //   才应用 `SPELLMOD_CASTING_TIME`（天赋减读条）与 `UNIT_MOD_CAST_SPEED`（急速）。不补这两层，
    //   排出来的落地时刻会**系统性偏晚**（实测奥法带急速的奥冲差到 1 秒以上，几乎每次都要靠软归因兜）。
    int PredictedCastMs(Player* bot, uint32 spellId, SpellEntry const* e)
    {
        if (!e)
            return 0;
        int32 t = int32(GetSpellCastTime(e, nullptr));
        if (t <= 0)
            return 0;
        if (bot)
        {
            if (Player* modOwner = bot->GetSpellModOwner())
                modOwner->ApplySpellMod(spellId, SPELLMOD_CASTING_TIME, t);
            float const speed = bot->GetFloatValue(UNIT_MOD_CAST_SPEED);
            if (speed > 0.1f && speed < 3.0f)
                t = int32(float(t) * speed);
        }
        if (t < 0)
            t = 0;
        if (t > 10000)
            t = 10000;
        return int(t);
    }

    // 排一条（DoT 是若干条）"预计在 atMs 让 botDamageDealt 增长"的事件。
    void DmgPushExpect(BotMem* m, Player* bot, uint32 spellId, uint32 nowMs)
    {
        if (!m || !spellId)
            return;
        SpellEntry const* e = sServerFacade.LookupSpellInfo(spellId);
        if (!e)
            return;
        bool const direct = SpellHasDirectDamage(e);
        bool const periodic = SpellHasPeriodicDamage(e);
        if (!direct && !periodic)
            return;             // 纯 buff/姿态/诅咒：不排事件，免得抢走别人的伤害增量
        uint32 const castMs = uint32(PredictedCastMs(bot, spellId, e));
        uint32 const landMs = nowMs + castMs;
        if (direct)
            m->dmgExpect.push_back(DmgExpect{ spellId, landMs });
        if (periodic)
        {
            int const fallback = int(TP(m, "dot_tick_ms", 3000.0));
            int const fallbackPer = fallback > 0 ? fallback : 3000;
            int32 const dur = GetSpellDuration(e);
            int const full = dur > 0 ? int(dur) : 0;
            bool const channeled = IsChanneledSpell(e);
            for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
            {
                if (e->Effect[i] != SPELL_EFFECT_APPLY_AURA)
                    continue;
                uint32 const aura = e->EffectApplyAuraName[i];
                if (aura != SPELL_AURA_PERIODIC_DAMAGE && aura != SPELL_AURA_PERIODIC_DAMAGE_PERCENT
                    && aura != SPELL_AURA_PERIODIC_LEECH)
                    continue;
                // 真实跳间隔 = DBC 的 `EffectAmplitude`（核心 `SetModifier(..., spellproto->EffectAmplitude[eff])`
                //   直接把它写进 `Modifier::periodictime`）—— 不要用固定 3000：
                //   引导技（鞭笞/吸取生命）是 **1000ms**，用 3000 排会把三跳全排晚 ⇒ 全落进 unattributed。
                int const per = e->EffectAmplitude[i] ? int(e->EffectAmplitude[i]) : fallbackPer;
                int const fullMs = full > 0 ? full : (channeled ? per : 12000);
                // ⚠️ 引导法术从**引导开始**就跳（读条时间本身就是引导时长），所以基准 = now；
                //   普通 DoT（无常/献祭这类读条技）要等读条结束才挂上 ⇒ 基准 = now + 读条。
                uint32 const base = channeled ? nowMs : landMs;
                int ticks = fullMs / per;
                if (ticks < 1) ticks = 1;
                if (ticks > 40) ticks = 40;     // 上限：防止永久 DoT 排一长串
                for (int k = 1; k <= ticks; ++k)
                    m->dmgExpect.push_back(DmgExpect{ spellId, base + uint32(k * per) });
            }
        }
        // 上限：排了但没落地的事件（目标死了/被驱散/抵抗）只会过期；这里再兜一刀防无界增长。
        if (m->dmgExpect.size() > 256)
            m->dmgExpect.erase(m->dmgExpect.begin(), m->dmgExpect.begin() + 128);
    }

    // 每 tick 结算一次：新施法 → 排队；伤害增量 → 归因。
    void DmgSync(BotMem* m, Player* bot)
    {
        if (!m || !bot)
            return;
        uint32 nowMs = WorldTimer::getMSTime();
        if (!nowMs)
            nowMs = 1;
        uint64 const total = bot->botDamageDealt;
        uint64 const melee = bot->botMeleeHits;

        // ① 基线：第一次采样 / 距上次采样太久（脱战、卡 tick、换图）/ 计数被重置（重登）
        //    ⇒ 只对齐基线、清掉旧事件，**不归因**（否则这段空档的伤害会落到一个不相干的技能上）。
        if (!m->dmgSeenAt || WorldTimer::getMSTimeDiff(m->dmgSeenAt, nowMs) > 3000
            || total < m->dmgSeenTotal)
        {
            m->dmgSeenTotal = total;
            m->dmgSeenMelee = melee;
            m->dmgSeenAt = nowMs;
            m->dmgExpect.clear();
            m->spellCountsSeen = bot->botSpellCounts;
            return;
        }

        // ② 新成功的施法 ⇒ 排落地事件。结算口径与 SyncManaSpent 完全相同（按 `botSpellCounts`
        //    的次数差）：mode=5 的 CastChecked/CastSelfCentered/CastIdAt 与 legacy 路径都会经过
        //    `PlayerbotAI::RecordSpellCast`，一处结算就全盖住。
        for (std::map<uint32, uint64>::const_iterator it = bot->botSpellCounts.begin();
            it != bot->botSpellCounts.end(); ++it)
        {
            uint32 const id = it->first;
            uint64 const nowCount = it->second;
            uint64& seen = m->spellCountsSeen[id];
            if (nowCount == seen)
                continue;
            if (nowCount < seen)            // 计数被重置 ⇒ 重新对齐，不补差额
            {
                seen = nowCount;
                continue;
            }
            uint64 const fresh = nowCount - seen;
            seen = nowCount;
            // 同一 tick 里重复施放同一技能极少（GCD 1.5s）；真有也只补 3 条，别把误差放大。
            uint64 const push = fresh > 3 ? 3 : fresh;
            for (uint64 i = 0; i < push; ++i)
                DmgPushExpect(m, bot, id, nowMs);
        }

        // ③ 清掉过期事件（排了但一直没落地：目标死了/被驱散/抵抗）
        //   ⚠️ 这里**必须用有符号比较**：`WorldTimer::getMSTimeDiff(a,b)` 算的是 `b-a`，
        //      对未来时刻会回绕成一个巨大的数 —— 曾经写成 `getMSTimeDiff(e.atMs, nowMs) < 5000`
        //      ⇒ 把**所有还没到的** DoT 跳点当场删光，实测暗牧 5 目标有 52% 伤害落进 unattributed。
        if (!m->dmgExpect.empty())
        {
            std::vector<DmgExpect> keep;
            keep.reserve(m->dmgExpect.size());
            for (DmgExpect const& e : m->dmgExpect)
            {
                if ((long long)e.atMs + 5000 >= (long long)nowMs)   // 未来 / 过去不到 5 秒
                    keep.push_back(e);
            }
            if (keep.size() != m->dmgExpect.size())
                m->dmgExpect.swap(keep);
        }

        // ④ 增量归因
        uint64 const dTotal = total > m->dmgSeenTotal ? total - m->dmgSeenTotal : 0;
        uint64 const dMelee = melee > m->dmgSeenMelee ? melee - m->dmgSeenMelee : 0;
        m->dmgSeenTotal = total;
        m->dmgSeenMelee = melee;
        m->dmgSeenAt = nowMs;
        if (!dTotal)
            return;

        // 选"已经到点（容差内）"的事件里**离现在最近**的那条：优先刚落地的那一跳（`d<=0`），
        //   未来 `dmg_attr_tol` 内提前几毫秒到账的排程也够格，但优先级更低。
        //   同 tick 多条落地时先记给最近的一条，下一条增量再归到下一条事件 ——
        //   核心没有逐事件伤害接口，这是能拿到的最好近似。
        uint32 const tolMs = uint32(TP(m, "dmg_attr_tol", 1200.0));
        int pick = -1;
        long long bestScore = 0;
        for (size_t i = 0; i < m->dmgExpect.size(); ++i)
        {
            DmgExpect const& e = m->dmgExpect[i];
            long long const d = (long long)e.atMs - (long long)nowMs;
            if (d > (long long)tolMs)
                continue;               // 还没到点
            if (d < -(long long)(tolMs * 2))
                continue;               // 迟到太多（上面③已经清过一轮，这里再兜一刀）
            long long const score = (d >= 0) ? (d + 1000000) : (-d);
            if (pick < 0 || score < bestScore)
            {
                pick = int(i);
                bestScore = score;
            }
        }
        if (pick >= 0)
        {
            uint32 const spellId = m->dmgExpect[size_t(pick)].spellId;
            m->dmgExpect.erase(m->dmgExpect.begin() + pick);
            m->dmgBySpell[spellId] += dTotal;
            ++m->hitsBySpell[spellId];
        }
        else if (dMelee)
        {
            // 没有到点的法术事件，但白字计数涨了 ⇒ 这段增量就是白字（id=0）
            m->dmgBySpell[0] += dTotal;
            ++m->hitsBySpell[0];
        }
        else
        {
            // ⑤ 软归因：**预测时刻略微偏了**（急速、服务器拍、读条被打断重放）时，把增量记给
            //   队列里"离现在最近"的那条事件（|d| ≤ `dmg_attr_soft_ms`，默认 2500）。
            //   这不是凭空的平摊：候选仍然必须是"我们自己排的、还没被消耗的伤害事件"；
            //   真的一条都挨不上（触发/饰品/来源不明）才进 `unattributed`。
            //   `dmg_attr_soft_ms=0` 可整段关掉（A/B 用）。
            uint32 const softMs = uint32(TP(m, "dmg_attr_soft_ms", 2500.0));
            int soft = -1;
            long long softGap = 0;
            if (softMs)
            {
                for (size_t i = 0; i < m->dmgExpect.size(); ++i)
                {
                    long long const d = (long long)m->dmgExpect[i].atMs - (long long)nowMs;
                    long long const gap = d >= 0 ? d : -d;
                    if (gap > (long long)softMs)
                        continue;
                    if (soft < 0 || gap < softGap)
                    {
                        soft = int(i);
                        softGap = gap;
                    }
                }
            }
            if (soft >= 0)
            {
                uint32 const spellId = m->dmgExpect[size_t(soft)].spellId;
                m->dmgExpect.erase(m->dmgExpect.begin() + soft);
                m->dmgBySpell[spellId] += dTotal;
                ++m->hitsBySpell[spellId];
                ++m->dmgSoft;
                if (softGap > int64(m->dmgSoftMaxGap))
                    m->dmgSoftMaxGap = uint32(softGap);
            }
            else
                m->dmgUnattributed += dTotal;   // 触发/饰品/来源不明：单列，不平摊
        }
    }

    // 打印这轮到目前为止的 per-spell 账（每 10 秒一条 + 轮末一条；轮末 final=1）。
    void DmgLogLines(BotMem* m, char const* who, bool final)
    {
        if (!m || !who || !*who)
            return;
        uint64 total = m->dmgUnattributed;
        for (std::map<uint32, uint64>::const_iterator it = m->dmgBySpell.begin();
            it != m->dmgBySpell.end(); ++it)
            total += it->second;
        if (!total)
        {
            if (final)
                sLog.outError("[DPSFSM-DMG] %s total=0 final=1", who);
            return;
        }

        // 按伤害降序（脚本和人眼都先看大的）
        std::vector<std::pair<uint64, uint32>> rows;
        rows.reserve(m->dmgBySpell.size());
        for (std::map<uint32, uint64>::const_iterator it = m->dmgBySpell.begin();
            it != m->dmgBySpell.end(); ++it)
        {
            if (it->second)
                rows.push_back(std::make_pair(it->second, it->first));
        }
        std::sort(rows.begin(), rows.end(),
            [](std::pair<uint64, uint32> const& a, std::pair<uint64, uint32> const& b)
        {
            if (a.first != b.first)
                return a.first > b.first;
            return a.second < b.second;
        });

        double pctSpells = 0.0;
        for (auto const& row : rows)
        {
            uint32 const id = row.second;
            uint64 const dmg = row.first;
            uint64 const hits = m->hitsBySpell.count(id) ? m->hitsBySpell[id] : 0;
            double const pct = 100.0 * double(dmg) / double(total);
            pctSpells += pct;
            char const* name = nullptr;
            if (id)
            {
                SpellEntry const* e = sServerFacade.LookupSpellInfo(id);
                if (e && e->SpellName[0] && *e->SpellName[0])
                    name = e->SpellName[0];
            }
            else
                name = "white/melee";
            sLog.outError("[DPSFSM-DMG] %s spell=%u name=%s hits=%llu dmg=%llu pct=%.1f%s",
                who, id, name ? name : "?", (unsigned long long)hits, (unsigned long long)dmg,
                pct, final ? " final=1" : "");
        }
        uint64 const white = m->dmgBySpell.count(0) ? m->dmgBySpell[0] : 0;
        sLog.outError("[DPSFSM-DMG] %s total=%llu spells_pct=%.1f white_pct=%.1f "
            "unattributed=%llu unattributed_pct=%.1f soft=%u soft_maxgap=%ums%s",
            who, (unsigned long long)total, pctSpells,
            100.0 * double(white) / double(total), (unsigned long long)m->dmgUnattributed,
            100.0 * double(m->dmgUnattributed) / double(total),
            m->dmgSoft, m->dmgSoftMaxGap, final ? " final=1" : "");
    }

    // [DPSFSM-DMG] 的 10 秒节流。**只给 mode=5 出账**：mode=1/2/3/4 的日志保持原样（硬要求）。
    void DmgLogTick(BotMem* m, Player* bot)
    {
        if (!m || !bot)
            return;
        if (m->mode != int(DecisionMode::Fsm))
            return;
        uint32 nowMs = WorldTimer::getMSTime();
        if (!nowMs)
            nowMs = 1;
        if (m->lastDmgLog && WorldTimer::getMSTimeDiff(m->lastDmgLog, nowMs) < 10000)
            return;
        m->lastDmgLog = nowMs;
        if (m->dmgBySpell.empty() && !m->dmgUnattributed)
            return;
        DmgLogLines(m, bot->GetName(), false);
    }

    // [2026-10-29 诊断结论] 原来只判 IsSpellReady 就放，失败也照样每 tick 重试（怒气不够、目标闪避条件、
    //   移动中读条被静默取消…），统计里就出现 "40 秒 1204 次施法"。现在：①先跑一遍完整的 CanCastSpell
    //   （Spell::CheckCast 的怒气/射程/朝向/条件都算上）；②失败按 globalCoolDown 退避，别死循环重试。
    // Area admission must inspect the footprint, including enemies omitted from
    // attack candidates because they are sheeped. Never change core damage/CC rules.
    bool FsmAreaCanAffect(Player* bot, SpellEntry const* spell, float x, float y, float z,
        bool checkPack = true, Unit* jumpTarget = nullptr)
    {
        if (!spell) return false;
        if (IsPositiveSpell(spell->Id) || (!jumpTarget && !IsAreaOfEffectSpell(spell))) return true;
        bool const damage = HasPersistentAuraEffect(spell)
            || IsSpellHaveEffect(spell, SPELL_EFFECT_SCHOOL_DAMAGE)
            || IsSpellHaveEffect(spell, SPELL_EFFECT_WEAPON_DAMAGE)
            || IsSpellHaveEffect(spell, SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL)
            || IsSpellHaveEffect(spell, SPELL_EFFECT_NORMALIZED_WEAPON_DMG)
            || IsSpellHaveEffect(spell, SPELL_EFFECT_WEAPON_PERCENT_DAMAGE)
            || std::find(std::begin(spell->EffectApplyAuraName), std::end(spell->EffectApplyAuraName),
                SPELL_AURA_PERIODIC_DAMAGE) != std::end(spell->EffectApplyAuraName);
        float radius = 0.0f;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
            radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[i])));
        if (jumpTarget)
            radius = SpellTargetMgr::GetJumpRadius(spell->Id);
        bot->ApplySpellMod(spell->Id, SPELLMOD_RADIUS, radius, false);
        if (radius <= 0.0f) return true; // No footprint metadata: leave native targeting authoritative.
        std::list<Unit*> units;
        float const scan = std::sqrt(bot->GetDistance(x, y, z, DIST_CALC_NONE)) + radius + 5.0f;
        MaNGOS::AnyUnitInObjectRangeCheck check(bot, scan);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
        Cell::VisitAllObjects(bot, searcher, scan);
        unsigned hits = 0;
        PlayerbotAI* const ai = bot->GetPlayerbotAI();
        bool const scenario = dpsfsm::SkipEngine(bot->GetGUIDLow());
        for (Unit* enemy : units)
            if (enemy && enemy->IsAlive() && enemy->IsInMap(bot) && bot->CanAttack(enemy)
                && std::sqrt(enemy->GetDistance(x, y, z, DIST_CALC_NONE)) <= radius + enemy->GetCombatReach()
                && (jumpTarget ? jumpTarget->IsWithinLOSInMap(enemy, true)
                    : enemy->IsWithinLOS(x, y, z + bot->GetCollisionHeight(), true))
                && ai::spelladmission::CanAffect(bot, spell, enemy))
            {
                if (!damage || !checkPack) return true;
                if (!PossibleAttackTargetsValue::AllowsTarget(enemy, bot) || enemy->HasBreakableByDamageCrowdControlAura()) return false;
                if (!scenario && AttackAction::WaitingForTankThreat(ai, bot, enemy)) return false;
                if (partypos::EngagedByParty(bot, enemy) || scenario)
                    ++hits;
            }
        if (damage) return hits >= 2;
        return false;
    }

    SpellCastResult FsmCast(Player* bot, char const* reason, Unit* target, uint32 id, uint32 flags)
    {
        SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
        if (!ai::spelladmission::CanAffect(bot, spell, target)
            || !dpsfsm::CanStartDamageArea(bot, spell, target))
            return SPELL_FAILED_IMMUNE;
        return bottrace::Cast(bot, reason, target, id, flags);
    }

    bool MageAreaSafe(PlayerbotAI* ai, Player* bot, uint32 id, float x, float y, float z, bool reserveDamage = true)
    {
        SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
        if (!FsmAreaCanAffect(bot, spell, x, y, z, reserveDamage)) return false;
        if (bot->getClass() != CLASS_MAGE || !spell || IsPositiveSpell(id)
            || !IsAreaOfEffectSpell(spell)) return true;
        float radius = 0.0f;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
            radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[i])));
        bot->ApplySpellMod(id, SPELLMOD_RADIUS, radius);
        if (radius <= 0.0f) return false;
        std::list<Unit*> units;
        float const scan = bot->GetDistance(x, y, z) + radius + 5.0f;
        MaNGOS::AnyUnitInObjectRangeCheck check(bot, scan);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
        Cell::VisitAllObjects(bot, searcher, scan);
        for (Unit* enemy : units)
        {
            if (!enemy || !enemy->IsAlive() || !enemy->IsInMap(bot)
                || !sServerFacade.IsHostileTo(bot, enemy)
                || enemy->GetDistance(x, y, z) > radius) continue;
            if (enemy->IsPolymorphed() || enemy->HasBreakableByDamageCrowdControlAura()) return false;
            if (dpsfsm::SkipEngine(bot->GetGUIDLow())
                || !AttackAction::ShouldControlThreat(ai, bot, enemy)) continue;
            if (AttackAction::WaitingForTankThreat(ai, bot, enemy)) return false;
            if (!reserveDamage) continue;
            float extraThreat = 0.0f;
            auto addDamage = [&](SpellEntry const* damageSpell, SpellEffectIndex effect, int ticks, bool periodic)
            {
                int32 const base = damageSpell->CalculateSimpleValue(effect)
                    + std::max(0, damageSpell->EffectDieSides[effect] - 1);
                uint32 const hit = bot->SpellDamageBonusDone(enemy, GetSpellSchoolMask(damageSpell), damageSpell,
                    effect, uint32(std::max(0, base)), periodic ? DOT : SPELL_DIRECT_DAMAGE);
                extraThreat += float(hit) * float(ticks) * sSpellMgr.GetSpellThreatMultiplier(damageSpell)
                    * bot->ApplyTotalThreatModifier(1.0f, GetSpellSchoolMask(damageSpell))
                    * bot->GetCritMultiplier(GetSpellSchoolMask(damageSpell), 0, damageSpell, false);
            };
            for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
            {
                SpellEffectIndex const effect = SpellEffectIndex(i);
                int const ticks = spell->EffectAmplitude[i]
                    ? std::max(1, GetSpellDuration(spell) / int32(spell->EffectAmplitude[i])) : 1;
                bool const periodic = spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_DAMAGE;
                if (spell->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE || periodic)
                    addDamage(spell, effect, periodic ? ticks : 1, periodic);
                // Blizzard's channel periodically triggers a separate damage spell.
                // Its parent has no damage effect, so budgeting only the parent is zero.
                if (spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_TRIGGER_SPELL)
                {
                    SpellEntry const* child = sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[i]);
                    if (!child) return false;
                    for (int j = 0; j < MAX_EFFECT_INDEX; ++j)
                        if (child->Effect[j] == SPELL_EFFECT_SCHOOL_DAMAGE)
                            addDamage(child, SpellEffectIndex(j), ticks, false);
                }
            }
            float const predicted = enemy->getThreatManager().getThreat(bot) + extraThreat;
            float const tank = ThreatValue::GetTankThreat(ai, enemy, AttackAction::UsesRankedTankCeiling(enemy, bot) ? 1u : 0u);
            if (tank > 0.0f && predicted >= tank * 0.8f) return false;
        }
        return true;
    }

    bool CuratorBurstHeld(BotMem*, Snapshot& s, char const* name)
    {
        return ai::bossburst::OffensiveCooldown(name)
            && ai::bossburst::ForEncounter(s.bot) == ai::bossburst::Decision::Hold;
    }

    bool CastChecked(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name, Unit* target, Unit* selfTarget = nullptr)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        if (CuratorBurstHeld(m, s, name))
        {
            uint32 const now = WorldTimer::getMSTime();
            if (!m->curatorBurstLogAt || WorldTimer::getMSTimeDiff(m->curatorBurstLogAt, now) >= 10000)
            {
                m->curatorBurstLogAt = now ? now : 1;
                sLog.outError("[KARA-BURST] bot=%s target=15691 spell=%s result=held reason=await-evocation", s.bot->GetName(), name);
            }
            return false;
        }
        uint32 id = SpellId(ai, s.bot, m, name);
        if (NoGcd(name))
        {
            if (!id || !s.bot->HasSpell(id))      // 不吃 GCD，但仍必须会这个技能
                return false;
        }
        else if (!Ready(s.bot, id))
            return false;

        time_t const now = time(nullptr);
        auto it = m->failUntil.find(id);
        if (it != m->failUntil.end() && now < it->second)
            return false;

        Unit* tgt = selfTarget ? selfTarget : (target ? target : s.target);
        SpellEntry const* info = sServerFacade.LookupSpellInfo(id);
        if (!info || !ai::bossburst::AllowCast(s.bot, info, nullptr, tgt)) return false;
        if (s.bot->getClass() == CLASS_MAGE
            && !MageAreaSafe(ai, s.bot, id, s.bot->GetPositionX(), s.bot->GetPositionY(), s.bot->GetPositionZ()))
            return false;

        // [2026-10-31 根因] `PlayerbotAI::CastSpellBody` 里有一段：
        //     if (!IsInFront(bot, faceTo, ...)) { SetFacingTo(bot, faceTo);
        //         if (!HasRealPlayerMaster()) failWithDelay = true; }
        //     if (failWithDelay) { ... return false; }
        //   ⇒ bot 没有真人主人时，**背对目标的第一次调用只转向、不施法、返回 false**。
        //   而我们把这次 false 当成"施法失败"，写 2 秒退避；几个候选一起被写退避 ⇒ 整轮空转
        //   （实测 1/3 轮次 victim 正常、不 casting、不移动，却 0 施法 0 伤害）。
        //   修法：在调 CastSpell 之前自己先转向，让 IsInFront 成立，一次调用就真施法。
        if (tgt && tgt != s.bot)
            ai::dpsfsm::FaceForCombat(s.bot, tgt);

        SpellCastResult res = SPELL_FAILED_DONT_REPORT;
        if (!ai->CanCastSpell(id, tgt, 0, false, nullptr, false, false, false, &res))
        {
            // [2026-10-30 修] 自身增益/自身姿态这类"该打自己"的法术，走 ai->CanCastSpell(对敌目标) 会被判死。
            //   实测两类结果码：
            //     ① TARGET_ENEMY(108)：燃烧 11129 / 冰冷血脉 12472 / 奥强 12042 / 闪现 12051 /
            //        剑刃乱舞 13877 / 冲动 13750 / 冷血 14177 / 元素掌握 16166 / 英雄 32182 / 唤水元素 31687…
            //        （CanCastSpell 见"正法术 + 敌对目标"直接拒 ⇒ 这些技能整场 0 次）；
            //     ② TARGET_FRIENDLY(110)：切割 6774 这类"效果正面但 IsPositiveSpell=false"的法术，
            //        对着自己放又被判"负法术 + 友方目标" ⇒ 盗贼切割整场 0 次。
            //   本质都是"这一手应该以自己为目标"，改用核心 Unit::CastSpell(self) 放（和奉献 CastSelfCentered 同一条路）。
            bool const selfFix = (res == SPELL_FAILED_TARGET_FRIENDLY)
                || (res == SPELL_FAILED_TARGET_ENEMY && tgt != s.bot);
            if (selfFix)
            {
                SpellCastResult const res2 = FsmCast(s.bot, __func__, s.bot, id, uint32(TRIGGERED_NONE));
                if (res2 == SPELL_CAST_OK)
                {
                    ++m->castCount;
                    m->lastOk[id] = now;
                    m->lastCastId = id;      // [2026-11-01] [DPSFSM-WARLOCK] 的 last=
                    m->castThisTick = true;
                    PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
                    return true;
                }
                res = res2;
            }
            // [2026-10-29 实测] 一律退 2 秒会把怒气/能量职业的 DPS 砍半：
            //   "蓝/怒/能量不够"是**等一下就够**，只退 0.4 秒；射程/视线/其它条件才退 2 秒。
            // Immunity is a live target state; retry next tick when it ends.
            if (res == SPELL_FAILED_IMMUNE)
            {
                m->failUntil.erase(id);
                return false;
            }
            bool const waitingResource = (res == SPELL_FAILED_NO_POWER
                || res == SPELL_FAILED_OUT_OF_RANGE || res == SPELL_FAILED_LINE_OF_SIGHT
                || res == SPELL_FAILED_NOT_READY);
            m->failUntil[id] = now + (waitingResource ? 1 : 2);
            return false;
        }
        // [2026-10-31 根因修复] `PlayerbotAI::CastSpellBody()` 对 bot 恒有：
        //     if (!IsInFront(...)) { SetFacingTo(...); if (!HasRealPlayerMaster()) failWithDelay = true; }
        //     if (failWithDelay) return false;      // ← 只转向、不施法
        //   而需要 FacingCasterFlags 的技能（寒冰箭/火球/暗影箭/奥术冲击…）都会撞上这个分支，
        //   于是"自身法术能放、对敌技能全灭"（实测约 1/3 轮次 0 伤害、casts 只有冰冷血脉+水元素）。
        //   ⇒ 对敌施法直接走核心 Unit::CastSpell，绕开这段 bot 专用逻辑。
        if (tgt && tgt != s.bot)
            ai::dpsfsm::FaceForCombat(s.bot, tgt);
        if (tgt && tgt != s.bot)
        {
            SpellEntry const* castEntry = sServerFacade.LookupSpellInfo(id);
            if (castEntry && (GetSpellCastTime(castEntry, s.bot) > 0 || IsChanneledSpell(castEntry)))
            {
                s.bot->GetMotionMaster()->Clear(false);
                s.bot->clearUnitState(UNIT_STAT_CHASE | UNIT_STAT_FOLLOW | UNIT_STAT_CHASE_MOVE | UNIT_STAT_FOLLOW_MOVE);
                ai->StopMoving();
                if (!s.bot->IsStandState()) s.bot->SetStandState(UNIT_STAND_STATE_STAND);
                if (s.bot->IsMoving() || ai->IsJumping() || s.bot->IsFalling()) return false;
            }
            SpellCastResult const r2 = FsmCast(s.bot, __func__, tgt, id, uint32(TRIGGERED_NONE));
            if (r2 != SPELL_CAST_OK)
            {
                m->failUntil[id] = now;      // 不退避，下一 tick 立刻重试
                return false;
            }
            // [2026-10-31] 核心施法要自己记账，否则 botCasts / top= 统计不到
            //   （之前出现 "dmg=20k 但 casts=0"，正是漏记）
            PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        }
        else if (!ai->CastSpell(id, tgt))
            return false;
        ++m->castCount;
        m->lastOk[id] = now;
        m->lastCastId = id;              // [2026-11-01] [DPSFSM-WARLOCK] 的 last=
        m->castThisTick = true;
        return true;
    }

    bool TryCast(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name, Unit* target)
    {
        return CastChecked(ai, m, s, name, target);
    }

    // 自身增益（圣印/守护/暗影形态/战斗怒吼…）必须打在自己身上：打敌人会被判为负面法术而失败
    bool TryCastSelf(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        return CastChecked(ai, m, s, name, nullptr, s.bot);
    }

    // [2026-10-31] **以自己宠物为目标**的施法（恶魔牺牲 18788 就是这样：目标必须是自己的恶魔，
    //   对着自己放会 BAD_TARGETS）。以前 Prereq 一律走 TryCastSelf ⇒ 牺牲暗的 18788 一次都没放出来。
    bool TryCastPet(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        Pet* pet = s.bot->GetPet();
        if (!pet || !pet->IsAlive())
            return false;
        return CastChecked(ai, m, s, name, pet, nullptr);
    }

    // ==========================================================================
    // [2026-10-31 站长口径] **宠物控制**：17 个专精共用的一份实现（水元素/地狱火/猎人宠物/
    //   暗影魔/树人…）。以前每处各自 `GetPet()` 判空、判活着，召唤失败又静默 ⇒
    //   实测冰法 `pet=0` 而日志里看不出是"施法被拒"还是"没学会这个技能"。
    //   统一成三个入口：PetPresent（在不在场）/ CommandPetAttack（该不该重新下令）/
    //   SummonPetIfNeeded（没有就召，失败留一条可区分的诊断）。
    // ==========================================================================

    // 宠物在场 = 有宠物 + 活着 + 和主人在同一张图（换图/副本传送后宠物会在别的地图，
    //   这种"影子宠物"绝不能再给它下令，否则指令跨图）。
    bool PetPresent(Snapshot& s)
    {
        if (!s.bot || !s.bot->IsInWorld())
            return false;
        Pet* pet = s.bot->GetPet();
        if (!pet || !pet->IsAlive() || !pet->IsInWorld())
            return false;
        // [2026-10-29 崩溃修] 不在世界里的对象调 GetMap() 会触发核心断言
        //   （CountHostilesNear 那条注释同一个坑），所以先过 IsInWorld 再比地图。
        return pet->GetMap() == s.bot->GetMap();
    }

    // [2026-10-31 站长口径] [DPSFSM-PET] 的 10 秒节流（CommandPetAttack 与猎人宠物生命周期守卫共用）：
    //   守卫在状态机**之前**跑，所以猎人的周期日志由守卫统一打（带 action 字段）；
    //   冰法的水元素没有守卫，仍然由 CommandPetAttack 自己打。
    //   共用同一个 s_petLogAt 时间戳 ⇒ 每只 bot 每 10 秒只有一行，不会两边各打一条。
    bool PetLogDue(uint32 guid)
    {
        std::lock_guard<std::mutex> lock(s_disabledMutex);
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        uint32& last = s_petLogAt[guid];
        if (!last || WorldTimer::getMSTimeDiff(last, safeNow) >= 10000)
        {
            last = safeNow;
            return true;
        }
        return false;
    }

    // [2026-10-31 修] 宠物命令状态 / AI 类型的可读名（只给 [DPSFSM-PET] 日志用）。
    //   排查结论：程序化建宠时 `UNIT_FLAG_PLAYER_CONTROLLED` 是在 `AIM_Initialize()` **之后**才设的，
    //   而 `FactorySelector::selectAI()` 用 `creature->IsPlayerControlled() && pet->isControlled()`
    //   才选 PetAI；否则走 `ai_registry.GetRegistryItem("GuardianAI")`
    //   （见 CreatureAISelector.cpp → FactorySelector::selectAI）。
    //   GuardianAI 只在"主人被谁打了"时 AttackStart（GuardianAI.cpp → GuardianAI::UpdateAI），
    //   没有任何"我没贴到目标就再追"的复检 ⇒ 宠物拿到 victim 之后停在原地不动（实测 dist 恒定 ~17）。
    char const* PetCommandName(Pet* pet)
    {
        CharmInfo* charmInfo = pet ? pet->GetCharmInfo() : nullptr;
        if (!charmInfo)
            return "-";
        switch (charmInfo->GetCommandState())
        {
            case COMMAND_STAY:   return "stay";
            case COMMAND_FOLLOW: return "follow";
            case COMMAND_ATTACK: return "attack";
            default:             return "?";
        }
    }

    char const* PetAiName(Pet* pet)
    {
        if (!pet || !pet->AI())
            return "-";
        if (dynamic_cast<PetAI*>(pet->AI()))
            return "PetAI";
        if (dynamic_cast<GuardianAI*>(pet->AI()))
            return "GuardianAI";
        return "other";
    }

    bool PetIsChasing(Pet* pet)
    {
        return pet && pet->GetMotionMaster() &&
            pet->GetMotionMaster()->GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE;
    }

    // [2026-10-31 修] **地形卡宠兜底**：`MovePoint(..., generatePath=false)` = 直线点移动（不寻路）。
    //   触发条件只有一种：宠物已经在咬这个目标，但**追击 spline 已经走完（Finalized）却仍够不着**
    //   且**连续 1.5 秒没动** —— 实测态是"dist 恒定 11.7、splineDone=1、moving=0"。
    //   原因（core 侧）：`ChaseMovementGenerator::HandleFinalizedMovement()` 把 spline 结束当成
    //   "到达目标"；随后 `m_reachable=false` 让 `HandleTargetedMovement()` 直接 return
    //   （TargetedMovementGenerator.cpp），不再重新寻路 ⇒ 宠物卡在半路再也不动。
    //   1.5 秒防抖是为了不误伤正常追击：两次寻路之间 spline 可能刚好结束一瞬，
    //   那种情况不该插直线（会抄近路穿地形）。
    void StraightApproachPet(Pet* pet, Unit* target, float meleeReach)
    {
        if (!pet || !target || !pet->GetMotionMaster())
            return;

        float dx = pet->GetPositionX() - target->GetPositionX();
        float dy = pet->GetPositionY() - target->GetPositionY();
        float len = std::sqrt(dx * dx + dy * dy);
        if (len < 0.01f)
        {
            dx = 0.0f; dy = 1.0f; len = 1.0f;
        }
        // 落点放在目标身边（近战距离内侧），别站进目标模型中心
        float const stop = std::max(0.5f, std::min(meleeReach * 0.5f, 2.0f));
        pet->GetMotionMaster()->MovePoint(0,
            target->GetPositionX() + dx / len * stop,
            target->GetPositionY() + dy / len * stop,
            target->GetPositionZ(), FORCED_MOVEMENT_NONE, false);
    }

    // 卡宠计时：movingOrPathing=true（还在走 / 追击 spline 没结束）就清零；
    //   否则连续 1.5s 才返回 true（= 真的卡住了，可以走直线兜底）。
    bool PetStuckLongEnough(uint32 guid, bool movingOrPathing)
    {
        std::lock_guard<std::mutex> lock(s_disabledMutex);
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        uint32& since = s_petStuckAt[guid];
        if (movingOrPathing)
        {
            since = 0;
            return false;
        }
        if (!since)
        {
            since = safeNow;
            return false;
        }
        return WorldTimer::getMSTimeDiff(since, safeNow) >= 1500;
    }

    void ResetPetStuck(uint32 guid)
    {
        std::lock_guard<std::mutex> lock(s_disabledMutex);
        s_petStuckAt[guid] = 0;
    }

    // 每 tick 的"宠物事务"：宠物没在咬当前目标（换目标 / 掉队 / 刚召出来）就重新下令。
    //   返回 true = 这一 tick 宠物事务已处理（已在打同一目标，或刚下完令）；
    //   没有宠物 / 没目标 / 宠物被禁止行动时返回 false（调用方照常放技能）。
    //   顺带每 10 秒打一条 [DPSFSM-PET]，用 WorldTimer 节流（和 [DPSFSM-HB] 的 hbLast 同一套写法，
    //   不要每 tick time(nullptr)）。
    //   [2026-10-31 站长口径] `allowLog=false` 由**猎人宠物守卫**传进来：守卫每 tick 都先跑，
    //   它自己要在同一 tick 结尾打一条带 action 的 [DPSFSM-PET]；如果这里也打，就成了
    //   "旧的先吃掉 10 秒窗口、守卫那行永远打不出来"（实测第一次跑就是这样）。
    bool CommandPetAttack(Snapshot& s, bool allowLog = true)
    {
        if (!s.bot || !s.bot->IsInWorld() || !PossibleAttackTargetsValue::AllowsTarget(s.target, s.bot))
            return false;

        Pet* pet = s.bot->GetPet();
        bool const present = PetPresent(s);

        if (allowLog && PetLogDue(s.bot->GetGUIDLow()))
        {
            Unit* petVictim = present ? pet->GetVictim() : nullptr;
            float petDist = -1.0f;
            bool chasing = false;
            if (present && s.target && s.target->IsInWorld() && s.target->GetMap() == pet->GetMap())
            {
                petDist = pet->GetDistance(s.target);
                chasing = PetIsChasing(pet);
            }
            sLog.outError("[DPSFSM-PET] %s pet=%s ai=%s victim=%s cmd=%s chasing=%d dist=%.1f tgt=%s",
                s.bot->GetName(), present ? "有" : "无", PetAiName(pet),
                petVictim ? petVictim->GetName() : "-", PetCommandName(pet), chasing ? 1 : 0, petDist,
                s.target ? s.target->GetName() : "-");
        }

        if (!present || !s.target)
            return false;
        if (!s.target->IsInWorld() || !s.target->IsAlive() || s.target->GetMap() != pet->GetMap())
            return false;

        // 本核心没有 `Unit::GetMeleeReach()`（grep 全仓库无此符号）；近战距离用
        //   `GetCombinedCombatReach(target, true)`（= 双方体积，和 CanReachWithMeleeAttack 同一口径）。
        //   法系宠物（水元素/小鬼）由 PetAI 的 m_meleeEnabled=false 标记，它们要保持距离，
        //   绝不能补 MoveChase（默认 dist=0 会把它拽进近战）⇒ 只有近战宠物才走补追那段。
        float const meleeReach = pet->GetCombinedCombatReach(s.target, true);
        bool const tooFar = pet->GetDistance(s.target) > meleeReach + 1.0f;
        bool const meleePet = pet->AI() ? pet->AI()->IsMeleeEnabled() : true;

        // 已经在咬这个目标：正常情况下无需下令，宠物事务算处理完。
        //   [2026-10-31 修] **但**"GetVictim()==target 却停在 17 码外"正是实测的故障态：
        //   追击一旦被打断（跟随/施法/选 AI 错误）就再也没人重发 ⇒ 整场 25 dps 平砍都没有。
        //   所以近战宠物在这个状态下也要补一次追击（每 tick 判一次，追上后就不再调用）。
        if (pet->GetVictim() == s.target)
        {
            if (tooFar && meleePet)
            {
                if (pet->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
                    return true;    // 下面那条"直线接近"正在走，别打断
                // 追击 spline 已经走完却仍够不着 = ChaseMovementGenerator 判过 i_targetReached /
                //   m_reachable=false，不会再重新寻路（实测宠物停在 11.7 码外不动，splineDone=1）。
                //   连续 1.5s 确认卡住后，改用**不寻路的直线点移动**（generatePath=false）送到目标身边。
                bool const splineDone = !pet->movespline || pet->movespline->Finalized();
                bool const stuck = PetStuckLongEnough(s.bot->GetGUIDLow(), pet->IsMoving() || !splineDone);
                if (stuck)
                    StraightApproachPet(pet, s.target, meleeReach);
                else if (pet->GetMotionMaster()->GetCurrentMovementGeneratorType() != CHASE_MOTION_TYPE)
                    pet->GetMotionMaster()->MoveChase(s.target);
            }
            else
                ResetPetStuck(s.bot->GetGUIDLow());   // 已经贴上目标 ⇒ 清掉卡宠计时
            return true;
        }

        ResetPetStuck(s.bot->GetGUIDLow());

        // 宠物被禁止行动（支配/惊吓/临时禁手）时下不了令，交回调用方，下一 tick 再试
        if (pet->HasActionsDisabled())
            return false;

        // [2026-10-31 站长口径] **走引擎同一条命令路径**：发 `CMSG_PET_ACTION`
        //   （`ACT_COMMAND | COMMAND_ATTACK`），由核心 `HandlePetAction` 去设命令状态、
        //   停掉旧追击、重新 AttackStart —— 这就是真玩家点"攻击"的流程，也是引擎自己用的那条
        //   （`AttackAction::PetAttack()` 里就是这么发；它是成员函数、依赖它自己的 bot/ai，
        //   所以这里照抄那 6 行，不硬调）。
        //   只有拿不到 WorldSession 时才回退到下面的手工路径。
        if (s.bot->GetSession())
        {
            const uint8 flag = ACT_COMMAND;
            const uint32 command = (uint32(flag) << 24) | COMMAND_ATTACK;
            WorldPacket petData(CMSG_PET_ACTION);
            petData << pet->GetObjectGuid();
            petData << command;
            petData << s.target->GetObjectGuid();
            s.bot->GetSession()->HandlePetAction(petData);
            ResetPetStuck(s.bot->GetGUIDLow());
            return true;
        }

        // ---- 回退：无会话时手工下同样的令（保留旧行为）----
        // [2026-10-31 修] 真玩家的宠物收到"攻击"命令时，`PetHandler.cpp → HandlePetActionHelper()`
        //   的 COMMAND_ATTACK 分支做的是：SetPetLastAttackCommandTime → AttackStop →
        //   MotionMaster()->Clear() → AI()->AttackStart(target)，并且**命令状态是 COMMAND_ATTACK**。
        //   我们以前只调 AttackStart，CharmInfo 默认 COMMAND_FOLLOW（Unit.cpp → CharmInfo::CharmInfo
        //   的 m_CommandState(COMMAND_FOLLOW)），PetAI 在不咬目标时按"跟随"处理，也不会重发追击。
        if (CharmInfo* charmInfo = pet->GetCharmInfo())
            charmInfo->SetCommandState(COMMAND_ATTACK);

        // 换目标 / 掉队：走 PetAI::AttackStart（它按宠物类型自己选近战还是远程，并开始追击）。
        //   裸 Unit::Attack 也可以，但会把"远程宠物该不该冲上去"这种判断留给调用方。
        if (pet->AI())
            pet->AI()->AttackStart(s.target);
        else
            pet->Attack(s.target, false);

        // AttackStart → UnitAI::HandleMovementOnAttackStart 只在"真的从没目标变成有目标"时发一次追击。
        //   刚下令这一 tick 不动直线兜底：先让它按寻路走（下一 tick GetVictim() 已经是这个目标，
        //   真被地形卡住会走上面那段 1.5s 防抖 + 直线接近）。
        ResetPetStuck(s.bot->GetGUIDLow());

        return true;
    }

    // 没有宠物就召一只（水元素/地狱火/暗影魔…）。返回 true = 本 tick 真的放了召唤（占掉 GCD）。
    //   失败时**只打一条**可区分原因的诊断（前缀 [DPSFSM-PET]）：
    //     not-learned  —— SpellId 取不到/没学会（天赋没点、技能名对不上）
    //     cast-failed  —— 学会了但施法被拒（带上引擎给的结果码，便于分射程/资源/姿态）
    //     no-pet       —— 施法成功但宠物没出来（core 侧把它实现成 guardian/临时召唤时要留意）
    //   每只 bot 每次重登只打一次（BotMem::petLogDone；bot 对象换了就重置）。
    // [2026-11-08] 恶魔牺牲的**实际光环**检测（早期版本，给 SummonPetIfNeeded 用）。
    //   18788 是施法，不是光环；核心 Warlock.cpp 按宠物 entry 挂 18789/18790/18791/18792/35701。
    //   完整版 WarlockSacrificeActive() 在后面，两者共用 DpsFsmPolicy.h 里的同一份 id 表。
    static bool WarlockSacrificeAuraActive(Player* bot)
    {
        if (!bot)
            return false;
        size_t count = 0;
        uint32 const* ids = ai::dpsfsm::policy::WarlockSacrificeBuffIds(count);
        for (size_t i = 0; i < count; ++i)
        {
            if (ids[i] && bot->HasAura(ids[i]))
                return true;
        }
        return false;
    }

    bool SummonPetIfNeeded(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* spellName)
    {
        if (m->petLogBot != s.bot)
        {
            m->petLogBot = s.bot;
            m->petLogDone = false;
        }

        if (PetPresent(s))
            return false;                    // 宠物已经在场，不用召

        // [2026-11-08 站长口径] **恶魔牺牲的 buff 还在时绝不补宠**。
        //   本服/TBC 语义：重新召唤任何一只恶魔都会**驱散 18788 的 Demonic Sacrifice 增益**
        //   （增益本来就是把那只宠物吃了换来的）⇒ Prep 一看到"宠物不在"就 Call/Summon，
        //   等于每 8 秒白扔一次爆发 buff（0/21/40 毁灭的核心增益之一）。
        //   这里放在**唯一召唤入口**：warlock 的 Prep / TickWarlockFsmCore / 猎人的 call-revive
        //   都走它，一处拦住就够（buff 不在时行为一个字节不变）。
        if (s.bot->getClass() == CLASS_WARLOCK
            && WarlockSacrificeAuraActive(s.bot))
        {
            if (!m->demoSacSummonLogAt)
            {
                m->demoSacSummonLogAt = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                sLog.outError("[DPSFSM-PET] %s 恶魔牺牲增益在身上 ⇒ 不补宠（补宠会驱散该增益）",
                    s.bot->GetName());
            }
            return false;
        }

        uint32 const id = SpellId(ai, s.bot, m, spellName, false);
        bool const learned = (id != 0);
        // 召唤技一律对自己放（对敌目标会被 CanCastSpell 判 TARGET_ENEMY）
        bool const cast = learned && TryCastSelf(ai, m, s, spellName);

        if (PetPresent(s))
            return cast;                     // 召出来了（或这一 tick 刚放出来）

        if (m->petLogDone)
            return cast;
        m->petLogDone = true;

        if (!learned)
        {
            sLog.outError("[DPSFSM-PET] %s 召唤失败 '%s' reason=not-learned（没学会这个技能：天赋没点或技能名对不上）",
                s.bot->GetName(), spellName);
            return cast;
        }
        if (!cast)
        {
            // 再问一次引擎要结果码：TryCastSelf 只回 true/false，日志里要能看出"被拒"的具体原因
            SpellCastResult res = SPELL_FAILED_DONT_REPORT;
            bool const canNow = ai->CanCastSpell(id, s.bot, 0, false, nullptr, false, false, false, &res);
            sLog.outError("[DPSFSM-PET] %s 召唤失败 '%s'(id=%u) reason=cast-failed res=%d ready=%d cancast=%d",
                s.bot->GetName(), spellName, id, int(res),
                s.bot->IsSpellReady(id) ? 1 : 0, canNow ? 1 : 0);
            return cast;
        }

        sLog.outError("[DPSFSM-PET] %s 召唤成功 '%s'(id=%u) 但宠物仍未出场 reason=no-pet（core 侧可能按 guardian/临时召唤实现）",
            s.bot->GetName(), spellName, id);
        return cast;
    }

    // ==========================================================================
    // [2026-10-31 站长口径] **猎人宠物生命周期守卫**（mend / revive / call / create）
    //   起因（站长指出这是猎人最关键的问题）：假人场景 `[DUMMY] ... pet=0`（宠物伤害 0）。
    //   兽王的杀戮命令（Kill Command 34026）**必须有宠物在场且在打**，兽王一半循环靠它；
    //   宠物不在 ⇒ 兽王 dps 直接掉一半。
    //
    //   根因：宠物从来没人管"在不在"—— summon/revive 全靠引擎的策略（call pet / revive pet /
    //   mend pet 触发器），而假人场景引擎让位（`SkipEngine` 为真）、bot 又被 TeleportTo 到 GM 岛，
    //   `character_pet.current` 槽的宠物根本不会自己跟过来 ⇒ 整场 pet=0。
    //   （排查证据见 dev/KNOWN_ISSUES 第 34 章：PlayerbotFactory::InitPet 只在 Randomize 里跑，
    //     假人场景走的是 ApplyDummySetup，不调 InitPet，也不用引擎的 hunter pet 策略。）
    //
    //   顺序（每 tick 最多做一件；真的放了技能就返回 true，别和状态机抢同一个 GCD）：
    //     ① 在场（活着 + 同图）且 hp < pet_mend_hp（默认 60%）→ mend pet
    //     ② 在场但**死了**（尸体还在世界里）→ revive pet；复活成功后下一 tick 走 ③ 补召
    //     ③ 完全没有宠物 → call pet（把 current 槽的宠物拉回主人身边）
    //        call 之后**仍然没有**（= 没有可召唤的宠物）→ 假人场景 + hunter_pet_autocreate 才现场建一只
    //     ④ 有宠物 → 每 tick CommandPetAttack（换目标/掉队就重新下令）
    //
    //   阈值全部走 TP()：pet_mend_hp / hunter_pet_autocreate / hunter_pet_entry。
    //   **生产安全**：自动创建只在假人场景（SkipEngine）生效——真人 bot 建宠会往 character_pet
    //   写行、污染数据库，非假人场景直接跳过并打 skip-create(non-scenario)。
    // ==========================================================================

    // 假人场景专用：宠物"天生没有"时现场建一只。
    //   调用顺序照抄 `PlayerbotFactory::InitPet()`（那是本核心唯一被验证过的建宠路径），
    //   区别只在 entry 由 `hunter_pet_entry` 指定（默认掠食者 Rip-Blade Ravager 22123）。
    //   ⚠️ 本核心**没有** `Player::CreatePet` 这个 API（grep 全仓库无此符号），只有 `Pet::Create`，
    //      签名 `bool Pet::Create(uint32 guidlow, CreatureCreatePos&, CreatureInfo const*, uint32 pet_number)`；
    //      TBC 构建里 `MANGOSBOT_TWO` 未定义 ⇒ `CreatureCreatePos` 用 5 参构造（无 phase 形参）。
    Pet* CreateScenarioHunterPet(Player* bot, uint32 entry)
    {
        if (!bot || !bot->IsInWorld() || bot->getClass() != CLASS_HUNTER)
            return nullptr;
        Map* const map = bot->GetMap();
        if (!map)
            return nullptr;

        CreatureInfo const* co = sCreatureStorage.LookupEntry<CreatureInfo>(entry);
        if (!co)
        {
            sLog.outError("[DPSFSM-PET] %s 创建宠物失败 entry=%u reason=no-template（creature_template 里没有这一条）",
                bot->GetName(), entry);
            return nullptr;
        }

        CreatureCreatePos pos(map, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
            bot->GetOrientation());
        uint32 const guid = map->GenerateLocalLowGuid(HIGHGUID_PET);
        uint32 const petNumber = sObjectMgr.GeneratePetNumber();

        Pet* pet = new Pet(HUNTER_PET);
        if (!pet->Create(guid, pos, co, petNumber))
        {
            delete pet;
            sLog.outError("[DPSFSM-PET] %s 创建宠物失败 entry=%u reason=create-failed", bot->GetName(), entry);
            return nullptr;
        }

        pet->SetOwnerGuid(bot->GetObjectGuid());
        pet->SetGuidValue(UNIT_FIELD_CREATEDBY, bot->GetObjectGuid());
        pet->setFaction(bot->GetFaction());
        pet->SetLevel(bot->GetLevel());
        pet->InitStatsForLevel(bot->GetLevel());
#ifndef MANGOSBOT_TWO
        pet->SetLoyaltyLevel(BEST_FRIEND);
#endif
        pet->SetPower(POWER_HAPPINESS, HAPPINESS_LEVEL_SIZE * 2);
        pet->GetCharmInfo()->SetPetNumber(pet->GetObjectGuid().GetEntry(), true);
        // [2026-10-31 根因修] `UNIT_FLAG_PLAYER_CONTROLLED` 必须在 `AIM_Initialize()` **之前**设：
        //   `CreatureAISelector.cpp → FactorySelector::selectAI()` 正是用
        //   `creature->IsPlayerControlled() && pet->isControlled()` 选 PetAI，否则落到 GuardianAI。
        //   核心自己的两条建宠路径（Pet.cpp → Pet::LoadPetFromDB / CreateBaseAtCreature）也都是
        //   先设这个 flag、后 AIM_Initialize；我们以前写在 Add/AIM_Initialize 之后 ⇒ 拿到 GuardianAI
        //   （GuardianAI.cpp → GuardianAI::UpdateAI 只在"主人被谁打了"时 AttackStart，没有追击复检）。
        pet->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_PLAYER_CONTROLLED);
        pet->GetMap()->Add((Creature*)pet);
        pet->AIM_Initialize();
        // 反应状态保持 REACT_DEFENSIVE（不主动开视野里的怪/不算乱拉怪）；
        // "咬哪一只"由每 tick 的 CommandPetAttack 用 COMMAND_ATTACK 显式指定。
        pet->AI()->SetReactState(REACT_DEFENSIVE);
        // InitPetCreateSpells 会按 DBC 的 CreatureSpellData（22123 → 11568）学家族技能：
        //   角刺 Gore（还有低吼/撕咬），这也是"掠食者"作为目标宠物的理由。
        pet->InitPetCreateSpells();

        // [2026-10-31 站长口径] **学了 ≠ 会放**：InitPetCreateSpells 内部把动作条清零（ACT_DISABLED），
        //   而 PetAI 的自动施法循环读的是动作条 ⇒ 技能永远不会自动释放，宠物只剩平砍。
        //   这里把"可自动施法的非被动家族技能"逐个打开（与 PlayerbotFactory::InitPet 同一份修法）。
        if (PetCreateSpellEntry const* createSpells = sObjectMgr.GetPetCreateSpellEntry(pet->GetEntry()))
        {
            for (uint8 ci = 0; ci < 4; ++ci)
            {
                if (!createSpells->spellid[ci])
                    break;
                SpellEntry const* learnSpell = sSpellTemplate.LookupEntry<SpellEntry>(createSpells->spellid[ci]);
                if (!learnSpell)
                    continue;
                uint32 const petSpellId = (learnSpell->Effect[0] == SPELL_EFFECT_LEARN_SPELL
                        || learnSpell->Effect[0] == SPELL_EFFECT_LEARN_PET_SPELL)
                    ? learnSpell->EffectTriggerSpell[0] : learnSpell->Id;
                if (petSpellId && pet->HasSpell(petSpellId) && !IsPassiveSpell(petSpellId))
                {
                    pet->ToggleAutocast(petSpellId, true);
                    sLog.outError("[DPSFSM-PET] %s 开启宠物自动施法 spell=%u entry=%u",
                        bot->GetName(), petSpellId, pet->GetEntry());
                }
            }
        }
        pet->LearnPetPassives();
        pet->CastPetAuras(true);
        pet->CastOwnerTalentAuras();
        pet->UpdateAllStats();
        pet->SetHealth(pet->GetMaxHealth());
        // （UNIT_FLAG_PLAYER_CONTROLLED 已在 AIM_Initialize 之前设好，见上面"根因修"注释）
        bot->SetPet(pet);
        bot->SetPetGuid(pet->GetObjectGuid());
#ifdef MANGOSBOT_TWO
        pet->SetUInt32Value(UNIT_CREATED_BY_SPELL, 13481);   // Tame Beast（WotLK 分支才需要）
#endif
        pet->SavePetToDB(PET_SAVE_AS_CURRENT, bot);
        bot->PetSpellInitialize();

        sLog.outError("[DPSFSM-PET] %s 创建宠物 entry=%u ai=%s react=%d",
            bot->GetName(), entry, PetAiName(pet), int(pet->AI() ? pet->AI()->GetReactState() : -1));
        return pet;
    }

    // 返回 true = 本 tick 宠物守卫**放了技能**（占了 GCD，调用方应当立刻返回 Acted）。
    bool HunterPetGuard(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!ai || !m || !s.bot || !s.bot->IsInWorld() || s.bot->getClass() != CLASS_HUNTER)
            return false;

        Pet* const raw = s.bot->GetPet();
        bool const present = PetPresent(s);
        // "死了但尸体还在世界里"：核心的 Pet::Die 会保留尸体到 IsCorpseExpired，期间 GetPet() 仍返回它
        bool const dead = raw && !raw->IsAlive() && raw->IsInWorld();

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        char const* action = "none";
        bool acted = false;

        if (present)
        {
            // ① 血量低于阈值就喂血（Mend Pet 是引导技：正在读条/引导时不要插，否则白断一次输出）
            float const mendHp = float(TP(m, "pet_mend_hp", 60.0));
            if (raw->GetHealthPercent() < mendHp && !s.casting
                && (!m->petMendAt || WorldTimer::getMSTimeDiff(m->petMendAt, safeNow) >= 5000))
            {
                m->petMendAt = safeNow;
                if (TryCastPet(ai, m, s, "mend pet"))
                {
                    action = "mend";
                    acted = true;
                }
            }
            // ④ 有宠物：每 tick 确保它在咬当前目标（内部已判"同一目标"就直接返回，不会重复下令）
            CommandPetAttack(s, false);
        }
        else if (dead)
        {
            // ② 宠物尸体还在：复活（Revive Pet 982 = SPELL_EFFECT_SUMMON_DEAD_PET，
            //   effect 内部自己 `GetPet()` 找尸体，所以对**自己**施法即可）
            if (!m->petReviveAt || WorldTimer::getMSTimeDiff(m->petReviveAt, safeNow) >= 5000)
            {
                m->petReviveAt = safeNow;
                if (TryCastSelf(ai, m, s, "revive pet"))
                {
                    action = "revive";
                    acted = true;
                }
            }
        }
        else
        {
            // ③ 完全没有宠物：先 Call Pet（883 = SPELL_EFFECT_SUMMON_PET；核心按
            //   `Pet::LoadPetFromDB(owner, ..., current=false)` 拉 character_pet 的 current 槽。
            //   注意：**没有 current 行时施法本身仍会"成功"**（EffectSummonPet 里 delete 掉新 pet），
            //   所以成败只能看"放完之后宠物到底有没有出来"，不能看施法返回值。）
            bool callTried = false;
            if (!m->petCallAt || WorldTimer::getMSTimeDiff(m->petCallAt, safeNow) >= 10000)
            {
                m->petCallAt = safeNow;
                callTried = true;
                TryCastSelf(ai, m, s, "call pet");
                if (PetPresent(s))
                {
                    action = "call";
                    CommandPetAttack(s, false);
                }
            }

            if (!PetPresent(s) && callTried)
            {
                if (TP(m, "hunter_pet_autocreate", 1.0) < 1.0)
                {
                    // 关掉自动创建：什么都不做（日志行里 action=none 已经能看出"没有可召唤的宠物"）
                }
                else if (!ai::dpsfsm::SkipEngine(s.bot->GetGUIDLow()))
                {
                    // 非假人场景：绝不建（会往 character_pet 写行、污染数据库）
                    if (!m->petCreateSkipLogged)
                    {
                        m->petCreateSkipLogged = true;
                        sLog.outError("[DPSFSM-PET] %s skip-create(non-scenario)", s.bot->GetName());
                    }
                }
                else
                {
                    uint32 const entry = uint32(TP(m, "hunter_pet_entry", 22123.0) + 0.5);
                    if (CreateScenarioHunterPet(s.bot, entry))
                    {
                        action = "create";
                        acted = true;
                        CommandPetAttack(s, false);    // 刚建好就立刻下令咬当前目标
                    }
                }
            }
        }

        // 诊断：每 10 秒一行，字段 = pet=<有/无> alive=<0/1> hp=<%> action=<mend/revive/call/create/none>
        //   （外加原来的 victim/dist/tgt，保持既有日志解析脚本可用）
        //   [2026-10-31 修] 追加 ai= / cmd= / chasing=：宠物"没贴上"时要能一眼看出
        //   到底是 AI 选错（GuardianAI）、命令状态还是 follow、还是追击没发出去。
        if (PetLogDue(s.bot->GetGUIDLow()))
        {
            Pet* const pet = s.bot->GetPet();
            bool const nowPresent = PetPresent(s);
            Unit* petVictim = (nowPresent && pet) ? pet->GetVictim() : nullptr;
            float petDist = -1.0f;
            bool chasing = false;
            if (nowPresent && pet && s.target && s.target->IsInWorld() && s.target->GetMap() == pet->GetMap())
            {
                petDist = pet->GetDistance(s.target);
                chasing = PetIsChasing(pet);
            }
            sLog.outError("[DPSFSM-PET] %s pet=%s ai=%s alive=%d hp=%.0f action=%s victim=%s cmd=%s chasing=%d dist=%.1f tgt=%s",
                s.bot->GetName(), nowPresent ? "有" : "无", nowPresent ? PetAiName(pet) : "-",
                (pet && pet->IsAlive()) ? 1 : 0,
                pet ? pet->GetHealthPercent() : -1.0f,
                action, petVictim ? petVictim->GetName() : "-", PetCommandName(pet), chasing ? 1 : 0, petDist,
                s.target ? s.target->GetName() : "-");

            // [2026-10-31 诊断] 只在"够不着"时打：宠物在追却贴不上，要能看出卡在哪一层
            //   （spline 是否已经走完、是否被施法/定身打断、是否还有 CHASE_MOVE）。
            if (nowPresent && pet && s.target
                && pet->GetDistance(s.target) > pet->GetCombinedCombatReach(s.target, true) + 1.0f)
            {
                sLog.outError("[DPSFSM-PETDBG] %s pos=(%.1f,%.1f,%.1f) tpos=(%.1f,%.1f,%.1f) moving=%d splineDone=%d "
                    "casting=%d immobilized=%d rooted=%d st=%d%d%d%d speedRate=%.2f",
                    s.bot->GetName(),
                    pet->GetPositionX(), pet->GetPositionY(), pet->GetPositionZ(),
                    s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ(),
                    pet->IsMoving() ? 1 : 0,
                    (pet->movespline && pet->movespline->Finalized()) ? 1 : 0,
                    pet->IsNonMeleeSpellCasted(false, false, true, true) ? 1 : 0,
                    pet->IsImmobilizedState() ? 1 : 0,
                    pet->IsRooted() ? 1 : 0,
                    pet->hasUnitState(UNIT_STAT_NOT_MOVE) ? 1 : 0,
                    pet->hasUnitState(UNIT_STAT_CHASE) ? 1 : 0,
                    pet->hasUnitState(UNIT_STAT_CHASE_MOVE) ? 1 : 0,
                    pet->hasUnitState(UNIT_STAT_MELEE_ATTACKING) ? 1 : 0,
                    pet->GetSpeedRate(MOVE_RUN));
            }
        }
        return acted;
    }

    // [2026-10-30 修] 地面目标技（暴风雪/烈焰风暴/飓风/箭雨/火雨）原来**不做任何校验**就直接
    //   交给 `PlayerbotAI::CastSpell(id, x, y, z)`：那一层只看"能不能排队"，里面 `Spell::SpellStart`
    //   的 CheckCast 失败时是**静默**的（不返回错误码）⇒ 状态机以为放出去了，整条优先级表
    //   就卡死在这一个技能上，后面的兜底技能永远轮不到。
    //   实测（5 个假人一堆）：平衡德进 Aoe 后 40 秒 **0 伤害**（全是"飓风"的幽灵施法：
    //   FSM 记账 46 次、真实施法 1 次），把 balance:aoe_pack 调高绕开 Aoe 分支立刻回到 1040 dps；
    //   兽王猎同理（Aoe 里箭雨幽灵化 ⇒ 0~216 dps，绕开 Aoe 反而 471）。
    //   现在先跑一次完整的 CanCastSpell（射程/视线/资源/站姿/地形都算上，还带回结果码），
    //   失败就按资源类/其它类退避，并且**返回 false 让表里的下一个技能兜底**。
    bool TryCastAt(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name, float x, float y, float z)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        uint32 id = SpellId(ai, s.bot, m, name);
        if (!MageAreaSafe(ai, s.bot, id, x, y, z)) return false;
        if (!Ready(s.bot, id))
            return false;

        time_t const now = time(nullptr);
        auto it = m->failUntil.find(id);
        if (it != m->failUntil.end() && now < it->second)
            return false;

        SpellCastResult res = SPELL_FAILED_DONT_REPORT;
        if (!ai->CanCastSpell(id, x, y, z, 0, true, nullptr, false, false, false, &res))
        {
            bool const waitingResource = (res == SPELL_FAILED_NO_POWER
                || res == SPELL_FAILED_OUT_OF_RANGE || res == SPELL_FAILED_LINE_OF_SIGHT
                || res == SPELL_FAILED_NOT_READY);
            m->failUntil[id] = now + (waitingResource ? 1 : 2);
            return false;
        }
        if (!ai->CastSpell(id, x, y, z))
            return false;
        ++m->castCount;
        m->lastOk[id] = now;
        m->castThisTick = true;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        return true;
    }

    // [2026-10-31 站长口径] **按指定 id 对地面/位置施法**：TryCastAt 只吃名字（一律顶到最高 rank），
    //   而冰法 Aoe 要按 `aoe_slow_rank` 放**低 rank 暴风雪**（1 级一样减速、蓝耗低得多）。
    //   实现照抄 TryCastAt：Ready → failUntil 退避 → CanCastSpell 带结果码 → 核心位置施法 → 记账，
    //   失败同样按资源类/其它类退避，并返回 false 让调用方回落到下一个技能。
    bool CastIdAt(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 spellId, float x, float y, float z)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        if (!MageAreaSafe(ai, s.bot, spellId, x, y, z)) return false;
        if (!Ready(s.bot, spellId))
            return false;

        time_t const now = time(nullptr);
        auto it = m->failUntil.find(spellId);
        if (it != m->failUntil.end() && now < it->second)
            return false;

        SpellCastResult res = SPELL_FAILED_DONT_REPORT;
        if (!ai->CanCastSpell(spellId, x, y, z, 0, true, nullptr, false, false, false, &res))
        {
            bool const waitingResource = (res == SPELL_FAILED_NO_POWER
                || res == SPELL_FAILED_OUT_OF_RANGE || res == SPELL_FAILED_LINE_OF_SIGHT
                || res == SPELL_FAILED_NOT_READY);
            m->failUntil[spellId] = now + (waitingResource ? 1 : 2);
            return false;
        }
        if (!ai->CastSpell(spellId, x, y, z))
            return false;
        ++m->castCount;
        m->lastOk[spellId] = now;
        m->castThisTick = true;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), spellId);
        return true;
    }

    // =====================================================================================
    // [2026-10-29 站长口径] **放什么技能、buff 什么时候续，都由"状态 → 优先级表"决定**，
    //   不再用 if/else 把每个技能的优先级硬编码在处理器里。
    //   一条 Entry 描述一件事：
    //     name           技能名（走 SpellId 自动升级 rank）
    //     target         施法目标（nullptr=当前目标；s.bot=自身；其它=指定单位）
    //     requireAura    必须先有这个 aura（例如节能施法才丢火球）
    //     minAuraRemain  续 buff 用：自身该 aura 剩余 < 这个毫秒数就续（<=0 表示"没有就补"）
    //     auraOn         检查哪个 aura 的剩余（默认用 name）
    //     minCombo       至少几个连击点
    //     minEnergy      至少多少能量
    //   表内按优先级从上往下试，第一条满足条件的就执行。
    // =====================================================================================
    struct Entry
    {
        char const* name = nullptr;
        Unit* target = nullptr;
        char const* requireAura = nullptr;
        int minAuraRemain = 0;
        char const* auraOn = nullptr;
        int minCombo = 0;
        int minEnergy = 0;
    };

    bool TryEntry(PlayerbotAI* ai, BotMem* m, Snapshot& s, Entry const& e)
    {
        if (!e.name)
            return false;
        if (e.requireAura && AuraStacks(ai, s.bot, m, e.requireAura, s.bot) == 0)
            return false;
        if (e.minCombo > 0 && s.combo < e.minCombo)
            return false;
        if (e.minEnergy > 0 && s.energy < e.minEnergy)
            return false;
        if (e.minAuraRemain > 0)
        {
            int const remain = AuraRemain(ai, m, s, e.auraOn ? e.auraOn : e.name);
            if (remain >= e.minAuraRemain)     // 还够久，不用续
                return false;
        }
        Unit* tgt = e.target ? e.target : s.target;
        return CastChecked(ai, m, s, e.name, tgt);
    }

    bool TryTable(PlayerbotAI* ai, BotMem* m, Snapshot& s, std::initializer_list<Entry> const& table)
    {
        for (Entry const& e : table)
            if (TryEntry(ai, m, s, e))
                return true;
        return false;
    }

    bool CastFirst(PlayerbotAI* ai, BotMem* m, Snapshot& s, std::initializer_list<char const*> names, Unit* target = nullptr)
    {
        for (char const* n : names)
            if (TryCast(ai, m, s, n, target))
                return true;
        return false;
    }

    // 饰品：复用现成的 "use trinket" 动作（UseTrinketAction 自己会挑已装备、可用的使用型饰品）
    bool UseTrinket(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        time_t const now = time(nullptr);
        if (m->lastTrinketTry && now - m->lastTrinketTry < 30)
            return false;
        m->lastTrinketTry = now;
        if (!ai->DoSpecificAction("use trinket"))
            return false;
        sLog.outError("[DPSFSM] %s %s 开饰品（hp=%.0f%% res=%.0f%% tgt=%.0f%%）",
            s.bot->GetName(), ai::dpsfsm::SpecName(m->spec), s.selfHp, s.power, s.targetHp);
        return true;
    }

    // 法力药水（实现见下方 UseManaPotion）：法师的 Recover 也要用，先声明。
    //   `pctOverride` >= 0 = 按**这个蓝量百分比**喝（猫德 `mana_potion_pct` 用），
    //   不传 = 沿用旧口径（按 `potion_mana_deficit` 的蓝缺口）。
    bool UseManaPotion(BotMem* m, Snapshot& s, double pctOverride = -1.0);

    // ============================ 法师 ============================
    bool TickMage(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target)
        {
            LogTransition(ai, m, s, State::Idle);
            return true;
        }
        if (s.casting)
            return true;   // 读条/引导中，任何技能都不插

        bool const fire = (m->spec == Spec::Fire);
        bool const frost = (m->spec == Spec::Frost);

        char const* filler = fire ? "fireball" : (frost ? "frostbolt" : "arcane blast");
        float const castRange = 30.0f;
        bool const inRange = s.dist <= castRange;

        s.gcd = GcdActive(s.bot, SpellId(ai, s.bot, m, filler));

        // 节能施法：优先级表——有 clearcasting 状态时，最贵的读条法术排到最前
        if (!s.casting && TryTable(ai, m, s, {
                { "fireball",   nullptr, "clearcasting" },
                { "frostbolt",  nullptr, "clearcasting" },
                { "arcane blast", nullptr, "clearcasting" } }))
            return true;

        State st = m->state;
        if (st == State::Idle)
            st = State::Burn;

        // ---- 转移：资�?�?群架 �?斩杀/爆发 �?射程 ----
        float const lowMana = fire ? 10.0f : (frost ? 8.0f : 6.0f);
        if (s.power < lowMana)
            st = State::Recover;
        else if (st == State::Recover && s.power > lowMana + 20.0f)
            st = State::Burn;

        if (st != State::Recover && AoeCount30(s, m) >= AoEPack(m))
            st = State::Aoe;
        else if (st == State::Aoe)
            st = State::Burn;

        bool const burstWindow = (s.targetHp <= BurstHp(m));
        if (st == State::Burn && burstWindow && s.dist <= castRange)
            st = State::Burst;
        else if (st == State::Burst && !burstWindow)
            st = State::Burn;

        if (st != State::Recover && st != State::Aoe && !inRange)
            st = State::Approach;
        else if (st == State::Approach && inRange)
            st = State::Burn;

        // ---- 动作：本 GCD 一�?----
        switch (st)
        {
            case State::Recover:
                // 唤醒（8 分钟一次）优先，其次法力药水，最后才是魔杖

                if (!TryCastSelf(ai, m, s, "evocation"))
                {
                    if (UseManaPotion(m, s)) break;
                    CastFirst(ai, m, s, { "shoot" });
                }
                break;

            case State::Aoe:
                if (s.dist <= 10.0f && CastFirst(ai, m, s, { "blast wave" })) break;
                if (s.dist <= 10.0f && TryCast(ai, m, s, "arcane explosion", nullptr)) break;
                if (fire)
                {
                    if (TryCastAt(ai, m, s, "flamestrike", s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ())) break;
                }
                else if (frost)
                {
                    if (TryCastAt(ai, m, s, "blizzard", s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ())) break;
                }
                CastFirst(ai, m, s, { filler });
                break;

            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                if (fire)
                {
                    // 燃烧 �?奥强? 无；火法：饰品位已用，燃�?�?气定炎爆
                    if (CastFirst(ai, m, s, { "combustion" })) break;
                    if (CastFirst(ai, m, s, { "presence of mind" })) break;
                    if (CastFirst(ai, m, s, { "pyroblast" })) break;
                    if (CastFirst(ai, m, s, { "fire blast" })) break;
                }
                else if (frost)
                {
                    if (CastFirst(ai, m, s, { "icy veins" })) break;
                    if (CastFirst(ai, m, s, { "cold snap" })) break;
                    if (CastFirst(ai, m, s, { "ice lance" })) break;
                }
                else
                {
                    if (CastFirst(ai, m, s, { "arcane power" })) break;
                    if (CastFirst(ai, m, s, { "arcane barrage" })) break;
                }
                CastFirst(ai, m, s, { filler });
                break;

            case State::Approach:
                if (s.moving && CastFirst(ai, m, s, { fire ? "fire blast" : (frost ? "ice lance" : "arcane barrage") }))
                    break;
                break;

            case State::Instant:
            case State::Burn:
            default:
            {
                st = State::Burn;
                if (s.moving)
                {
                    // 移动中只能用瞬发：火�?冰枪/弹幕
                    if (CastFirst(ai, m, s, { fire ? "fire blast" : (frost ? "ice lance" : "arcane barrage") }))
                        break;
                }

                if (fire)
                {
                    // [2026-10-29] 大招/饰品原来只在"斩杀 Burst"里放 ⇒ 打木桩（满血）永远不用。
                    //   燃烧/冰冷血脉/奥强这类"CD 好了就该放"，放进常规循环。
                    if (UseTrinket(ai, m, s)) break;
                    if (CastFirst(ai, m, s, { "combustion" })) break;
                    // 强化灼烧：目标身上叠层 <5 就补灼烧；没这天赋（从没见过该 debuff）就跳过。

                    // 叠层 debuff 与灼烧本体不是同一个 id（强化灼烧挂的是"火焰易伤"），两个名字都查。

                    int const scorchStacks = std::max(
                        AuraStacks(ai, s.bot, m, "scorch", s.target),
                        AuraStacks(ai, s.bot, m, "fire vulnerability", s.target));
                    if (scorchStacks > 0)
                        m->flags.insert("scorch seen");
                    int const scorchFull = int(TP(m, "scorch_stacks", 5.0));
                    if (scorchStacks < scorchFull && m->flags.count("scorch seen")
                        && TryCast(ai, m, s, "scorch", nullptr))
                        break;
                    // 火焰冲击 8 秒 CD、瞬发：不占读条，CD 好了就该打（原来只在移动/斩杀才放）
                    if (CastFirst(ai, m, s, { "fire blast" })) break;
                }
                else if (frost)
                {
                    if (UseTrinket(ai, m, s)) break;
                    if (CastFirst(ai, m, s, { "icy veins" })) break;
                    // 水元素：没宠物又学会就叫一只（一次性开销，别�?tick 试）
                    if (!s.bot->GetPet() && CastFirst(ai, m, s, { "summon water elemental" })) break;
                }
                else
                {
                    if (UseTrinket(ai, m, s)) break;
                    if (CastFirst(ai, m, s, { "arcane power" })) break;
                    // 奥：奥术冲击叠到 3 层就放奥术飞弹泄掉
                    // [2026-10-30 修] 叠层 debuff 是**独立 id 36032**，不在 30451 的 spell_chain 里；
                    //   原来按 "arcane blast" 查 aura 永远是 0 ⇒ 奥术飞弹整场 0 次。
                    int const blastStacks = int(s.bot->GetAuraCount(36032));
                    // 蓝够就继续奥冲（叠层既加伤害也加耗蓝）；蓝紧了再用飞弹把叠层泄掉、稳住续航
                    if (blastStacks >= 3 && s.power < 45.0f && CastFirst(ai, m, s, { "arcane missiles" })) break;
                    // [2026-10-31 修正] TBC 2.4.3 **没有奥术弹幕**（Arcane Barrage 是 WLK 的）。
                    //   原来这里挂着它：SpellId 取不到 → 每 tick 白试一次，日志更会误导读技能表的人。
                }

                CastFirst(ai, m, s, { filler });
                break;
            }
        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // 天赋技能判定：这些名字只有点了对应天赋才学得会 ⇒ 用它定专精
    struct TalentSpecName { char const* name; Spec spec; };

    Spec DetectSpecByTalentsImpl(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot)
            return Spec::Unknown;

        static TalentSpecName const mage[] = {
            { "combustion", Spec::Fire }, { "cold snap", Spec::Frost }, { "presence of mind", Spec::Arcane } };
        static TalentSpecName const warrior[] = {
            { "bloodthirst", Spec::Fury }, { "mortal strike", Spec::Arms }, { "shield slam", Spec::Protection } };
        static TalentSpecName const rogue[] = {
            { "mutilate", Spec::Assassination }, { "blade flurry", Spec::Combat }, { "preparation", Spec::Subtlety } };
        static TalentSpecName const hunter[] = {
            { "bestial wrath", Spec::BeastMastery }, { "aimed shot", Spec::Marksmanship }, { "wyvern sting", Spec::Survival } };
        static TalentSpecName const warlock[] = {
            { "unstable affliction", Spec::Affliction }, { "soul link", Spec::Demonology }, { "shadowfury", Spec::Destruction } };
        static TalentSpecName const shaman[] = {
            { "stormstrike", Spec::Enhancement }, { "elemental mastery", Spec::Elemental }, { "earth shield", Spec::Restoration } };
        static TalentSpecName const druid[] = {
            { "mangle (cat)", Spec::Feral }, { "force of nature", Spec::Balance }, { "tree of life", Spec::Restoration } };
        static TalentSpecName const paladin[] = {
            { "crusader strike", Spec::Retribution }, { "holy shield", Spec::Protection }, { "holy shock", Spec::Holy } };
        static TalentSpecName const priest[] = {
            { "shadowform", Spec::Shadow }, { "pain suppression", Spec::Discipline }, { "circle of healing", Spec::Holy } };

        TalentSpecName const* table = nullptr;
        switch (bot->getClass())
        {
            case CLASS_MAGE:    table = mage;    break;
            case CLASS_WARRIOR: table = warrior; break;
            case CLASS_ROGUE:   table = rogue;   break;
            case CLASS_HUNTER:  table = hunter;  break;
            case CLASS_WARLOCK: table = warlock; break;
            case CLASS_SHAMAN:  table = shaman;  break;
            case CLASS_DRUID:   table = druid;   break;
            case CLASS_PALADIN: table = paladin; break;
            case CLASS_PRIEST:  table = priest;  break;
            default: return Spec::Unknown;
        }

        for (int i = 0; i < 3; ++i)
            if (SpellId(ai, bot, m, table[i].name, false))
                return table[i].spec;

        return Spec::Unknown;
    }

    // [2026-10-29 站长口径] 法力职业的**法力药水**：在背包里找"使用后回蓝"的消耗品，
    //   蓝低于阈值就喝（核心的 CastItemUseSpell 会正常消耗物品并应用效果）。
    //   注意：不用 ai->DoSpecificAction("mana potion")，那个动作的 isUseful 依赖 AI 自己的战斗状态，
    //   假人场景里会被判成"不 useful"，实测一次都没喝到。
    bool UseManaPotion(BotMem* m, Snapshot& s, double pctOverride)
    {
        // [2026-10-31 站长口径] 改成按**蓝缺口**判断：缺得超过 `potion_mana_deficit`（默认 3000）就喝。
        //   比按百分比准——不同职业/装备的蓝上限差很多，35% 对 8000 蓝的号是缺 5200、对 14000 蓝的号是缺 9100。
        //   `potion_mana` 保留为兜底（没有蓝上限信息时按百分比）。
        // [2026-11-01 站长口径] B. 猫德：`mana_potion_pct`(默认 40%) 这道新阈值经 `pctOverride` 传进来，
        //   走**同一段扫包/施放代码**，只换判据（不再看 3000 点的蓝缺口）。
        uint32 const maxMana = s.bot->GetMaxPower(POWER_MANA);
        int32 const deficit = int32(maxMana) - int32(s.bot->GetPower(POWER_MANA));
        bool byDeficit = false;
        bool byPct = false;
        if (pctOverride >= 0.0)
            byPct = (maxMana > 0 && s.power <= float(pctOverride));
        else
        {
            byDeficit = maxMana > 0 && deficit > int32(TP(m, "potion_mana_deficit", 3000.0));
            byPct = maxMana == 0 && s.power <= float(TP(m, "potion_mana", 35.0));
        }
        if (!byDeficit && !byPct)
            return false;

        time_t const now = time(nullptr);
        if (m->lastPotionTry && now - m->lastPotionTry < 3)
            return false;
        m->lastPotionTry = now;

        std::vector<Item*> consumables;
        for (int slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (Item* item = s.bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)) consumables.push_back(item);
        for (int bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = dynamic_cast<Bag*>(s.bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bagSlot)))
                for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
                    if (Item* item = bag->GetItemByPos(slot)) consumables.push_back(item);
        for (Item* item : consumables)
        {
            ItemPrototype const* proto = item->GetProto();
            if (!proto || proto->Class != ITEM_CLASS_CONSUMABLE || s.bot->CanUseItem(item) != EQUIP_ERR_OK)
                continue;

            for (int e = 0; e < MAX_ITEM_PROTO_SPELLS; ++e)
            {
                uint32 const spellId = proto->Spells[e].SpellId;
                if (!spellId || proto->Spells[e].SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
                    continue;
                SpellEntry const* entry = sServerFacade.LookupSpellInfo(spellId);
                if (!entry)
                    continue;

                bool energize = false;
                for (int i = 0; i < 3; ++i)
                    if (entry->Effect[i] == SPELL_EFFECT_ENERGIZE && entry->EffectMiscValue[i] == POWER_MANA)
                        energize = true;
                if (!energize || !s.bot->IsSpellReady(spellId, proto))
                    continue;

                uint32 const itemId = proto->ItemId;
                uint32 const manaBefore = s.bot->GetPower(POWER_MANA);
                SpellCastTargets targets;
                targets.setUnitTarget(s.bot);
                s.bot->CastItemUseSpell(item, targets, 0, 0);
                bool const used = s.bot->GetPower(POWER_MANA) > manaBefore || !s.bot->IsSpellReady(spellId, proto);
                if (!used) continue;
                sLog.outError("[DPSFSM] %s 法力药水生效（item=%u, mana=%u->%u）",
                    s.bot->GetName(), itemId, manaBefore, s.bot->GetPower(POWER_MANA));
                return true;
            }
        }
        return false;
    }

    // [2026-10-31 站长口径] **没有蓝的职业（战士/盗贼）用加速药水当爆发消耗品**：
    //   只在 Burst 状态里喝；有蓝的职业一律走 UseManaPotion（这里直接返回 false）。
    //   识别方式：按物品名匹配（本服 DB 是英文，`Haste Potion`），也可用参数 `haste_potion_item`
    //   直接指定物品 id（换了自定义药水时用）。
    // [2026-11-01 站长口径] 惩戒骑的爆发药水：骑士**有蓝**但加速药水一样有用（爆发窗口里换的是伤害，
    //   不是续航），所以给 UseHastePotion 加一个"允许有蓝职业"的开关，默认关闭 ——
    //   战士/盗贼的调用点不传这个参数，行为一个字节不变。
    bool UseHastePotion(BotMem* m, Snapshot& s, bool allowManaClass = false)
    {
        if (!allowManaClass && s.bot->GetMaxPower(POWER_MANA) > 0)
            return false;

        time_t const now = time(nullptr);
        if (m->lastPotionTry && now - m->lastPotionTry < 3)
            return false;
        m->lastPotionTry = now;

        uint32 const wantId = uint32(TP(m, "haste_potion_item", 0.0));
        for (int slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        {
            Item* item = s.bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item)
                continue;
            ItemPrototype const* proto = item->GetProto();
            if (!proto)
                continue;

            bool const match = wantId ? (proto->ItemId == wantId)
                                      : (std::string(proto->Name1).find("Haste Potion") != std::string::npos);
            if (!match)
                continue;

            for (int e = 0; e < MAX_ITEM_PROTO_SPELLS; ++e)
            {
                uint32 const spellId = proto->Spells[e].SpellId;
                if (!spellId || proto->Spells[e].SpellTrigger != ITEM_SPELLTRIGGER_ON_USE)
                    continue;
                if (!s.bot->IsSpellReady(spellId))
                    continue;

                SpellCastTargets targets;
                targets.setUnitTarget(s.bot);
                s.bot->CastItemUseSpell(item, targets, 0, 0);
                sLog.outError("[DPSFSM] %s 喝加速药水（item=%u）", s.bot->GetName(), proto->ItemId);
                return true;
            }
        }
        return false;
    }

    // [2026-10-29 站长口径] 近战输出要**找背**：毁伤/背刺/撕碎都要求站在目标背后，
    //   其它近战站背后也不会被招架/躲闪。这里不自己写寻路——算出目标背后 0.8×攻击距离的点，
    //   用引擎的 MovePoint 走过去；已经在背后就不动。
    bool GetBehind(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        MotionMaster::MovementScope movementOwner(*s.bot->GetMotionMaster(), MovementOwner::Combat);
        if (!s.bot->GetMotionMaster()->CanChangeMovement()) return false;
        if (s.target && s.bot->GetMapId() == 532 && ai::dpsfsm::policy::IsCuratorFlare(s.target->GetEntry())) return false;
        if (s.bot->HasAura(29768) || PlayerbotAI::IsTank(s.bot)
            || partypos::TrackedConeEnemy(s.bot) || aurahazard::Active(s.bot) || partypos::CastCoverActive(s.bot)
            || !s.target || !ai->IsMelee(s.bot)
            || (s.dist > 15.0f && !partypos::MeleeFrontUnsafe(s.bot, s.target,
                s.bot->GetPositionX(), s.bot->GetPositionY()))) return false;
        bool const skillRequiresBack = s.target->GetVictim() != s.bot
            && ((s.bot->getClass() == CLASS_ROGUE && m->spec == Spec::Assassination)
                || (s.bot->getClass() == CLASS_DRUID && s.bot->GetShapeshiftForm() == FORM_CAT));
        std::list<Unit*> const hostiles = partypos::ScanHostiles(s.bot, 15.0f);
        auto safeFacing = [&](float x, float y) -> bool
        {
            if ((skillRequiresBack && !partypos::IsBehindTarget(s.target, x, y))
                || partypos::MeleeFrontUnsafe(s.bot, s.target, x, y)) return false;
            for (Unit* enemy : hostiles)
                if (enemy != s.target && partypos::MeleeFrontUnsafe(s.bot, enemy, x, y)) return false;
            return true;
        };
        if (safeFacing(s.bot->GetPositionX(), s.bot->GetPositionY())) return false;
        float const maximum = s.bot->GetCombinedCombatReach(s.target, true) * 0.9f;
        if (!s.bot->GetTransport() && !s.bot->movespline->Finalized())
        {
            G3D::Vector3 const end = s.bot->movespline->FinalDestination();
            float ground = s.bot->GetPositionZ();
            if (partypos::Dist2d(end.x, end.y, s.target->GetPositionX(), s.target->GetPositionY()) <= maximum
                && safeFacing(end.x, end.y) && partypos::SafeFromHazards(s.bot, end.x, end.y)
                && partypos::TerrainOK(s.bot->GetMap(), s.bot->GetPositionZ(), end.x, end.y, ground)
                && fabsf(ground - end.z) <= 0.75f
                && partypos::SlotHasLosTo(s.target, s.bot->GetMap(), end.x, end.y, end.z)
                && partypos::PathSafeFromHazards(s.bot, s.bot->GetPositionX(), s.bot->GetPositionY(),
                    s.bot->GetPositionZ(), end.x, end.y, end.z)
                && partypos::PathLooksWalkable(s.bot->GetMap(), s.bot->GetPositionX(), s.bot->GetPositionY(),
                    s.bot->GetPositionZ(), end.x, end.y, end.z)) return true;
        }
        float x, y, z;
        if (!ai->CanMove() || !partypos::FindNearestCombatPosition(s.bot, s.target, 0.0f, maximum,
            x, y, z, skillRequiresBack)) return false;
        if (s.bot->GetDistance(x, y, z) <= 0.5f) return false;
        if (!ai::pullback::MoveAllowed(s.bot, x, y, z)) return false;
        s.bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_RUN);
        return true;
    }

    // [2026-10-30 修] **近战要真的站进 MeleeReach 里**，不能只看"表面距离够近"。
    //   背景（实测 40 秒 melee=0 / 十字军打击 0 次）：
    //     · Snapshot.dist 是 bot->GetDistance(target)，默认 DIST_CALC_BOUNDING_RADIUS
    //       ⇒ 是"减去双方体积半径之后的表面距离"，比核心的判定小 0.5~1 码；
    //     · 核心 Unit::CanReachWithMeleeAttack 用**中心距离**比 GetCombinedCombatReach(...,true)
    //       （其下限就是 ATTACK_DISTANCE=5.0，而且是严格 `<`）。
    //   于是 bot 站在表面距离 4.5（中心 5.00）时：状态机以为"在近战范围"（<= 6.5），不出 Approach；
    //   核心却认为够不着 ⇒ 一次平砍都不挥、Crusader Strike 一直被 CheckCast 判 OUT_OF_RANGE。
    //   引擎的 "reach melee" 也救不了：ReachTargetAction 的 range=0 ⇒ ChaseTo(target, 0) 里
    //   endPoint = botPoint + dir*min(0, dist) = 自己脚下，路径长度为 0 ⇒ 原地不动。
    //   所以这里由状态机自己贴上去：走到"够得着"的内侧点（0.8 倍 MeleeReach）。
    bool CloseToMelee(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        MotionMaster::MovementScope movementOwner(*s.bot->GetMotionMaster(), MovementOwner::Combat);
        // [2026-11-23 站长口径] "近战原地发呆"必须能看见：每条早退都记一次（每 5 秒最多一条）。
        //   以前整条函数静默 return ⇒ 日志里只看到"站着不打"，看不出是哪道门挡的。
        auto fail = [&](char const* why) -> bool
        {
            uint32 const nowMs = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            if (!m->closeDiagAt || WorldTimer::getMSTimeDiff(m->closeDiagAt, nowMs) >= 5000)
            {
                m->closeDiagAt = nowMs;
                sLog.outError("[DPSFSM-MELEE-CLOSE] %s reason=%s target=%s dist=%.1f",
                    s.bot->GetName(), why,
                    (s.target && s.target->GetName()[0]) ? s.target->GetName() : "-",
                    s.target ? s.bot->GetDistance(s.target) : -1.0f);
            }
            return false;
        };
        if (!s.bot->GetMotionMaster()->CanChangeMovement()) return fail("can-not-change-movement");
        if (s.target && s.bot->GetMapId() == 532 && ai::dpsfsm::policy::IsCuratorFlare(s.target->GetEntry())) return fail("curator-flare");
        if (s.bot->HasAura(29768) || partypos::TankWallAssigned(s.bot) || aurahazard::Active(s.bot) || partypos::CastCoverActive(s.bot)
            || (partypos::TrackedConeEnemy(s.bot)
                && (!PlayerbotAI::IsTank(s.bot) || partypos::TrackedConeActive(s.bot)))) return fail("position-owned-by-policy");
        if (!s.target || !s.bot->IsInWorld())
            return false;

        time_t const now = time(nullptr);
        if (m->lastCloseTry && now - m->lastCloseTry <= 0)   // 1 秒一次，别每 tick 都改路径
            return false;
        m->lastCloseTry = now ? now : 1;

        float const reach = s.bot->GetCombinedCombatReach(s.target, true);
        float const want = (reach > 1.0f) ? reach * 0.8f : 2.0f;   // 站到"够得着"的内侧
        float const dx = s.bot->GetPositionX() - s.target->GetPositionX();
        float const dy = s.bot->GetPositionY() - s.target->GetPositionY();
        float const len = sqrtf(dx * dx + dy * dy);
        if (len < 0.05f)
            return false;

        float x = s.target->GetPositionX() + dx / len * want;
        float y = s.target->GetPositionY() + dy / len * want;
        float z = s.target->GetPositionZ();
        if (partypos::MeleeFrontUnsafe(s.bot, s.target, x, y)
            && !partypos::FindNearestCombatPosition(s.bot, s.target, 0.0f, reach * 0.9f, x, y, z))
            return fail("melee-front-unsafe");
        s.bot->UpdateGroundPositionZ(x, y, z);
        if (partypos::EpochBreathUnsafe(s.target, x, y))
            return fail("epoch-breath");
        if (!partypos::SafeFromHazards(s.bot, x, y))
            return fail("point-in-hazard");
        if (!partypos::PathSafeFromHazards(s.bot, s.bot->GetPositionX(), s.bot->GetPositionY(), s.bot->GetPositionZ(), x, y, z))
            return fail("path-unhealthy");
        if (!MovementAction::IsCombatMovePointSafe(ai, WorldPosition(s.bot->GetMapId(), x, y, z), 0.0f, s.target))
            return fail("move-point-unsafe");
        if (!ai::pullback::MoveAllowed(s.bot, x, y, z)) return fail("pullback-blocked");
        s.bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_RUN);
        return true;
    }

    // [2026-10-29 实测] 英勇打击/顺劈/重殴这类"下一次挥击附带"的技能没有冷却，
    //   每个 AI tick 都能重新施放 —— 实测 arms 40 秒刷了 1116 次、fury 934 次，
    //   既白烧怒气也把施法统计搞脏。它们排进 CURRENT_MELEE_SPELL 就说明已经挂上了，不用再放。
    // [2026-10-29 站长口径] 资源账本：怒气/能量/法力的真实消耗一律从 SpellEntry->manaCost 读，
    //   不写死数字（不同等级/不同 rank 的消耗不同）。这样"放了这一手还能不能放下关键技能"才判得准。
    int SpellCost(PlayerbotAI* ai, BotMem* m, char const* name)
    {
        uint32 const id = SpellId(ai, ai->GetBot(), m, name, false);
        SpellEntry const* entry = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
        return entry ? int(entry->manaCost) : 0;
    }

    bool TrySwing(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        if (s.bot->GetCurrentSpell(CURRENT_MELEE_SPELL))
            return false;
        return TryCast(ai, m, s, name, nullptr);
    }

    // [2026-10-31 站长口径] 这一手蓝够不够放：按 `SpellEntry->manaCost`（与 [DPSFSM-MANA] 的账本同一口径）
    //   跟**当前法力绝对值**比，而不是拿百分比拍脑袋（不同 rank 的消耗差一倍以上）。
    //   cost<=0（拿不到模板 / 无消耗技能）⇒ 不拦。
    bool AffordSpell(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        int const cost = SpellCost(ai, m, name);
        if (cost <= 0)
            return true;
        return int(s.bot->GetPower(POWER_MANA)) >= cost;
    }

    // [2026-10-30] **自身中心的"敌方"AoE（奉献）**：两条现成入口都进不去——
    //   ① `TryCast`/`CanCastSpell(自己)`：IsPositiveSpell(奉献)=false（带伤害），于是
    //      PlayerbotAI::CanCastSpell 里"负法术 + 友方目标"⇒ SPELL_FAILED_TARGET_FRIENDLY(110)；
    //   ② `TryCastAt(x,y,z)`：PlayerbotAI::CastSpell(x,y,z) 要求 Targets 里有 DEST/SOURCE_LOCATION，
    //      而奉献是 TARGET_UNIT_CASTER（Targets=0）⇒ 直接 return false。
    //   这里照引擎 SPELL_ACTION 的做法走核心 `Unit::CastSpell`（单位目标是敌人，法术隐式目标是施法者），
    //   自己守 GCD / 冷却，成功才算一次施法。
    bool CastSelfCentered(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        uint32 const id = SpellId(ai, s.bot, m, name);
        if (!MageAreaSafe(ai, s.bot, id, s.bot->GetPositionX(), s.bot->GetPositionY(), s.bot->GetPositionZ())) return false;
        if (!Ready(s.bot, id))
            return false;
        SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
        if (entry && s.bot->HasGCD(entry))
            return false;    // 别顶掉正在转的 GCD

        // 目标是**自己**：奉献的 RangeIndex=1 是"自身 0 码"，拿敌人当单位目标会被核心判
        //   SPELL_FAILED_OUT_OF_RANGE(0x5C=92)（实测）。核心不像 bot 的 CanCastSpell 那样做正负法术
        //   启发式，所以"对自己放一个带伤害的自身 AoE"是合法的（客户端点奉献就是这个效果）。
        Unit* const tgt = s.bot;
        SpellCastResult const res = FsmCast(s.bot, __func__, tgt, id, uint32(TRIGGERED_NONE));
        if (res != SPELL_CAST_OK)
        {
            time_t const now = time(nullptr);
            if (!m->lastConsLog || now - m->lastConsLog >= 10)
            {
                m->lastConsLog = now;
                sLog.outError("[DPSFSM] %s %s 放不出：id=%u result=%d（0=OK，其它见 SpellCastResult）",
                    s.bot->GetName(), name, id, int(res));
            }
            return false;
        }
        ++m->castCount;
        m->castThisTick = true;
        m->lastOk[id] = time(nullptr);
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        return true;
    }

    // ============================ 战士 ============================
    bool TickWarrior(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;
        if (m->spec == Spec::Protection) return false;   // 防御坦的技能后面单独做

        GetBehind(ai, m, s);   // 绕背：只走位，不占这个 GCD   // 找背
        bool const fury = (m->spec == Spec::Fury);
        bool const inRange = s.dist <= 6.5f;   // 近战够得着就行（5.0 太紧，卡在 5.2 会永远不进循环）
        bool const executeWindow = s.targetHp <= BurstHp(m);

        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (AoeCount10(s, m) >= AoEPack(m) && inRange)
            st = State::Aoe;
        else if (st == State::Aoe)
            st = State::Burn;
        if (st == State::Burn && executeWindow)
            st = State::Burst;
        else if (st == State::Burst && !executeWindow)
            st = State::Burn;
        if (st != State::Aoe && !inRange)
            st = State::Approach;
        else if (st == State::Approach && inRange)
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Aoe:
                if (CastFirst(ai, m, s, { "sweeping strikes" })) break;
                if (CastFirst(ai, m, s, { "whirlwind" })) break;
                if (s.rage >= 60 && TrySwing(ai, m, s, "cleave")) break;
                break;
            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                if (fury && CastFirst(ai, m, s, { "death wish" })) break;
                if (CastFirst(ai, m, s, { "execute" })) break;
                CastFirst(ai, m, s, { fury ? "bloodthirst" : "mortal strike" });
                break;
            case State::Burn:
            default:
            {
                st = State::Burn;
                if (UseTrinket(ai, m, s)) break;
                // [2026-10-30] 低血段（<BurstHp）先打斩杀：核心对斩杀有 TargetAuraState=2 的门，
                //   只有目标 <20% 血才成立；不放在最前会被猛击/致死把怒气吃光（实测低血木桩仍只出致死）。
                if (executeWindow)
                {
                    uint32 const exId = SpellId(ai, s.bot, m, "execute", false);
                    bool const has = exId && s.bot->HasSpell(exId);
                    SpellCastResult res = SPELL_FAILED_DONT_REPORT;
                    bool const can = exId != 0 && ai->CanCastSpell(exId, s.target, 0, false, nullptr, false, false, false, &res);
                    static time_t lastExLog = 0;
                    if (lastExLog + 3 <= time(nullptr))
                    {
                        lastExLog = time(nullptr);
                        sLog.outError("[EXECUTE-DBG] %s exId=%u has=%d can=%d res=%d hp=%.1f burst=%.0f rage=%.0f",
                            s.bot->GetName(), exId, has ? 1 : 0, can ? 1 : 0, int(res), s.targetHp, BurstHp(m), s.rage);
                    }
                    if (CastFirst(ai, m, s, { "execute" })) break;
                }
                if (fury && CastFirst(ai, m, s, { "death wish" })) break;
                // [2026-10-30 修] 狂暴战必须在**狂暴姿态**：旋风斩(1680) Stances=0x40000 只要狂暴姿态，
                //   实测 bot 默认战斗姿态(17) ⇒ whirlwind 每次都被判 ONLY_SHAPESHIFT(89)、整场 0 次。
                //   姿态切换只占一个 GCD，开场切一次就够（切完一直保持）。
                if (fury && s.bot->GetShapeshiftForm() != FORM_BERSERKERSTANCE)
                {
                    if (TryCastSelf(ai, m, s, "berserker stance")) break;
                }

                // 怒气账本：先看"这一手放完，下一个 CD 到点的关键技能（嗜血/致死）还够不够怒"
                char const* core = fury ? "bloodthirst" : "mortal strike";
                int const coreCost = SpellCost(ai, m, core);
                int const wwCost = SpellCost(ai, m, "whirlwind");
                int const hsCost = SpellCost(ai, m, "heroic strike");
                int const slamCost = SpellCost(ai, m, "slam");
                int const hsFloor = int(TP(m, "hs_rage", 75.0));

                if (s.rage >= coreCost && CastFirst(ai, m, s, { core })) break;
                if (s.rage >= wwCost && CastFirst(ai, m, s, { "whirlwind" })) break;
                if (CastFirst(ai, m, s, { "overpower" })) break;          // 压制只花 5 怒，随时可打
                // [2026-10-30 修] 猛击(15 怒) 会吃掉致死(30 怒) 的怒气：实测 arms 40 秒只出 12 次猛击、
                //   致死 **0 次**（怒气在 150~299 之间被猛击一路吃光，永远攒不到 300）。
                //   所以猛击必须给致死留够一发：rage >= 致死 + 猛击。
                if (!fury && s.rage >= slamCost + coreCost && CastFirst(ai, m, s, { "slam" })) break;
                // 英勇/顺劈是"下次挥击附带"，会顶掉普攻（换怒）⇒ 必须给下一个 core 留够怒
                if (s.rage >= coreCost + hsCost && s.rage >= hsFloor
                    && TrySwing(ai, m, s, "heroic strike")) break;
                break;   // 怒不够就等普攻，别硬放（硬放只会让核心技能永远没怒）
            }
        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // ============================ 盗贼 ============================
    bool TickRogue(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;

        bool const inRange = s.dist <= 6.5f;   // 近战够得着就行（5.0 太紧，卡在 5.2 会永远不进循环）
        bool const mutilate = (m->spec == Spec::Assassination);
        GetBehind(ai, m, s);   // 绕背：只走位，不占这个 GCD   // 毁伤/背刺要背身
        bool const executeWindow = s.targetHp <= BurstHp(m);
        // [2026-10-30 修] 盗贼原来**根本没有 Aoe 状态**（`aoe_pack` / `combat:aoe_pack` 对盗贼是死配置），
        //   群战里跟单体一模一样。TBC 盗贼没有真正的群体技（刀扇 Fan of Knives 是 WLK 才有），
        //   群战能做的只有：剑刃乱舞（额外打一个目标 + 20% 攻速）和冲动，其余照常攒星泄星。
        //   所以这里补一个 Aoe 状态，把这两张 CD 技顶到最前面，后面的循环完全复用单体表。
        bool const aoe = (AoeCount10(s, m) >= AoEPack(m));

        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (!inRange)
            st = State::Approach;
        else if (st == State::Approach)
            st = State::Burn;
        if (st != State::Approach && aoe)
            st = State::Aoe;
        else if (st == State::Aoe)
            st = State::Burn;
        if (st == State::Burn && executeWindow)
            st = State::Burst;
        else if (st == State::Burst && !executeWindow)
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Aoe:
                // 群战：先把两张 CD 技挂上（剑刃乱舞 = 额外打一个目标 + 20% 攻速；冲动 = 回能量），
                //   之后完全沿用下面的单体循环——TBC 盗贼的"群伤"就是这两张 CD 技，没有别的。
                if (UseTrinket(ai, m, s)) break;
                if (!mutilate && CastFirst(ai, m, s, { "adrenaline rush" })) break;
                if (CastFirst(ai, m, s, { "blade flurry" })) break;
                [[fallthrough]];
            case State::Burst:
                if (st == State::Burst)
                {
                    if (UseTrinket(ai, m, s)) break;
                    if (mutilate && CastFirst(ai, m, s, { "cold blood" })) break;
                    if (!mutilate && CastFirst(ai, m, s, { "adrenaline rush" })) break;
                    if (CastFirst(ai, m, s, { "blade flurry" })) break;
                    break;
                }
                [[fallthrough]];
            case State::Burn:
            default:
            {
                if (st != State::Aoe) st = State::Burn;
                // 切割常驻：有星就先补，再攒星；终结技走毒�?剔骨
                if (UseTrinket(ai, m, s)) break;
                if (!mutilate && CastFirst(ai, m, s, { "adrenaline rush" })) break;
                if (CastFirst(ai, m, s, { "blade flurry" })) break;
                if (mutilate && CastFirst(ai, m, s, { "cold blood" })) break;

                // 能量账本：终结技会清空连击点，放完还要留够一发攒星技的能量，否则出现"空星干等"
                char const* builder = mutilate ? "mutilate" : "sinister strike";
                char const* finisher = mutilate ? "envenom" : "eviscerate";
                int const builderCost = SpellCost(ai, m, builder);
                int const finisherCost = SpellCost(ai, m, finisher);
                int const sndCp = int(TP(m, "snd_cp", 4.0));      // 切割要几星
                int const finCp = int(TP(m, "fin_cp", 5.0));      // 终结技要几星
                int const evisEnergy = int(TP(m, "fin_energy", 45.0));  // 放终结技前至少留这么多能量

                // 切割：优先级表里一条"剩余 < 2.5s 且连击点够就续"的自身 buff 条目
                // [2026-10-30 修] 目标必须填**当前敌人**，不能填自己：核心 Spell::CheckCast 对连击点法术
                //   要求 `unitTarget == GetComboTargetGuid()`，对自己放会判 NO_COMBO_POINTS(73)
                //   （实测切割 40 秒 0 次，全是 res=73）。切割的隐式目标本来就是施法者，单位目标给敌人没关系。
                if (TryTable(ai, m, s, {
                        { "slice and dice", nullptr, nullptr, 2500, nullptr, sndCp, 0 } }))
                    break;
                if (s.combo >= finCp && s.energy >= evisEnergy)
                {
                    // [2026-10-30 修] 刺杀：毒伤(Envenom)要求目标身上有中毒状态（TargetAuraState=16，实测 res=106
                    //   TARGET_AURASTATE），木桩/没上毒的怪身上永远没有 ⇒ 星级满了也放不出终结技，
                    //   只能反复攒星。改成"毒伤放不出就剔骨兜底"。
                    if (mutilate && CastFirst(ai, m, s, { "envenom", "eviscerate" })) break;
                    if (!mutilate && CastFirst(ai, m, s, { "eviscerate" })) break;
                }
                // 星已经满、能量还不够放终结技时**别再攒星**（连击点上限 5，多打的全浪费）
                if (s.combo >= finCp)
                    break;
                // 毁灭/毁伤要求匕首 + 背后；随机 bot 经常不满足 ⇒ 一定留个邪恶攻击兜底，
                //   否则整场 0 施法（实测 assassination 40 秒 casts=0、只有 2 次平砍）。
                if (CastFirst(ai, m, s, mutilate ? std::initializer_list<char const*>{ "mutilate", "sinister strike" }
                                                 : std::initializer_list<char const*>{ "sinister strike" })) break;
                break;
            }
        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // ============================ 猎人 ============================
    bool TickHunter(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;

        

        float const distanceSq = s.bot->GetDistance(s.target, true, DIST_CALC_NONE);
        float const minimum = partypos::HunterMinimumShotCenterRange(s.bot, s.target);
        if (distanceSq < minimum * minimum)
            return false;
        float const maximum = partypos::UsableCombatCenterRange(s.bot, s.target, partypos::ROLE_RANGED);
        bool const inRange = distanceSq <= maximum * maximum;
        bool const executeWindow = s.targetHp <= BurstHp(m);

        // [2026-10-29 站长口径] 猎人的"自动射击时间"本身就是一个状态：
        //   getAttackTimer(RANGED_ATTACK) = 下一发自动射击还剩多少毫秒；稳固射击 1.5s 读条。
        //   只有在"剩余时间 > 读条 + 余量"时才能读，否则会把这一发自动射击顶掉（净亏伤害）；
        //   窗口不够就进 Weave 等一发（Weave 是本状态机的正式状态，不是"卡住"）。
        int constexpr STEADY_CAST_MS = 1500;
        int constexpr AIMED_CAST_MS = 3000;
        // [2026-11-02 实测修] 不能用 getAttackTimer(RANGED_ATTACK)：本核心该计时器不递减，实测恒 ~198ms
        //   ⇒ canSteady 永远为假 ⇒ 每拍 Weave/Hold ⇒ 射击猎只放奥术/多重（无 34120/75），dps 285。
        uint32 const autoRemainMs = uint32(s.autoRemainMs > 0 ? s.autoRemainMs : 0);
        // 自动射击没起手时计时器是 0，只按"窗口够不够"判会永远进 Weave（实测 marks 整场 casts=0）。
        // [2026-10-29 实测] 自动射击不是普通法术：必须走引擎的 "auto shot" 动作
        //   （CastAutoShotAction 会登记 CURRENT_AUTOREPEAT_SPELL）。而且**不能只看计时器**：
        //   没有自动射击在跑时 getAttackTimer(RANGED_ATTACK) 也可能是非 0，于是永远不尝试。
        //   这里改成"只要当前没有自动射击在跑，就每 tick 试一次"。
        if (!s.bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && !s.moving)
        {
            // [2026-10-29 站长口径] 自动射击走"双通道"：
            //   ① 引擎动作 CastAutoShotAction（会登记 CURRENT_AUTOREPEAT_SPELL）
            //   ② 动作被拒时直接 CastSpell 一发，再检查登记是否成功
            //   两路结果都记日志，方便判断到底是"动作不可用"还是"武器/弹药问题"。
            bool okAction = ai->DoSpecificAction("auto shot", Event(), true);
            bool okCast = false;
            if (!okAction)
                okCast = TryCast(ai, m, s, "auto shot", s.target);
            bool const registered = s.bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr;

            uint32 const nowSec = uint32(time(nullptr));
            if (m->lastEngageLog + 5 <= nowSec)
            {
                m->lastEngageLog = nowSec;
                sLog.outError("[DPSFSM-AUTO] %s 自动射击: action=%d cast=%d registered=%d dist=%.1f",
                    s.bot->GetName(), okAction ? 1 : 0, okCast ? 1 : 0, registered ? 1 : 0, s.dist);
            }
            if (okAction || okCast)
                return true;
        }
        uint32 const weaveMargin = uint32(TP(m, "weave_margin", 150.0));
        // [2026-10-29 站长口径] 猎人的时间轴要单独算：
        //   读条技（稳固 1.5s / 瞄准 3s）只在"距下一发自动射击还够"时读；
        //   瞬发技（多重/奥术/毒蛇/印记）也不能贴着自动射击放，否则这一发自动射击会被推迟。
        bool const canSteady = !s.moving && autoRemainMs > uint32(STEADY_CAST_MS + int(weaveMargin));
        bool const canAimed = !s.moving && autoRemainMs > uint32(AIMED_CAST_MS + int(weaveMargin));
        bool const canInstant = !s.moving && (autoRemainMs == 0 || autoRemainMs > 700);

        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (AoeCount30(s, m) >= AoEPack(m))
            st = State::Aoe;
        else if (st == State::Aoe)
            st = State::Burn;
        if (st == State::Burn && executeWindow)
            st = State::Burst;
        else if (st == State::Burst && !executeWindow)
            st = State::Burn;
        if (s.power < 10.0f)
            st = State::Recover;
        else if (st == State::Recover && s.power > 30.0f)
            st = State::Burn;
        if (st != State::Recover && st != State::Aoe && !inRange)
            st = State::Approach;
        else if (st == State::Approach && inRange)
            st = canSteady ? State::Burn : State::Weave;
        if (st == State::Weave && (canSteady || !inRange))
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Weave:
                // [2026-10-29 实测] 时间轴窗口不好时不能整场空转：
                //   有的 bot（无弹药/动作被拒）根本拉不起自动射击，会卡在 Weave 到结束（casts=0）。
                //   兜底：放一发能吃 GCD 的瞬发，至少不浪费整段时间。
                if (CastFirst(ai, m, s, { "arcane shot", "multi-shot" })) break;
                break;
            case State::Recover:
                // 蝰蛇守护回蓝（有就用），否则平射
                if (AuraStacks(ai, s.bot, m, "aspect of the viper", s.bot) == 0
                    && TryCastSelf(ai, m, s, "aspect of the viper")) break;
                CastFirst(ai, m, s, { "shoot" });
                break;
            case State::Aoe:
                if (canInstant && TryCastAt(ai, m, s, "volley", s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ())) break;
                if (canInstant && CastFirst(ai, m, s, { "multi-shot" })) break;
                if (canSteady && CastFirst(ai, m, s, { "steady shot" })) break;
                st = State::Weave;
                break;
            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                if (CastFirst(ai, m, s, { "bestial wrath" })) break;
                if (CastFirst(ai, m, s, { "kill command" })) break;
                if (canAimed && CastFirst(ai, m, s, { "aimed shot" })) break;
                if (canSteady && CastFirst(ai, m, s, { "steady shot" })) break;
                st = State::Weave;
                break;
            case State::Burn:
            default:
            {
                st = State::Burn;
                if (UseTrinket(ai, m, s)) break;
                if (CastFirst(ai, m, s, { "bestial wrath" })) break;
                if (CastFirst(ai, m, s, { "kill command" })) break;
                if (canInstant && AuraStacks(ai, s.bot, m, "hunter's mark", s.target) == 0
                    && CastFirst(ai, m, s, { "hunter's mark" })) break;
                if (canInstant && AuraStacks(ai, s.bot, m, "serpent sting", s.target) == 0
                    && CastFirst(ai, m, s, { "serpent sting" })) break;
                if (canAimed && CastFirst(ai, m, s, { "aimed shot" })) break;
                if (canSteady && CastFirst(ai, m, s, { "steady shot" })) break;
                if (canInstant && CastFirst(ai, m, s, { "multi-shot" })) break;
                if (canInstant && CastFirst(ai, m, s, { "arcane shot" })) break;
                st = State::Weave;   // 自动射击窗口不够：等，别读条顶掉
                break;
            }
        }

        // [2026-10-29 站长口径] 自动射击的"核心链路"：
        //   核心 `Player::CastSpell()` 在**每次施法前**都会 `InterruptSpell(CURRENT_AUTOREPEAT_SPELL)`，
        //   所以每放一发稳固/奥术/多重，自动射击就会被顶掉；只在"没登记时"补挂的话，
        //   中间那 0.5 秒起手（m_AutoRepeatFirstCast）会把自动射击饿死（实测 40 秒只出 1 发）。
        //   正确做法：**每发技能之后立刻重新挂自动射击**（Auto Shot 不吃 GCD，已在 NoGcd 白名单）。
        if (!s.bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && !s.moving && inRange)
        {
            if (!TryCast(ai, m, s, "auto shot", s.target))
                ai->DoSpecificAction("auto shot", Event(), true);

        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // ============================ 术士 ============================
    bool TickWarlock(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;

        bool const affliction = (m->spec == Spec::Affliction);
        bool const destruction = (m->spec == Spec::Destruction);
        bool const inRange = s.dist <= 30.0f;
        bool const executeWindow = s.targetHp <= BurstHp(m);

        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (s.power < 12.0f && s.selfHp > 55.0f)
            st = State::Recover;
        else if (st == State::Recover && s.power > 40.0f)
            st = State::Burn;

        if (st != State::Recover && AoeCount30(s, m) >= AoEPack(m))
            st = State::Aoe;
        else if (st == State::Aoe)
            st = State::Burn;
        if (st == State::Burn && executeWindow)
            st = State::Burst;
        else if (st == State::Burst && !executeWindow)
            st = State::Burn;
        if (st != State::Recover && st != State::Aoe && !inRange)
            st = State::Approach;
        else if (st == State::Approach && inRange)
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Recover:
                // 生命分流把血换成蓝（血够厚才换）

                CastFirst(ai, m, s, { "life tap" });
                break;
            case State::Aoe:
                // [2026-10-30 修] 种子(Seed of Corruption) 对**同一个目标**重复种会把上一颗顶掉：
                //   上一颗永远等不到"到期/受创引爆"，等于每 2 秒白读一次条。
                //   实测群战 40 秒种了 16~18 颗，总伤害只有 4~17 千（对比参考专精的 4~7 万）。
                //   现在：每个目标只种一颗；群体主输出改用地狱火雨(Rain of Fire，地面通道技)，
                //   火雨也不满足条件（站位/蓝不够）时才回到暗影箭。
                if (CastFirst(ai, m, s, { "seed of corruption" })) break;
                if (TryCastAt(ai, m, s, "rain of fire", s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ())) break;
                if (CastFirst(ai, m, s, { "shadow bolt" })) break;
                break;
            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                if (CastFirst(ai, m, s, { "shadowburn" })) break;
                if (CastFirst(ai, m, s, { "shadow bolt" })) break;
                break;
            case State::Burn:
            default:
            {
                st = State::Burn;
                if (UseTrinket(ai, m, s)) break;
                if (AuraStacks(ai, s.bot, m, "curse of elements", s.target) == 0
                    && AuraStacks(ai, s.bot, m, "curse of shadows", s.target) == 0
                    && AuraStacks(ai, s.bot, m, "curse of agony", s.target) == 0)
                {
                    if (affliction || destruction)
                    {
                        if (CastFirst(ai, m, s, { "curse of elements" })) break;
                    }
                    if (CastFirst(ai, m, s, { "curse of agony" })) break;
                }
                if (AuraStacks(ai, s.bot, m, "corruption", s.target) == 0 && CastFirst(ai, m, s, { "corruption" })) break;
                if (affliction)
                {
                    if (AuraStacks(ai, s.bot, m, "siphon life", s.target) == 0 && CastFirst(ai, m, s, { "siphon life" })) break;
                    if (AuraStacks(ai, s.bot, m, "unstable affliction", s.target) == 0 && CastFirst(ai, m, s, { "unstable affliction" })) break;
                }
                if (destruction)
                {
                    bool const immo = AuraStacks(ai, s.bot, m, "immolate", s.target) > 0;
                    if (!immo && CastFirst(ai, m, s, { "immolate" })) break;
                    // [2026-10-30 修] 燃烧(Conflagrate) 要目标身上有献祭，原来的表里根本没有这个技能
                    if (immo && CastFirst(ai, m, s, { "conflagrate" })) break;
                }
                if (affliction && CastFirst(ai, m, s, { "drain life" })) break;
                CastFirst(ai, m, s, { "shadow bolt" });
                break;
            }
        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // ============================ 萨满 ============================
    // [2026-10-30 修] 增强萨的输出有一大块在图腾上（大地之力/优雅/灼热/法力之泉），
    //   而原来的优先级表里**一个图腾都没有** ⇒ 实测 40 秒只有风暴打击 + 震击。
    //   这里按"这个插槽空着就补一个"来做（图腾被拆/到期/没人插都会走到这里），
    //   没学的图腾（低等级/别的元素图腾）直接跳过，不占 GCD。
    bool TotemUpkeep(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        struct TotemSlotName { TotemSlot slot; char const* name; };
        static TotemSlotName const kTotems[] = {
            { TOTEM_SLOT_EARTH, "strength of earth totem" },
            { TOTEM_SLOT_AIR,   "grace of air totem" },
            { TOTEM_SLOT_FIRE,  "searing totem" },
            { TOTEM_SLOT_WATER, "mana spring totem" },
        };
        for (TotemSlotName const& t : kTotems)
        {
            if (!s.bot->GetTotemGuid(t.slot).IsEmpty())
                continue;
            if (!SpellId(ai, s.bot, m, t.name, false))
                continue;
            if (TryCastSelf(ai, m, s, t.name))
                return true;
        }
        return false;
    }

    bool TickShaman(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;

        bool const enhance = (m->spec == Spec::Enhancement);
        if (enhance) GetBehind(ai, m, s);   // 增强萨找背
        bool const inRange = enhance ? (s.dist <= 5.0f) : (s.dist <= 25.0f);
        bool const executeWindow = s.targetHp <= BurstHp(m);

        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (s.power < 10.0f)
            st = State::Recover;
        else if (st == State::Recover && s.power > 30.0f)
            st = State::Burn;
        if (st != State::Recover && AoeCount10(s, m) >= AoEPack(m) && enhance)
            st = State::Aoe;
        else if (st == State::Aoe && !(AoeCount10(s, m) >= AoEPack(m) && enhance))
            st = State::Burn;
        if (st == State::Burn && executeWindow)
            st = State::Burst;
        else if (st == State::Burst && !executeWindow)
            st = State::Burn;
        if (st != State::Recover && st != State::Aoe && !inRange)
            st = State::Approach;
        else if (st == State::Approach && inRange)
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Recover:
                if (UseManaPotion(m, s)) break;
                CastFirst(ai, m, s, { "shoot" });
                break;
            case State::Aoe:
                if (CastFirst(ai, m, s, { "chain lightning" })) break;
                if (CastFirst(ai, m, s, { "magma totem" })) break;
                if (char const* shield = ai::PreferredShamanShield(ai, m->spec == Spec::Elemental))
                    if (AuraStacks(ai, s.bot, m, shield, s.bot) == 0)
                        TryCastSelf(ai, m, s, shield);
                break;
            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                if (enhance)
                {
                    if (TotemUpkeep(ai, m, s)) break;
                    if (TryCastSelf(ai, m, s, "shamanistic rage")) break;
                    if (CastFirst(ai, m, s, { "stormstrike" })) break;
                }
                else
                {
                    if (CastFirst(ai, m, s, { "elemental mastery" })) break;
                    if (CastFirst(ai, m, s, { "chain lightning" })) break;
                }
                CastFirst(ai, m, s, { enhance ? "earth shock" : "lightning bolt" });
                break;
            case State::Burn:
            default:
            {
                st = State::Burn;
                if (UseTrinket(ai, m, s)) break;
                if (enhance)
                {
                    if (TotemUpkeep(ai, m, s)) break;
                    // [2026-10-30] 萨满之怒/嗜血/英雄都是自身增益：原来走 CastFirst（对敌目标）
                    //   被判 TARGET_ENEMY(108) ⇒ 整场 0 次。改 TryCastSelf。
                    if (TryCastSelf(ai, m, s, "shamanistic rage")) break;
                    if (CastFirst(ai, m, s, { "stormstrike" })) break;
                    // 震击共用冷却：烈焰震击常驻，地球震击补位
                    if (AuraStacks(ai, s.bot, m, "flame shock", s.target) == 0 && CastFirst(ai, m, s, { "flame shock" })) break;
                    if (CastFirst(ai, m, s, { "earth shock" })) break;
                    break;   // 其余等普攻/风怒
                }
                if (CastFirst(ai, m, s, { "elemental mastery" })) break;
                if (AuraStacks(ai, s.bot, m, "flame shock", s.target) == 0 && CastFirst(ai, m, s, { "flame shock" })) break;
                if (CastFirst(ai, m, s, { "chain lightning" })) break;
                CastFirst(ai, m, s, { "lightning bolt" });
                break;
            }
        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // ============================ 德鲁�?============================
    bool TickDruid(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;

        bool const feral = (m->spec == Spec::Feral);
        if (feral)
        {
            // 豹形态才按猫的循环。原引擎在假人场景不会自己变形（实测整场在外形平砍），
            // 所以这里先用一次变形动作，变形不成就交回引擎。
            uint8 const form = s.bot->GetShapeshiftForm();
            if (form != FORM_CAT)
            {
                // 已经挂着变形光环却仍认为"不在猫形态"时别再刷（实测 40 秒刷了 140 次 Cat Form）
                if (AuraStacks(ai, s.bot, m, "cat form", s.bot) > 0)
                    return false;
                if (TryCastSelf(ai, m, s, "cat form"))
                    return true;
                return false;
            }

            GetBehind(ai, m, s);   // 撕碎要背身（只走位，不占 GCD）
            bool const inRange = s.dist <= 6.5f;   // 近战够得着就行（5.0 太紧，卡在 5.2 会永远不进循环）
            bool const executeWindow = s.targetHp <= BurstHp(m);
            State st = (m->state == State::Idle) ? State::Burn : m->state;
            if (!inRange) st = State::Approach;
            else if (st == State::Approach) st = State::Burn;
            if (st == State::Burn && executeWindow) st = State::Burst;
            else if (st == State::Burst && !executeWindow) st = State::Burn;

            switch (st)
            {
                case State::Approach:
                    break;
                case State::Burst:
                    if (UseTrinket(ai, m, s)) break;
                    if (s.energy >= 80 && CastFirst(ai, m, s, { "tiger's fury" })) break;
                    if (s.combo >= 5 && AuraStacks(ai, s.bot, m, "rip", s.target) == 0
                        && CastFirst(ai, m, s, { "rip" })) break;
                    if (s.combo >= 5 && CastFirst(ai, m, s, { "ferocious bite" })) break;
                    if (s.combo >= 5) break;
                    if (CastFirst(ai, m, s, { "mangle (cat)" })) break;
                    CastFirst(ai, m, s, { "shred" });
                    break;
                case State::Burn:
                default:
                {
                    st = State::Burn;
                    if (UseTrinket(ai, m, s)) break;
                    // [2026-10-30 修] 凶猛之怒(Tiger's Fury) 没有冷却、只花 30 能量，原来排在第一位，
                    //   自增益"打自己"修好以后它把能量全吃光（实测 40 秒 15 次 TF、裂伤只剩 2 次、dps 359）。
                    //   改成"能量快满才放"（等效于把快溢出的能量换成攻强），不跟裂伤/终结技抢能量。
                    if (s.energy >= 80 && CastFirst(ai, m, s, { "tiger's fury" })) break;
                    // [2026-10-30 修] 终结技（割裂/凶猛撕咬）原来排在"攒星技"后面：
                    //   mangle(cat) 没有冷却、能量一够就先被它吃掉，星满了也在继续打裂伤
                    //   ⇒ 实测 40 秒 rip 只有 1 次、凶猛撕咬（Ferocious Bite）**表里根本没有**。
                    //   现在：5 星先泄终结技；割裂没挂先挂割裂，挂上了就改用凶猛撕咬。
                    bool const ripUp = AuraStacks(ai, s.bot, m, "rip", s.target) > 0;
                    if (s.combo >= 5 && !ripUp && CastFirst(ai, m, s, { "rip" })) break;
                    if (s.combo >= 5 && ripUp && CastFirst(ai, m, s, { "ferocious bite" })) break;
                    if (s.combo >= 5) break;      // 星满了在等能量放终结技，别再攒星
                    // 裂伤(�? 的流血易伤先挂，再补扫击/撕碎
                    if (CastFirst(ai, m, s, { "mangle (cat)" })) break;
                    if (AuraStacks(ai, s.bot, m, "rake", s.target) == 0 && CastFirst(ai, m, s, { "rake" })) break;
                    CastFirst(ai, m, s, { "shred" });
                    break;
                }
            }

            LogTransition(ai, m, s, st);
            return true;
        }

        // 平衡
        bool const inRange = s.dist <= 30.0f;
        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (s.power < 10.0f)
            st = State::Recover;
        else if (st == State::Recover && s.power > 30.0f)
            st = State::Burn;
        if (st != State::Recover && AoeCount30(s, m) >= AoEPack(m))
            st = State::Aoe;
        else if (st == State::Aoe)
            st = State::Burn;
        if (st == State::Burn && s.targetHp <= BurstHp(m))
            st = State::Burst;
        else if (st == State::Burst && s.targetHp > 20.0f)
            st = State::Burn;
        if (st != State::Recover && st != State::Aoe && !inRange)
            st = State::Approach;
        else if (st == State::Approach && inRange)
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Recover:
                if (UseManaPotion(m, s)) break;
                CastFirst(ai, m, s, { "shoot" });
                break;
            case State::Aoe:
                if (TryCastAt(ai, m, s, "hurricane", s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ())) break;
                CastFirst(ai, m, s, { "starfire" });
                break;
            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                if (CastFirst(ai, m, s, { "force of nature" })) break;
                CastFirst(ai, m, s, { "starfire" });
                break;
            case State::Burn:
            default:
                st = State::Burn;
                if (UseTrinket(ai, m, s)) break;
                if (CastFirst(ai, m, s, { "force of nature" })) break;
                if (AuraStacks(ai, s.bot, m, "moonfire", s.target) == 0 && CastFirst(ai, m, s, { "moonfire" })) break;
                if (AuraStacks(ai, s.bot, m, "insect swarm", s.target) == 0 && CastFirst(ai, m, s, { "insect swarm" })) break;
                if (s.moving && CastFirst(ai, m, s, { "moonfire" })) break;
                CastFirst(ai, m, s, { "starfire" });
                break;
        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // ============================ 圣骑�?============================
    bool TickPaladin(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;
        if (m->spec != Spec::Retribution) return false;

        GetBehind(ai, m, s);   // 绕背：只走位，不占这个 GCD   // 找背（不被招架/躲闪）
        // [2026-10-30 修] 近战范围要用**核心的判定**，不能用表面距离：
        //   s.dist <= 6.5 会把"中心距离 5.0 码、其实够不着"的情形也判成在范围内，
        //   结果整场不挥刀、Crusader Strike 一直被拒（实测 melee=0 / 35395:0）。
        bool const inRange = s.bot->CanReachWithMeleeAttack(s.target);
        if (!inRange)
            CloseToMelee(ai, m, s);   // 真够不着就自己贴上去（引擎 reach melee 的 range=0 是零长度路径）
        bool const executeWindow = s.targetHp <= BurstHp(m);
        // [2026-10-29 实测] 很多随机圣骑士没点"命令圣印"（它是天赋），直接按名字取会取不到 ⇒
        //   一路空判、40 秒 0 伤害。这里给一串候选，取第一个"这个 bot 真会"的。
        char const* seals[3] = {
            (s.bot->GetTeam() == HORDE) ? "seal of blood" : "seal of command",
            (s.bot->GetTeam() == HORDE) ? "seal of command" : "seal of blood",
            "seal of righteousness"     // 所有圣骑士都学得到，兜底
        };
        char const* seal = "seal of righteousness";
        for (char const* cand : seals)
        {
            if (SpellId(ai, s.bot, m, cand, false))
            {
                seal = cand;
                break;
            }
        }
        // 圣印：**只续当前这一个**（剩余 < 2s 才续）。
        //   ⚠️ 别把候选圣印做成同一张表：表是"第一条能放就放"，主圣印一次施法失败就会串到下一个，
        //   几个圣印互相顶掉、还白吃 GCD（实测 40 秒：Command 12 次 + Righteousness 10 次 + Blood 1 次，
        //   而十字军打击 0 次、审判 1 次）。
        if (TryTable(ai, m, s, { { seal, s.bot, nullptr, 2000 } }))
            return true;

        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (!inRange)
            st = State::Approach;
        else if (st == State::Approach)
            st = State::Burn;
        if (st == State::Burn && executeWindow)
            st = State::Burst;
        else if (st == State::Burst && !executeWindow)
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                // [2026-10-30 修] 复仇之怒/神圣之怒都是**自身增益**（spell_template.Targets = 0，
                //   没有 DEST/SOURCE_LOCATION 标志），CastFirst 不传 target ⇒ 拿敌人当目标 ⇒
                //   PlayerbotAI::CastSpell 里 CanCastSpell 判成"对敌放增益"失败，整场 0 次。
                if (TryCastSelf(ai, m, s, "avenging wrath")) break;
                if (CastFirst(ai, m, s, { "hammer of wrath" })) break;
                if (CastFirst(ai, m, s, { "judgement" })) break;
                CastFirst(ai, m, s, { "crusader strike" });
                break;
            case State::Burn:
            default:
            {
                st = State::Burn;
                if (UseTrinket(ai, m, s)) break;
                if (TryCastSelf(ai, m, s, "avenging wrath")) break;
                // [2026-10-29 实测] 审判的伤害全靠圣印；圣印没挂上就判 = 白扔 CD
                //   （假人场景实测 40 秒 210 次审判、只有 105 伤害）。这里改成"没圣印只挂圣印"。
                // [2026-10-29 诊断结论] 圣印的光环 id 就是施法 id，而且**必须打在自己身上**
                //   （原来的 CastFirst 没传 target ⇒ 对敌人放 ⇒ 判成负面法术失败 ⇒ 每 tick 重试，
                //     再叠上"失败就 break"，整个 Burn 分支等于空转）。
                uint32 const sealId = SpellId(ai, s.bot, m, seal, false);
                if (sealId && !s.bot->HasAura(sealId))
                {
                    if (TryCastSelf(ai, m, s, seal))
                    {
                        m->sealAt = time(nullptr);
                        break;
                    }
                    // 挂不上（没学/没蓝）也不 break：接着打审判/十字军，别整段空转
                }
                if (CastFirst(ai, m, s, { "judgement" })) break;
                if (CastFirst(ai, m, s, { "crusader strike" })) break;
                // [2026-10-30 修] 奉献（27173）：自身中心的 AoE，两条常规入口都会失败（见 CastSelfCentered）。
                //   它是惩戒唯一的填充技（审判 10s / 十字军 6s 都有空档），不吃这一手 40 秒就白丢 5~6 次。
                //   蓝门限放到 15%：惩戒的审判/十字军在本库里 ManaCost=0，蓝只花在圣印(65)和奉献(660)上，
                //   40% 会白等 GCD；留 15% 足够续一次圣印就行。
                if (s.power > 15.0f && CastSelfCentered(ai, m, s, "consecration")) break;
                break;
            }
        }

        LogTransition(ai, m, s, st);
        return true;
    }

    // ============================ 牧师 ============================
    bool TickPriest(PlayerbotAI* ai, BotMem* m)
    {
        Snapshot s;
        BuildSnapshot(ai, m, s);
        if (!s.target) { LogTransition(ai, m, s, State::Idle); return false; }   // 交回引擎重选目标
        if (s.casting) return true;
        if (m->spec != Spec::Shadow) return false;

        bool const inRange = s.dist <= 30.0f;
        State st = (m->state == State::Idle) ? State::Burn : m->state;
        if (s.power < 10.0f)
            st = State::Recover;
        else if (st == State::Recover && s.power > 30.0f)
            st = State::Burn;
        if (st == State::Burn && s.targetHp <= BurstHp(m))
            st = State::Burst;
        else if (st == State::Burst && s.targetHp > 20.0f)
            st = State::Burn;
        if (st != State::Recover && !inRange)
            st = State::Approach;
        else if (st == State::Approach && inRange)
            st = State::Burn;

        switch (st)
        {
            case State::Approach:
                break;
            case State::Recover:
                CastFirst(ai, m, s, { "shoot" });
                break;
            case State::Burst:
                if (UseTrinket(ai, m, s)) break;
                if (CastFirst(ai, m, s, { "shadow word: death" })) break;
                CastFirst(ai, m, s, { "mind blast" });
                break;
            case State::Burn:
            default:
                st = State::Burn;
                if (UseTrinket(ai, m, s)) break;
                if (AuraStacks(ai, s.bot, m, "shadowform", s.bot) == 0 && TryCastSelf(ai, m, s, "shadowform")) break;
                if (AuraStacks(ai, s.bot, m, "shadow word: pain", s.target) == 0 && CastFirst(ai, m, s, { "shadow word: pain" })) break;
                if (AuraStacks(ai, s.bot, m, "vampiric touch", s.target) == 0 && CastFirst(ai, m, s, { "vampiric touch" })) break;
                if (CastFirst(ai, m, s, { "mind blast" })) break;
                if (CastFirst(ai, m, s, { "shadow word: death" })) break;
                CastFirst(ai, m, s, { "mind flay" });
                break;
        }

        LogTransition(ai, m, s, st);
        return true;
    }
}

namespace ai
{
    namespace dpsfsm
    {
        // [2026-10-31 站长口径] 让位判据 = "放了技能 **或** 有意 Hold"。
        //   消费方（PlayerbotAI 的引擎让位）只问"这一 tick 的施法输出归不归状态机"，
        //   Hold 的语义正是"归状态机、但这一手我什么都不放"，所以两者在这里合并。
        bool DidCastThisTick(uint32 guid)
        {
            std::lock_guard<std::mutex> lock(s_memMutex);
            auto it = s_mem.find(guid);
            return it != s_mem.end() && it->second && (it->second->castThisTick || it->second->holdThisTick);
        }

        Unit* ActiveEncounterFocusTarget(Player* bot)
        {
            if (!bot || bot->GetMapId() != 532 || !bot->IsAlive() || !bot->IsInCombat()
                || !bot->GetPlayerbotAI() || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot))
                return nullptr;
            ObjectGuid const guid = Mem(bot->GetGUIDLow())->encounterFocus;
            if (!guid) return nullptr;
            Unit* target = bot->GetPlayerbotAI()->GetUnit(guid);
            Unit* boss = encounteradds::PolicyBoss(bot);
            auto const add = encounteradds::Inspect(target);
            bool const active = (boss && (target == boss || add.anchor == boss))
                || (add.urgent && add.anchor->GetEntry() == 15688 && partypos::EngagedByParty(bot, add.anchor))
                || (target && target->GetEntry() == 15688 && target->IsInCombat()
                    && partypos::EngagedByParty(bot, target));
            return active && target && target->IsAlive() && target->IsInMap(bot) && bot->CanAttack(target)
                && !PossibleAttackTargetsValue::IsImmuneToDamage(target, bot)
                && PossibleAttackTargetsValue::AllowsTarget(target, bot) ? target : nullptr;
        }

        Unit* CuratorFocusTarget(Player* bot)
        {
            if (!bot || bot->GetMapId() != 532 || !bot->IsAlive() || !bot->IsInCombat()
                || PlayerbotAI::IsHeal(bot) || !bot->GetPlayerbotAI()) return nullptr;
            BotMem* m = Mem(bot->GetGUIDLow());
            uint32 const now = WorldTimer::getMSTime();
            if (!m->curatorPickAt || WorldTimer::getMSTimeDiff(m->curatorPickAt, now) > 1000) return nullptr;
            Unit* target = bot->GetPlayerbotAI()->GetUnit(m->curatorPick);
            return target && target->IsAlive() && target->IsInMap(bot) && bot->CanAttack(target)
                && PossibleAttackTargetsValue::AllowsTarget(target, bot) ? target : nullptr;
        }

        bool SkipEngine(uint32 guid)
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            // [2026-11-01 站长口径] 治疗场景也算"场景接管"：治疗者没有假人可打，
            //   `s_scenarioTargets` 里不会有它 —— 但引擎同样必须让位（否则它自己也在加血，
            //   HPS 就分不清是谁放的了）。
            return s_scenarioTargets.find(guid) != s_scenarioTargets.end()
                || s_healTargets.find(guid) != s_healTargets.end();
        }

        // 这个专精是不是近战（决定 bot->Attack 的 meleeAttack 参数：远程职业传 true 会走去平砍）
        bool IsMeleeSpec(Spec spec)
        {
            switch (spec)
            {
                case Spec::Arms:
                case Spec::Fury:
                case Spec::Protection:
                case Spec::Combat:
                case Spec::Assassination:
                case Spec::Subtlety:
                case Spec::Feral:
                case Spec::Enhancement:
                case Spec::Retribution:
                    return true;
                default:
                    return false;
            }
        }

    // [2026-10-31 诊断] 记录"状态机为什么没干活"。定义在 EngageScenarioTarget 之前，
    //   这样各处早退点都能直接调用（上次放到文件末尾导致编译失败）。
    static void NoteBail(Player* bot, char const* why)
    {
        static std::map<uint32, std::pair<std::string, time_t>> s_lastBail;
        if (!bot)
            return;
        time_t const now = time(nullptr);
        uint32 const g = bot->GetGUIDLow();
        auto& e = s_lastBail[g];
        if (e.first == why && e.second && now - e.second < 5)
            return;
        e.first = why;
        e.second = now;
        sLog.outError("[FSM-BAIL] bot=%s why=%s", bot->GetName(), why);
    }

        bool EngageScenarioTarget(PlayerbotAI* ai)
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot || !bot->IsInWorld() || !bot->IsAlive())
                return false;

            std::set<ObjectGuid> scenario;
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                auto it = s_scenarioTargets.find(bot->GetGUIDLow());
                if (it == s_scenarioTargets.end())
                    return false;      // 没声明场景 ⇒ 副本里照旧，不自动开怪
                scenario = it->second;
            }

            // [2026-11-01 站长口径·A] 原判据是 `bot->GetVictim()` 有值就整段让路。
            //   那只保证"有目标就不再开怪"，**保证不了目标是对的** —— 实测 `[DUMMY] id=22 spec=arcane`
            //   的 victim 被引擎换成同场的另一只 bot（`victim=Nenrus victimGuid=51`）之后，
            //   这条早退让状态机 90 秒都咬着自己的木桩之外的东西（dps 从 1000+ 掉到 326.8）。
            //   现在改成：victim **在本轮场景目标里**才算"已经接好战"，否则先停手再重新咬自己的。
            if (Unit* cur = bot->GetVictim())
            {
                if (scenario.count(cur->GetObjectGuid()))
                    return false;
                bot->CombatStopWithPets(true);
            }

            // 骑乘状态 Unit::Attack 直接 false（猎人整场 0 输出的根因）
            if (bot->IsMounted())
                bot->Unmount();

            Map* map = bot->GetMap();
            if (!map)
                return false;
            for (ObjectGuid const& g : scenario)
            {
                Unit* u = map->GetUnit(g);
                if (!u || !u->IsAlive())
                    continue;
                if (bot->GetDistance(u) > 45.0f)
                    continue;
                if (!sServerFacade.IsHostileTo(bot, u))
                    continue;
                // 召唤物常被标成 evade，而 Unit::Attack 对 evade 目标直接 false ⇒ 先清掉再咬
                if (u->GetCombatManager().IsInEvadeMode())
                {
                    u->GetCombatManager().SetEvadeState(EVADE_NONE);
                    u->GetCombatManager().StopEvade();
                }
                bool const melee = IsMeleeSpec((Mem(bot->GetGUIDLow()))->spec);
                bool ok = bot->Attack(u, melee);   // 远程职业必须传 false，否则会走进近战位平砍
                bool const firstTry = ok;
                if (!ok || !bot->GetVictim())
                {
                    // Unit::Attack() 在本核心里有个不对称：bot 还挂在目标的 m_attackers 里、
                    //   但自己的 m_attacking 已经空了 ⇒ _addAttacker 返回 false，Attack 直接失败，
                    //   而且之后每次都失败（实测 shadow 整场 attack=0 / dist=2.0 / mounted=0）。
                    //   先 CombatStop 把这个状态清干净再咬一次（此时本来就不在战斗，停了没副作用）。
                    bot->CombatStopWithPets(true);
                    ok = bot->Attack(u, melee);
                }
                if (!ok || !bot->GetVictim())
                {
                    // 诊断：Attack 失败本身是核心里的 m_attackers 不对称（见 SimScenario 的兜底），
                    //   这里至少让日志能看出来"是 Attack 返回 false，而不是找不到目标"。
                    BotMem* mem = Mem(bot->GetGUIDLow());
                    time_t const now = time(nullptr);
                    if (now - mem->lastEngageLog >= 10)
                    {
                        mem->lastEngageLog = now;
                        sLog.outError("[DPSFSM-ENGAGE] %s 咬不上去: attack=%d(retry=%d) victim=%s mounted=%d "
                            "dist=%.1f alive=%d inworld=%d evade=%d dead=%d flying=%d",
                            bot->GetName(), firstTry ? 1 : 0, ok ? 1 : 0,
                            bot->GetVictim() ? bot->GetVictim()->GetName() : "-",
                            bot->IsMounted() ? 1 : 0, bot->GetDistance(u),
                            u->IsAlive() ? 1 : 0, u->IsInWorld() ? 1 : 0,
                            u->GetCombatManager().IsInEvadeMode() ? 1 : 0,
                            bot->IsAlive() ? 0 : 1, bot->IsFlying() ? 1 : 0);
                    }
                    continue;
                }
                return true;
            }
            return false;
        }

        // [2026-11-01 站长口径·A] **场景目标守卫**：每 tick 校验"打的是不是自己那堆木桩"。
        //   为什么必须有这一层：`SkipEngine()` 只在状态机**本 tick 真的出手**时才让引擎闭嘴
        //   （`skipEngine = fsmOwns && DidCastThisTick`），引擎在状态机 Decline 的 tick 里仍然
        //   自己挑目标。多臂同批（多只 bot 站在同一条 GM 岛上）时，引擎会把 victim 换成
        //   **另一只仿真 bot**，而原来的 `EngageScenarioTarget()` 见到"已有 victim"就整段让路
        //   ⇒ 一旦换错就再也换不回来。实测 `[DUMMY] id=22 spec=arcane`：
        //     t≈35s 起 `victim=Nenrus victimGuid=51`，之后每 10 秒窗口 dps 恒 0，
        //     整轮 dps=326.8 / casts=18（同批 frost 829.7 / arcane 另两轮 856~1022）。
        //   口径：victim 不在本轮 `s_scenarioTargets` 里 ⇒ 先 `CombatStop`，再走同一个
        //         `EngageScenarioTarget()` 咬回自己的木桩（不新造选目标逻辑）。
        //   非场景 bot（副本/线上）在这里第一行就返回 false，行为一个字节不变。
        bool EnforceScenarioVictim(PlayerbotAI* ai)
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot || !bot->IsInWorld() || !bot->IsAlive())
                return false;

            std::set<ObjectGuid> scenario;
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                auto it = s_scenarioTargets.find(bot->GetGUIDLow());
                if (it == s_scenarioTargets.end() || it->second.empty())
                    return false;
                scenario = it->second;
            }

            Unit* victim = bot->GetVictim();
            if (!victim)
                return false;                      // 没目标：交给调用方/EngageScenarioTarget
            if (scenario.count(victim->GetObjectGuid()))
                return false;                      // 合法：打的就是自己的木桩

            // 换错了：把现场抄下来（10 秒节流，别每题刷屏），然后停手重咬。
            {
                BotMem* mem = Mem(bot->GetGUIDLow());
                time_t const now = time(nullptr);
                if (!mem->lastForeignVictimLog || now - mem->lastForeignVictimLog >= 10)
                {
                    mem->lastForeignVictimLog = now;
                    sLog.outError("[DUMMY-VICTIM] bot=%s spec=%s 目标不是自己这堆木桩：victim=%s guid=%u"
                        "（自己 %u 个）⇒ 停手重新接战",
                        bot->GetName(), SpecName(mem->spec), victim->GetName(), victim->GetGUIDLow(),
                        uint32(scenario.size()));
                }
            }
            bot->CombatStopWithPets(true);
            EngageScenarioTarget(ai);
            return true;
        }

        // [2026-11-01 站长口径] 轮间重置：见 DpsFsm.h → ResetScenarioState() 的说明。
        //   `BotMem` 是 per-guid 常驻的（`s_mem`），所以 planId/planStep/planTarget、
        //   lastBurst/burstRounds/burstUntil、manaSpent/manaCounts/lastManaSpent、
        //   lastArcLog/lastThreatLog、state/holdThisTick 全部会跨轮残留 —— 上一轮停在哪个相位，
        //   下一轮就从哪个相位开局，行为完全不同（实测 arcane:mode=5 dps 波动接近 50%）。
        //   **保留**：failUntil（技能退避，核心侧拒绝的短期记忆）、宠物字段（pet*）、
        //   ids/unresolved/flags（技能表缓存）、lastOk/prereqLast（buff 节奏），
        //   这些要么是"学会没学会"的静态缓存、要么是跨轮不该被清掉的短期状态。
        void ResetScenarioState(uint32 guid)
        {
            // runId 只用于日志：SetScenarioTargets 先把新 runId 写进 s_resetRun 再调这里
            uint32 runId = 0;
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                auto it = s_resetRun.find(guid);
                if (it != s_resetRun.end())
                    runId = it->second;
            }

            BotMem* m = Mem(guid);

            m->planId = 0;
            m->planStep = 0;
            m->planTarget = ObjectGuid();
            m->burstRounds = 0;
            m->burstUntil = 0;
            m->lastBurst = 0;
            m->manaSpent = 0;
            m->manaCounts.clear();
            m->lastManaSpent = 0;
            m->lastArcLog = 0;
            m->lastFillLog = 0;
            m->lastThreatLog = 0;
            // [2026-11-01 站长口径] A. per-spell 伤害账本：新一轮从零记 —— `dmgSeenAt=0` 会让下一次
            //   `DmgSync()` 只对齐基线（不归因），所以上一轮的尾巴绝不会算进这一轮。
            m->dmgBySpell.clear();
            m->hitsBySpell.clear();
            m->dmgUnattributed = 0;
            m->dmgSoft = 0;
            m->dmgSoftMaxGap = 0;
            m->dmgExpect.clear();
            m->dmgSeenAt = 0;
            m->dmgSeenTotal = 0;
            m->dmgSeenMelee = 0;
            m->lastDmgLog = 0;
            // [2026-11-01 站长口径] B. [DPSFSM-NEAR] 的 10 秒节流也跨轮清零
            m->lastNearLog = 0;
            m->state = State::Idle;
            m->holdThisTick = false;
            // 诊断窗口计数一并归零：这样每一轮的 [DPSFSM-ARC] 只报**本轮**的 holds/casts
            //   （只影响日志，不影响任何决策；上一轮的窗口计数留着反而会把验收数字算串）。
            m->arcHolds = 0;
            m->arcCasts = 0;
            m->arcBranch = '?';
            // [2026-11-20 站长口径] 奥法 3+3 的阶段机同样跨轮清零：上一轮停在 stage=2 时，
            //   新一轮开局会"少一发奥冲就直接打飞弹"（或反过来永远打不出飞弹），必须清干净。
            // [2026-11-01 站长口径] 术士·毁灭：交战计时与碎裂"每场一次"必须跨轮清零，
            //   否则上一轮的 engagedAt 会让 shatter_min_engage_ms 在开局就立刻满足（等于开局就交碎裂）。
            m->engagedAt = 0;
            m->shatterUsed = false;
            m->lastWarlockLog = 0;
            m->dotTarget = ObjectGuid();
            m->dotPrevAt = 0;
            m->dotLastLifeSec = -1;
            // [2026-11-01 站长口径] 痛苦/恶魔：多目标铺场计数与"宠物在场计时"必须跨轮清零 ——
            //   上一轮的 wlMulti 会让新一轮的日志继续报旧的 multi 值，demoPetAt 更是直接骗过
            //   "不是刚召唤的"那一道门（重开一轮 = 干净开局，宠物还没召）。
            m->wlDots = 0;
            m->wlMulti = 1;
            m->demoPetAt = 0;
            // [2026-11-01 站长口径] 法师·火法：火球计数 / 灼烧记账 / 爆发轮次必须跨轮清零 ——
            //   否则上一轮已经开过起手轮（fireBurstDone & 1），下一轮的起手爆发直接哑掉；
            //   火球计数也会带着上一轮的尾巴，开局就补灼烧。
            //   **保留** `fireScorchSeen`（"有没有强化灼烧天赋"是静态事实，与 ids/flags 同类）。
            m->fireFbSinceScorch = 0;
            m->fireScorchTries = 0;
            m->fireScorchPending = false;
            m->fireScorchBefore = 0;
            m->fireScorchForce = false;
            m->fireScorchResent = false;
            m->fireFlameToggle = 0;
            m->fireBurstDone = 0;
            m->fireBurstRound = 0;
            m->lastFireLog = 0;
            // [2026-11-01 站长口径] 惩戒骑：平砍计数/舞次数/交战计时/爆发窗口/审判补印都必须跨轮清零 ——
            //   否则上一轮的 retSwings 会让新一轮开局就在窗口里"到点必舞"，
            //   retEngagedAt 也会让 fight_length_est 的"稍等"判据直接当成已经等够。
            m->lastRetLog = 0;
            m->retSwings = 0;
            m->retTwistCount = 0;
            m->retPrevSwingMs = -1;
            m->retEngagedAt = 0;
            m->retBurstUntil = 0;
            m->retNeedSeal = false;
            m->retRestoreSeal = false;
            m->retTarget = ObjectGuid();
            // [2026-11-01 站长口径] 萨满：图腾账本必须跨轮清零 —— 上一轮的 totemEntry/totemExpireAt
            //   会让新一轮开局"以为图腾还在"（假人重开后 bot 往往已被挪回原点，旧账本直接骗自己）。
            //   清掉账本 = 新一轮的第一件事就是重铺图腾（这正是干净开局该有的样子）。
            for (int i = 0; i < MAX_TOTEM_SLOT; ++i)
            {
                m->totemCastAt[i] = 0;
                m->totemEntry[i] = 0;
                m->totemExpireAt[i] = 0;
                for (int k = 0; k < 3; ++k)
                    m->totemPos[i][k] = 0.0f;
            }
            m->shTotemThreatAt = 0;
            m->shTotemThreatMap = m->shTotemThreatInstance = 0;
            m->shFearFoe = m->shFearCasting = m->shSpellFoe = false;
            m->shEarthRescue = m->shFireBurst = false;
            m->twistPhase = 0;
            m->twistNextAt = 0;
            m->lastShLog = 0;
            m->lastShDiag = 0;
            m->shClOk = false;
            m->shLightningShield = 0;
            m->lsCastAt = 0;
            m->shEarthShocks = 0;
            m->shTotemCasts = 0;
            m->shPrepCasts = 0;
            // [2026-11-02 站长口径] 全职业准备（TickPrep）的记账也跨轮清零：
            //   上一轮的失败退避/日志节流不能把新一轮的前几秒堵住。
            m->prepCasts = 0;
            m->prepFailAt.clear();
            m->prepSkipLogAt.clear();
            m->prepFails.clear();      // "连续 3 次放弃"只到本场结束：新一轮重新给机会
            m->shAoeNova = false;
            m->shTarget = ObjectGuid();
            m->shEngagedAt = 0;
            m->wfIcdMs = -1;
            m->wfLastProcAt = 0;
            m->wfProcs = 0;
            m->wfReadyPrev = true;
            // [2026-11-01 站长口径] 牧师·暗影：**时间轮的拍钟必须跨轮清零** ——
            //   否则上一轮的 spBeatAt 停在几十秒前，新一轮第一次进 ShadowAdvanceBeat 会看到
            //   "已经过了很多拍"（虽然那里做了不补拍的对齐，但拍号/撞车间隔仍然带着旧相位）；
            //   spMbReadyAt 更直接：会让新一轮开局就"心爆已就绪"，前视窗口整体错位。
            m->lastPriestLog = 0;
            m->spBeat = 0;
            m->spBeatAt = 0;
            m->spMbReadyAt = 0;
            m->spWheelBeat = -1;
            m->spDots = 0;
            m->spBeatAct = "-";
            // [2026-11-01 站长口径] 通用层 `ids` 体检的节流也跨轮清零：新一轮 respec 之后
            //   第一条询问就该立刻体检，别被上一轮的 5 秒窗口拖住。
            m->idsCheckedAt = 0;
            m->idsCursor = 0;
            m->idsNegAt = 0;
            m->holdIntent = nullptr;
            m->spDiagAt = 0;
            // [2026-11-01 站长口径] 德鲁伊：**能量跳相位必须跨轮清零** ——
            //   上一轮的 drTickAt 停在哪里都是旧的相位，新一轮如果接着算，第一手就会按错误的
            //   "距下一跳"去等/去变身（实测会让开局 1~2 秒空转）。能量读数也要重置，否则
            //   第一 tick 的增量会被当成一次假跳。`drFuror` 是静态天赋事实，保留（与 ids/flags 同类）。
            m->drTickAt = 0;
            m->drTickPeriod = 2000;
            m->drEnergyPrev = -1;
            m->drShifts = 0;
            m->drLastLog = 0;
            m->drShiftAt = 0;
            m->drTarget = ObjectGuid();
            m->drEngagedAt = 0;
            // [2026-11-01 站长口径] B. 猫德回蓝计数同样跨轮清零（A/B 要的是**本轮**的 potion/innerv）
            m->drPotions = 0;
            m->drInnervates = 0;
            // [2026-11-01 站长口径] 治疗侧：速率窗口/待结算治疗/统计也必须跨轮清零 ——
            //   上一轮的 healWatch 会把"还在流血"的旧斜率带进来（预读会凭空提前），
            //   统计不清则 [DPSFSM-HPS] 的第一条窗口把上一轮的数字算进这一轮。
            m->healWatch.clear();
            m->healPending = HealPending();
            m->healCasts = m->healEff = m->healTheory = m->healOver = 0;
            m->hpsWinStart = 0;
            m->hpsWinEff = m->hpsWinTheory = m->hpsWinOver = m->hpsWinCasts = 0;
            m->lastHealLog = 0;
            m->lastHpsLog = 0;
            m->healTargetGuid = 0;
            // [2026-11-01 站长口径] 奶德 HoT 记忆同样跨轮清零（三花/补花次数不能带进下一轮）
            m->hotLastLog = 0;
            m->hotRolls = 0;
            m->hotTgt = 0;
            m->hotNsUsed = 0;
            m->healTankHotAt = 0;
            // [2026-11-08] 开场预读/宠物收手状态跨轮清零（否则上一轮的 pull 会让新一轮
            //   在还没接战时就先读一发）。
            m->healOpeningPatient = ObjectGuid();
            m->healOpeningEnemy = ObjectGuid();
            m->healOpeningAt = 0;
            m->healOpeningLastSeen = 0;
            m->healOpeningPhase = 0;
            m->healOpeningUsedPhase = 0;
            m->healOpeningCancelAt = 0;
            m->healOpeningLogged = false;
            // Pet hold ownership survives scenario reset until Refresh restores it.
            std::string name;
            if (!sObjectMgr.GetPlayerNameByGUID(ObjectGuid(HIGHGUID_PLAYER, guid), name) || name.empty())
                name = "guid=" + std::to_string(guid);
            sLog.outError("[DPSFSM-RESET] %s runId=%u", name.c_str(), runId);
        }

        void SetScenarioTargets(uint32 guid, std::vector<ObjectGuid> const& targets, uint32 runId)
        {
            // [2026-11-01 站长口径] runId 变化 = 新一轮 ⇒ 清掉上一轮残留的 FSM 记忆。
            //   同一 runId 的重复登记（SpawnDummies / TickDummies 都会调）**不重置**：
            //   tick 内被反复清空的话 planStep/burstUntil 永远长不出来。
            bool newRun = false;
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                auto it = s_resetRun.find(guid);
                newRun = (it == s_resetRun.end() || it->second != runId);
                if (newRun)
                    s_resetRun[guid] = runId;

                if (targets.empty())
                {
                    s_scenarioTargets.erase(guid);
                    s_scenarioRun.erase(guid);
                }
                else
                {
                    s_scenarioTargets[guid] = std::set<ObjectGuid>(targets.begin(), targets.end());
                    s_scenarioRun[guid] = runId;
                }
            }
            if (newRun)
                ResetScenarioState(guid);
        }

        void ClearScenarioTargets(uint32 guid, uint32 runId)
        {
            bool cleared = false;
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                auto it = s_scenarioRun.find(guid);
                if (it == s_scenarioRun.end())
                    return;
                if (runId && it->second != runId)
                    return;      // 这条是新一轮登记的，别动
                s_scenarioTargets.erase(guid);
                s_scenarioRun.erase(guid);
                cleared = true;
            }
            // [2026-11-01 站长口径] **轮末一条 [DPSFSM-DMG]**（`final=1`，供脚本抓真实占比）。
            //   这里是一轮结束**唯一稳定**的收尾点（SimScenario 每轮收尾都会调一次），放在
            //   `s_disabledMutex` 之外：DmgLogLines 要查 SpellEntry / sObjectMgr，不该持着锁做。
            if (!cleared)
                return;
            BotMem* m = Mem(guid);
            if (!m || m->mode != int(DecisionMode::Fsm))
                return;
            if (m->dmgBySpell.empty() && !m->dmgUnattributed)
                return;
            std::string who;
            if (!sObjectMgr.GetPlayerNameByGUID(ObjectGuid(HIGHGUID_PLAYER, guid), who) || who.empty())
                who = "guid=" + std::to_string(guid);
            DmgLogLines(m, who.c_str(), true);
        }

        // [2026-11-01 站长口径] A. **准备窗口**（`prep_seconds`）：见 DpsFsm.h 的说明。
        //   只在 SimScenario 里登记；副本/现有测法不登记 ⇒ 恒空 ⇒ 行为不变。
        //   另外这四行刻意放在 `s_disabledMutex` 之外：它们只做一次 map 读写，不进 Mem()。
        void SetScenarioPrep(uint32 guid, uint32 untilMs)
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            if (!untilMs)
                s_scenarioPrep.erase(guid);
            else
                s_scenarioPrep[guid] = untilMs;
        }

        void ClearScenarioPrep(uint32 guid)
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            s_scenarioPrep.erase(guid);
        }

        bool InScenarioPrep(uint32 guid, uint32& untilMs)
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            auto it = s_scenarioPrep.find(guid);
            if (it == s_scenarioPrep.end())
                return false;
            untilMs = it->second;
            return true;
        }

        // [2026-11-01 站长口径] 治疗场景的目标分配：见 DpsFsm.h → SetScenarioHealTargets()。
        //   runId 变化 = 新一轮 ⇒ 清掉上一轮残留的速率窗口/统计（同一局的重复登记不清）。
        void SetScenarioHealTargets(uint32 healerGuid, std::vector<ObjectGuid> const& healTargets,
                                    uint32 mainTankGuid, uint32 runId)
        {
            bool newRun = false;
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                auto it = s_healRun.find(healerGuid);
                newRun = (it == s_healRun.end() || it->second != runId);
                s_healRun[healerGuid] = runId;
                if (healTargets.empty())
                {
                    s_healTargets.erase(healerGuid);
                    s_healTank.erase(healerGuid);
                }
                else
                {
                    s_healTargets[healerGuid] = std::set<ObjectGuid>(healTargets.begin(), healTargets.end());
                    s_healTank[healerGuid] = mainTankGuid;
                }
            }
            if (newRun)
            {
                BotMem* m = Mem(healerGuid);
                m->healWatch.clear();
                m->healPending = HealPending();
                m->healCasts = m->healEff = m->healTheory = m->healOver = 0;
                m->hpsWinStart = 0;
                m->hpsWinEff = m->hpsWinTheory = m->hpsWinOver = m->hpsWinCasts = 0;
                m->lastHealLog = 0;
                m->lastHpsLog = 0;
                m->hotLastLog = 0;
                m->hotRolls = 0;
                m->hotTgt = 0;
                m->hotNsUsed = 0;
                m->healTankHotAt = 0;
                m->healOpeningPatient = ObjectGuid();
                m->healOpeningEnemy = ObjectGuid();
                m->healOpeningAt = 0;
                m->healOpeningLastSeen = 0;
                m->healOpeningPhase = 0;
                m->healOpeningUsedPhase = 0;
                m->healOpeningCancelAt = 0;
                m->healOpeningLogged = false;
                // Outstanding pet hold ownership is restored by the common refresh.
            }
        }

        void ClearScenarioHealTargets(uint32 healerGuid, uint32 runId)
        {
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                auto it = s_healRun.find(healerGuid);
                if (it == s_healRun.end())
                    return;
                if (runId && it->second != runId)
                    return;
                s_healTargets.erase(healerGuid);
                s_healTank.erase(healerGuid);
                s_healRun.erase(healerGuid);
            }
            // [2026-11-01 站长口径] 收尾汇总：把**本轮 HealCore 自己的账**打一条，验收/报告直接取它。
            //   为什么不只用核心的 `botHealingDone`：HoT（恢复）的跳治疗、以及过疗，
            //   两套口径不完全一致；这里给的是"本状态机算出来的理论量/估算有效量/溢出"。
            //   放在锁外：`Mem()` 自己拿 s_memMutex，别把两把锁叠在一起（避免将来加出死锁）。
            BotMem* m = Mem(healerGuid);
            if (!m)
                return;
            std::string name;
            if (!sObjectMgr.GetPlayerNameByGUID(ObjectGuid(HIGHGUID_PLAYER, healerGuid), name) || name.empty())
                name = "guid=" + std::to_string(healerGuid);
            double const overPct = m->healTheory
                ? 100.0 * double(m->healOver) / double(m->healTheory) : 0.0;
            sLog.outError("[DPSFSM-HEAL-ESTIMATE-SUM] %s casts=%u heal=%u eff=%u over=%u overheal=%.0f%% runId=%u",
                name.c_str(), m->healCasts, m->healTheory, m->healEff, m->healOver, overPct, runId);
        }

        int PackCount(Player* bot, float range)
        {
            if (!bot || !bot->GetPlayerbotAI())
                return 0;
            return CountHostilesNear(bot->GetPlayerbotAI(), bot, range);
        }

        // [2026-11-01 站长口径] 坦克场景标记：见 DpsFsm.h → SetScenarioTank()。
        //   只影响 `Tick()` 的派发（熊德"这一轮按坦克图跑"），不动任何技能表/阈值。
        //   ⚠ 开局把**上一轮的坦克计数器/受伤速率窗口**清干净（`s_mem` 是 per-guid 常驻的）：
        //     不清的话 `fsmTaunts`/`pickups` 会跨轮累加，报告里就分不清"这一轮嘲讽了几次"
        //     （实测第 3 轮开局就显示 fsmTaunts=4，那其实是前两轮的总和）。
        void SetScenarioTank(uint32 guid, bool on)
        {
            {
                std::lock_guard<std::mutex> lock(s_disabledMutex);
                if (on)
                    s_scenarioTank.insert(guid);
                else
                    s_scenarioTank.erase(guid);
            }
            if (!on)
                return;
            // 只在锁外拿 Mem()（它自己拿 s_memMutex，别把两把锁叠在一起）
            BotMem* m = Mem(guid);
            if (!m)
                return;
            m->tankTaunts = 0;
            m->tankPickups = 0;
            m->tankSurvivals = 0;
            // [2026-11-01 站长口径·防护骑] 嘲讽**来源**计数同样是"这一轮的"，必须一起清零 ——
            //   否则 `[TANK-TEST-DIAG]` 的 `tauntsrc=rd:N` 是跨轮累加（实测 mode=3 那两轮还在报
            //   前两轮防骑的 rd:2，分不清本轮到底嘲讽了几次、用哪种）。
            m->tankTauntRd = 0;
            m->tankTauntRdDir = 0;
            m->tankTauntRdHelp = 0;
            m->tankTauntReck = 0;
            m->tankLastTauntSrc = "none";
            m->tankHpAt = 0;
            m->tankHp = 0;
            m->tankDmgRate = 0.0f;
            m->tankLastLog = 0;
        }

        bool IsScenarioTank(uint32 guid)
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            return s_scenarioTank.count(guid) != 0;
        }

        void ClearScenarioTank(uint32 guid)
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            s_scenarioTank.erase(guid);
        }

        // [2026-11-01 站长口径] 坦克验收计数：见 DpsFsm.h → GetTankStats()。
        //   放在这里（而不是 SimScenario 侧自己数）是因为"真的放出去了"只有 FSM 知道
        //   （施法被拒、CD 未好都不算）。
        void GetTankStats(uint32 guid, TankStats& out)
        {
            std::lock_guard<std::mutex> lock(s_memMutex);
            auto it = s_mem.find(guid);
            if (it == s_mem.end() || !it->second)
                return;
            out.taunts = it->second->tankTaunts;
            out.pickups = it->second->tankPickups;
            out.survivals = it->second->tankSurvivals;
            out.tauntRd = it->second->tankTauntRd;
            out.tauntRdDirect = it->second->tankTauntRdDir;
            out.tauntRdHelp = it->second->tankTauntRdHelp;
            out.tauntReck = it->second->tankTauntReck;
        }

        // [2026-10-29 实测] 只按策略名判专精会错：随机 bot 身上同时挂着好几套策略
        //   （druid 判成 restoration、fury 战士其实没学嗜血），于是状态机拿错技能表。
        //   改成**先按天赋技能判**（学会了才有的技能名），判不出来再用策略名兜底。
        Spec DetectSpecByTalents(PlayerbotAI* ai, BotMem* m);

        Spec DetectSpecByTalents(PlayerbotAI* ai, BotMem* m)
        {
            return DetectSpecByTalentsImpl(ai, m);
        }

        Spec DetectSpec(PlayerbotAI* ai)
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot)
                return Spec::Unknown;

            struct Entry { char const* strategy; Spec spec; };
            static Entry const mage[] = { { "fire", Spec::Fire }, { "arcane", Spec::Arcane }, { "frost", Spec::Frost } };
            static Entry const warrior[] = { { "fury", Spec::Fury }, { "arms", Spec::Arms }, { "protection", Spec::Protection } };
            static Entry const rogue[] = { { "assassination", Spec::Assassination }, { "subtlety", Spec::Subtlety }, { "combat", Spec::Combat } };
            static Entry const hunter[] = { { "beast mastery", Spec::BeastMastery }, { "marksmanship", Spec::Marksmanship }, { "survival", Spec::Survival } };
            static Entry const warlock[] = { { "affliction", Spec::Affliction }, { "demonology", Spec::Demonology }, { "destruction", Spec::Destruction } };
            static Entry const shaman[] = { { "enhancement", Spec::Enhancement }, { "elemental", Spec::Elemental }, { "restoration", Spec::Restoration } };
            static Entry const druid[] = { { "feral", Spec::Feral }, { "balance", Spec::Balance }, { "restoration", Spec::Restoration } };
            static Entry const paladin[] = { { "retribution", Spec::Retribution }, { "protection", Spec::Protection }, { "holy", Spec::Holy } };
            static Entry const priest[] = { { "shadow", Spec::Shadow }, { "discipline", Spec::Discipline }, { "holy", Spec::Holy } };

            Entry const* table = nullptr;
            size_t count = 0;
            switch (bot->getClass())
            {
                case CLASS_MAGE:    table = mage;    count = 3; break;
                case CLASS_WARRIOR: table = warrior; count = 3; break;
                case CLASS_ROGUE:   table = rogue;   count = 3; break;
                case CLASS_HUNTER:  table = hunter;  count = 3; break;
                case CLASS_WARLOCK: table = warlock; count = 3; break;
                case CLASS_SHAMAN:  table = shaman;  count = 3; break;
                case CLASS_DRUID:   table = druid;   count = 3; break;
                case CLASS_PALADIN: table = paladin; count = 3; break;
                case CLASS_PRIEST:  table = priest;  count = 3; break;
                default: return Spec::Unknown;
            }

            // [2026-10-29 实测] 优先级：①只开了一个专精策略 ⇒ 就是它（假人场景会强制成唯一一个，
            //   否则 "holy 天赋的圣骑士" 会被天赋判定带偏，整场不放技能）；
            //   ②天赋标志技能；③开着的第一个专精策略；④职业默认单体循环。
            int enabled = 0;
            Spec onlyEnabled = Spec::Unknown;
            for (size_t i = 0; i < count; ++i)
            {
                if (ai->HasStrategy(table[i].strategy, BotState::BOT_STATE_COMBAT)
                    || ai->HasStrategy(table[i].strategy, BotState::BOT_STATE_NON_COMBAT))
                {
                    ++enabled;
                    onlyEnabled = table[i].spec;
                }
            }
            if (enabled == 1)
                return onlyEnabled;

            Spec const byTalent = DetectSpecByTalents(ai, Mem(bot->GetGUIDLow()));
            if (byTalent != Spec::Unknown)
                return byTalent;

            if (enabled > 1)
                return onlyEnabled;
            // [2026-10-29 实测] 随机 bot 天赋随机，很多人点不出"标志技能"（术士没痛苦无常、
            //   牧师没暗影形态）。这时别什么都不做：按职业给一套只用基础技能的通用单体循环。
            switch (bot->getClass())
            {
                case CLASS_MAGE:    return Spec::Fire;
                case CLASS_WARRIOR: return Spec::Arms;
                case CLASS_ROGUE:   return Spec::Combat;
                case CLASS_HUNTER:  return Spec::BeastMastery;
                case CLASS_WARLOCK: return Spec::Affliction;
                case CLASS_SHAMAN:  return Spec::Enhancement;
                case CLASS_DRUID:   return Spec::Feral;
                case CLASS_PALADIN: return Spec::Retribution;
                case CLASS_PRIEST:  return Spec::Shadow;
                default: break;
            }
            return Spec::Unknown;
        }

        // [2026-10-30 站长口径] 职业=技能空间、专精=策略；实现见 DpsPolicy.inc（纯文本包含，便于与旧处理器 A/B）
    // [2026-10-30] 顺序很重要：DpsValue 必须在 DpsPolicy 之前包含（表内打分调用 dpsvalue::ValueOfId）
#include "playerbot/strategy/DpsValue.inc"
    bool DrPowerShiftForPolicy(PlayerbotAI* ai, BotMem* m, Snapshot& s);
#include "playerbot/strategy/DpsPolicy.inc"




    // [2026-10-30 站长口径] **所有物理近战输出都要找背**（找背是站位问题，跟具体技能无关）；
    //   但"找背"不等于一直调位置：站到背后之后就尽量不动（走动会打断挥击，实测平砍 78→54）。
    bool NeedsBehind(Player* bot)
    {
        if (!bot || partypos::CastCoverActive(bot) || aurahazard::Active(bot))
            return false;
        PlayerbotAI* const ai = bot->GetPlayerbotAI();
        if (!ai || PlayerbotAI::IsHeal(bot) || ai->IsTank(bot) || !ai->IsMelee(bot))
            return false;
        switch (bot->getClass())
        {
            case CLASS_WARRIOR:
            case CLASS_ROGUE:
            case CLASS_PALADIN:
            case CLASS_SHAMAN:
            case CLASS_DRUID:
                return true;
            default:
                return false;
        }
    }

    // [2026-11-08 仇恨门] 停掉"已经有"的本体挥砍 + 宠物攻击 + 敌对读条，保留目标。
    //   实现在本文件前半段（匿名 namespace）的 `SuspendUnitOffense()`；这里只负责"本体 + 宠物"。
    bool SuspendOffense(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive())
            return false;

        // Passive reaction alone does not stop an existing victim or spell list.
        // Pause actions and AI combat execution; keep the owner's chosen reaction.
        Pet* pet = bot->GetPet();
        BotMem* m = Mem(bot->GetGUIDLow());
        if (m)
        {
            uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            m->offenseSuspendAt = now;
            if (pet && pet->AI())
            {
                if (!m->offensePetStateSaved || m->offensePetGuid != pet->GetObjectGuid())
                {
                    m->offensePetGuid = pet->GetObjectGuid();
                    m->offensePetStatePrev = uint8((pet->HasActionsDisabled() ? 1 : 0)
                        | (pet->AI()->GetCombatScriptStatus() ? 2 : 0));
                    m->offensePetStateSaved = true;
                }
                if (!pet->HasActionsDisabled())
                    pet->SetModeFlags(PetModeFlags(uint32(pet->GetModeFlags()) | uint32(PET_MODE_DISABLE_ACTIONS)));
                pet->AI()->SetCombatScriptStatus(true);
            }
        }

        bool did = SuspendUnitOffense(bot);
        if (pet)
            did = SuspendUnitOffense(pet) || did;
        return did;
    }

    // [2026-11-08] 仇恨门收手的恢复点：每 tick 在 TickInner 最前面调用。
    // 1.5 秒无刷新后，按宠物GUID撤销本次动作限制；PlayerbotAI也会在legacy模式调用。
    // 宠物反应状态保持不变，外部原有的动作限制也保持不变。
    void RefreshOffenseSuspension(Player* bot)
    {
        if (!bot || !bot->IsInWorld())
            return;
        // Refresh also runs with the FSM disabled; do not allocate a BotMem for
        // legacy bots which have never needed to suspend their attacks.
        BotMem* m = nullptr;
        {
            std::lock_guard<std::mutex> lock(s_memMutex);
            auto const it = s_mem.find(bot->GetGUIDLow());
            if (it == s_mem.end())
                return;
            m = it->second.get();
        }
        if (!m || !m->offenseSuspendAt)
            return;
        uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        if (WorldTimer::getMSTimeDiff(m->offenseSuspendAt, now) < 1500)
            return;
        if (m->offensePetStateSaved)
        {
            Pet* pet = bot->GetPet();
            if (!pet)                         // A temporarily unavailable pet may return.
                return;
            if (pet->GetObjectGuid() == m->offensePetGuid)
            {
                if (!(m->offensePetStatePrev & 1))
                    pet->SetModeFlags(PetModeFlags(uint32(pet->GetModeFlags()) & ~uint32(PET_MODE_DISABLE_ACTIONS)));
                if (pet->AI() && !(m->offensePetStatePrev & 2))
                    pet->AI()->SetCombatScriptStatus(false);
            }
            m->offensePetStateSaved = false;
            m->offensePetStatePrev = 0;
            m->offensePetGuid = ObjectGuid();
        }
        m->offenseSuspendAt = 0;
    }

    bool OwnsCurrentHealCast(Player* bot)
    {
        if (!bot || !bot->IsInWorld()) return false;
        BotMem* m = Mem(bot->GetGUIDLow());
        if (!m || !m->healPending.active) return false;
        Spell* cur = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        Unit* patient = cur ? cur->m_targets.getUnitTarget() : nullptr;
        return cur && cur->m_spellInfo && cur->m_spellInfo->Id == m->healPending.spellId
            && patient && patient->GetObjectGuid() == m->healPending.tgt;
    }

    bool IsOpeningHealCast(Player* bot)
    {
        if (!bot || !bot->IsInWorld())
            return false;
        BotMem* m = Mem(bot->GetGUIDLow());
        if (!m || !m->healPending.active || !m->healPending.opening)
            return false;
        Spell* cur = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        Unit* patient = cur ? cur->m_targets.getUnitTarget() : nullptr;
        return cur && cur->m_spellInfo && cur->m_spellInfo->Id == m->healPending.spellId
            && patient && patient->GetObjectGuid() == m->healPending.tgt;
    }

    // [2026-10-30 诊断] 引擎这一 tick 真的跑了 ⇒ 计数（对比 policy=0/1 时引擎被让位的比例）
    void InvalidateSpecialization(uint32 guid)
    {
        // The caller owns this idle bot's update context. Keep the allocation stable
        // for readers; unlike ResetScenarioState this also forgets ids/flags/pet data.
        std::lock_guard<std::mutex> lock(s_memMutex);
        auto it = s_mem.find(guid);
        if (it != s_mem.end() && it->second)
        {
            // Talent/strategy invalidation must not orphan live pet restrictions.
            BotMem replacement;
            replacement.guid = guid;
            replacement.offenseSuspendAt = it->second->offenseSuspendAt;
            replacement.offensePetStateSaved = it->second->offensePetStateSaved;
            replacement.offensePetStatePrev = it->second->offensePetStatePrev;
            replacement.offensePetGuid = it->second->offensePetGuid;
            *it->second = std::move(replacement);
        }
    }

    void NoteEngineRun(uint32 guid)
    {
        std::lock_guard<std::mutex> lock(s_memMutex);
        auto it = s_mem.find(guid);
        if (it != s_mem.end())
            ++it->second->engRuns;
    }

    // ==========================================================================
    // [2026-10-31 S2] 冰法状态图（试点，mode=5 才用；其它专精仍走原路径）
    //   图见 dev/DESIGN_dps_fsm_graphs.md §2.1
    //   规矩：① 状态只决定"用哪张动作表"，不直接施法；
    //         ② 转移条件只读 Snapshot + TP 参数，不读世界、不打日志；
    //         ③ 没放出去就 return false，把走位/追击交回引擎（共同作用，不是抢活）。
    // ==========================================================================
    // ==========================================================================
    // [2026-10-31 站长口径] 仇恨从"二元门"改成**三档**。
    //   旧 ThreatLead() 只有"等/不等"两态，卡在中间态时只能二选一：要么白等一整轮（DPS 掉），
    //   要么一上来就开爆发把仇恨抢过来（怪转头咬法师）。三档把中间态单列出来：
    //     Open      —— 全力打：开爆发、冰锥这类高威胁牌都能用；
    //     Throttle  —— 照常打（寒冰箭/魔爆/暴风雪这类低威胁填充），但**不开爆发、不用高威胁牌**；
    //     Wait      —— 等坦克把仇恨拉开：Maintain 里用 Hold（不施法，引擎也不许动）。
    //   阈值是**坦克威胁的倍数**，全部走 TP()：threat_open 默认 0.9、threat_floor 默认 0.7
    //   （0.9 意味着"我快追平坦克了"才放开全力，0.7 以上算中间态）。
    //   ⚠️ 没有坦克（假人）或状态机独占（SkipEngine）⇒ **恒 Open**：之前 WaitingForTankThreat
    //      在假人里恒真，和引擎互相推诿把 bot 卡死（实测 1/3 轮次有目标却 0 施法 0 伤害）。
    // ==========================================================================
    enum class ThreatLevel { Wait, Throttle, Open };

    char const* ThreatLevelName(ThreatLevel l)
    {
        switch (l)
        {
            case ThreatLevel::Wait:     return "wait";
            case ThreatLevel::Throttle: return "throttle";
            case ThreatLevel::Open:     return "open";
        }
        return "?";
    }

    ThreatLevel EvalThreat(BotMem* m, Snapshot& s)
    {
        ThreatLevel level;

        // [2026-10-31 修正] 方向搞反过一次：**威胁越高越该收手**，不是越低。
        //   旧写法是 myThreat < 0.7*tank ⇒ Wait（越安全越不打），组队里会永久空转 —— 已改。
        //   新语义：danger（≥95% 坦克威胁）⇒ 等坦克拉开；throttle（≥80%）⇒ 收高威胁牌；否则放开打。
        //   进入 Wait 后因为自己不再产生威胁、坦克继续涨，比值必然回落 ⇒ 会自己退出，不会死锁。
        bool const inDungeon = s.bot->GetMap()
            && (s.bot->GetMap()->IsDungeon() || s.bot->GetMap()->IsRaid());

        if (!s.tankAlive || !inDungeon || dpsfsm::SkipEngine(s.bot->GetGUIDLow())
            || !AttackAction::ShouldControlThreat(s.bot->GetPlayerbotAI(), s.bot, s.target))
        {
            // 无需控制仇恨的目标可以直接输出。
            level = ThreatLevel::Open;
        }
        else if (s.tankThreat <= 0.0f)
        {
            level = ThreatLevel::Open;          // 坦克还没建立仇恨，无法判断 ⇒ 先放开
        }
        else if (s.myThreat >= s.tankThreat * float(TP(m, "threat_danger", 0.95)))
        {
            level = ThreatLevel::Wait;          // 快 OT：停手等坦克拉开（会自己退出）
        }
        else if (s.myThreat >= s.tankThreat * float(TP(m, "threat_throttle", 0.80)))
        {
            level = ThreatLevel::Throttle;      // 中间态：打，但把高威胁牌收起来
        }
        else
        {
            level = ThreatLevel::Open;          // 离坦克还远：放开打
        }

        // [2026-11-08 站长口径·撤] **不豁免仇恨门**：原来这里让 priority>=5 的目标无视
        //   "快 OT 就停手"的判定，等于用优先级表绕过仇恨控制——这是错的。
        //   优先级只用于**选谁**（队伍集火目标），不能改变"能不能打"的仇恨判定。

        // [2026-10-31 站长口径] 诊断：每 10 秒一条（WorldTimer 节流，别每 tick 刷屏）。
        //   字段固定为 my / tank / tankAlive / level，方便脚本直接切。
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const nowSafe = nowMs ? nowMs : 1;
        if (!m->lastThreatLog || WorldTimer::getMSTimeDiff(m->lastThreatLog, nowSafe) >= 10000)
        {
            m->lastThreatLog = nowSafe;
            sLog.outError("[DPSFSM-THREAT] %s my=%.0f tank=%.0f tankAlive=%d level=%s",
                s.bot ? s.bot->GetName() : "-", s.myThreat, s.tankThreat,
                s.tankAlive ? 1 : 0, ThreatLevelName(level));
        }
        return level;
    }

    // [2026-10-31 站长口径] 冰法 Aoe 里**暴风雪已降级为可选**：只有
    //   ① 怪不在近身 aoe_melee_range 内（远程场景），或
    //   ② 被目标追着咬、且它身上还没有减速（chilled）—— 才值得用暴风雪（1 级，减速效果一样、蓝耗低）。
    //   `aoe_blizzard=0` 可整体关掉。
    bool AoeWantBlizzard(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (TP(m, "aoe_blizzard", 1.0) < 1.0 || s.dist < 15.0f)
            return false;
        if (s.dist > float(TP(m, "aoe_melee_range", 10.0)))
            return true;
        if (!s.target || s.target->GetVictim() != s.bot)
            return false;
        if (s.dist > float(TP(m, "aoe_slow_range", 15.0)))
            return false;
        return AuraStacks(ai, s.bot, m, "chilled", s.target) == 0;
    }

    // Share the talent-modified primary range with CorrectOffensivePosition.
    // A fixed 30-yard gate otherwise leaves ranged talents inside a dead band:
    // positioning is satisfied, while the rotation still declines to cast.
    char const* MagePrimarySpell(BotMem* m)
    {
        return m->spec == Spec::Fire ? "fireball"
            : (m->spec == Spec::Arcane ? "arcane blast" : "frostbolt");
    }

    float RangedDistance(Snapshot const& s)
    {
        return s.bot->GetDistance(s.target, true, DIST_CALC_COMBAT_REACH);
    }

    float MageCastRange(PlayerbotAI* ai, BotMem* m)
    {
        float range = 0.0f;
        if (ai->GetSpellRange(MagePrimarySpell(m), &range) && range > 0.0f)
            return range;
        return float(TP(m, "range_caster", 30.0));
    }

    bool FrostNeedsAoeSlow(BotMem* m, Snapshot& s)
    {
        if (!s.target || TP(m, "slow_role", -1.0) == 0.0
            || s.target->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED) < 0
            || !ScanSpellbookByName(s.bot, "Improved Blizzard"))
            return false;
        // Explicit slowing duty may cover the tank's pack. Automatic downranking
        // is only justified while this mage is actually being chased.
        return TP(m, "slow_role", -1.0) >= 1.0 || s.target->GetVictim() == s.bot;
    }

    State EvalFrost(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!s.target)                                     return State::Idle;

        // [2026-10-31 站长口径] 先保命：血太低先撤（风筝），不做"站桩换血"
        if (s.selfHp < float(TP(m, "flee_hp", 30.0)))
            return State::Flee;

        if (s.power < float(TP(m, "recover_enter", 8.0)))  return State::Recover;
        if (AoeCount30(s, m) >= AoEPack(m))                        return State::Aoe;

        // [2026-10-31 站长口径] 爆发 = 仇恨稳定后**立刻开**、早用早 CD（不再等目标血量低）。
        //   单 bot 用时间间隔当"CD 门"，`burst_interval` 可调（越小越激进）。
        //   假人场景没有仇恨（SkipEngine 为真），视为仇恨稳定。
        //   爆发窗口内（burst_window 秒）一直留在 Burst：一个 GCD 只放一个技能，
        //   "冰冷血脉 → 饰品 → 水元素 → 急冷"必须跨几个 tick 才放得完（否则只放得出第一手）。
        time_t const now = time(nullptr);
        if (now < m->burstUntil)
            return State::Burst;
        // [2026-10-31 站长口径] 爆发门换成三档里的 Open（原先是二元 ThreatLead）：
        //   只有"可以全力打"才开爆发；Throttle/Wait 一律不开（爆发牌本身全是高威胁）。
        if (EvalThreat(m, s) == ThreatLevel::Open
            && now - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0)))
            return State::Burst;

        if (RangedDistance(s) > MageCastRange(ai, m))                 return State::Approach;
        return State::Burn;
    }

    // [2026-10-31 站长口径] bool → 三态的小换算：动作放出去了=Acted，没放成=Decline（交回引擎）。
    //   Hold 只在真正"有意空着"的地方单独写，绝不靠这个换算顺手产生。
    inline ai::dpsfsm::TickResult FsmResult(bool acted)
    {
        return acted ? ai::dpsfsm::TickResult::Acted : ai::dpsfsm::TickResult::Decline;
    }

    ai::dpsfsm::TickResult TickFrostFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        State const st = EvalFrost(ai, m, s);
        // [2026-10-31 站长口径] 仇恨档位本 tick 只算一次，Aoe/Burst/Maintain 共用同一份判断
        //   （诊断日志在 EvalThreat 内部按 10 秒节流）。
        ThreatLevel const threat = EvalThreat(m, s);
        // [2026-10-31 站长口径] 急冷只在"第二轮及以后"：每进入一次 Burst 计一轮（不是每 tick）。
        //   进入时同时打点 lastBurst / 开 burstUntil 窗口，本轮爆发才能分几个 tick 依次放完。
        if (st == State::Burst && m->state != State::Burst)
        {
            ++m->burstRounds;
            m->lastBurst = time(nullptr);
            m->burstUntil = m->lastBurst + time_t(TP(m, "burst_window", 6.0));
        }
        m->state = st;

        switch (st)
        {
            case State::Recover:
                // [2026-10-31 站长口径] 有蓝职业通用：蓝缺口 > potion_mana_deficit(3000) 就先喝法力药水
                //   （瞬发、不打断输出），还缺再唤醒；都不行交回引擎喝水/魔杖。
                if (UseManaPotion(m, s))
                    return ai::dpsfsm::TickResult::Acted;
                if (TryCastSelf(ai, m, s, "evocation"))
                    return ai::dpsfsm::TickResult::Acted;
                return ai::dpsfsm::TickResult::Decline;   // 剩下的（喝水/魔杖）交回引擎

            case State::Flee:
                if (CastSelfCentered(ai, m, s, "frost nova"))
                    return ai::dpsfsm::TickResult::Acted;
                if (TryCastSelf(ai, m, s, "ice barrier"))
                    return ai::dpsfsm::TickResult::Acted;
                if (TryCastSelf(ai, m, s, "blink"))
                    return ai::dpsfsm::TickResult::Acted;
                return FsmResult(CastFirst(ai, m, s, { "ice lance" }));

            case State::Approach:
                return ai::dpsfsm::TickResult::Decline;   // 走位归引擎

            case State::Aoe:
            {
                // [2026-10-31 站长口径] 群伤也不能让宠物闲着：掉队/换目标就重新下令（每 tick 检查，
                //   10 秒一条 [DPSFSM-PET] 状态日志）
                CommandPetAttack(s);
                // 动作表：**魔爆术（近身、仇恨安全）→ 冰锥（近身且仇恨 Open）→ 暴风雪（可选）→ 冰枪/寒冰箭**。
                //   暴风雪用于远程群伤或减速；伤害用最高已学等级，低等级仅用于实际减速职责。
                //   不把全程低级引导当作伤害循环。
                // [2026-10-31 站长口径] 冰锥=高威胁牌，**只在 Open 档用**；Throttle/Wait 时改用
                //   魔爆术/暴风雪这类低威胁群伤 —— 仇恨没拉开时把冰锥砸下去，等于替坦克把怪拉过来。
                bool const threatOpen = (threat == ThreatLevel::Open);
                bool const inMelee = s.dist <= float(TP(m, "aoe_melee_range", 10.0));
                bool const wantBlizzard = AoeWantBlizzard(ai, m, s);
                uint32 const slowRank = uint32(TP(m, "aoe_slow_rank", 1.0) + 0.5);
                bool const slowing = FrostNeedsAoeSlow(m, s);
                uint32 const blizzardId = slowing
                    ? SpellIdAtRank(ai, m, "blizzard", slowRank ? slowRank : 1)
                    : SpellId(ai, s.bot, m, "blizzard", false);
                if (!m->aoeLogDone)
                {
                    m->aoeLogDone = true;
                    sLog.outError("[DPSFSM-AOE] %s inmelee=%d threatOk=%d threat=%s blizzard rank=%u id=%u use=%d pack30=%d dist=%.1f",
                        s.bot->GetName(), inMelee ? 1 : 0, threatOpen ? 1 : 0, ThreatLevelName(threat),
                        slowing ? (slowRank ? slowRank : 1) : 0, blizzardId, wantBlizzard ? 1 : 0, s.pack30, s.dist);
                }
                // 主力：魔爆术（近身群伤，仇恨安全）
                if (inMelee && TryCast(ai, m, s, "arcane explosion", nullptr))
                    return ai::dpsfsm::TickResult::Acted;
                // 冰锥：只在近身**且仇恨 Open**时用（Throttle/Wait 时容易抢坦的仇恨）
                if (inMelee && threatOpen && CastFirst(ai, m, s, { "cone of cold" }))
                    return ai::dpsfsm::TickResult::Acted;
                // Damage uses the highest learned Blizzard; rank 1 is reserved for actual slowing duty.
                if (wantBlizzard && blizzardId
                    && CastIdAt(ai, m, s, blizzardId, s.target->GetPositionX(),
                        s.target->GetPositionY(), s.target->GetPositionZ()))
                    return ai::dpsfsm::TickResult::Acted;
                if (!slowing && wantBlizzard && ScanSpellbookByName(s.bot, "Improved Blizzard"))
                {
                    uint32 const low = SpellIdAtRank(ai, m, "blizzard", slowRank ? slowRank : 1);
                    if (low && low != blizzardId && CastIdAt(ai, m, s, low,
                        s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ()))
                        return ai::dpsfsm::TickResult::Acted;
                }
                if (threat == ThreatLevel::Wait) return HoldWait(m, "threat-wait");
                if (s.moving && CastFirst(ai, m, s, { "ice lance" }))
                    return ai::dpsfsm::TickResult::Acted;
                return FsmResult(CastFirst(ai, m, s, { "frostbolt" }));
            }

            case State::Burst:
                // 早用早 CD：lastBurst/burstUntil 已在"进入 Burst"那一刻打点，这里不再每 tick 重置
                // [2026-10-31 站长口径] 无蓝职业（战/贼）的爆发消耗品 = 加速药水；有蓝的这里自动跳过
                if (UseHastePotion(m, s))
                    return ai::dpsfsm::TickResult::Acted;
                // [2026-10-31 站长口径] 爆发顺序（修正）：**水元素 → 饰品 → 冰冷血脉** → 急冷（第 2 轮起）→ 寒冰箭填充。
                //   水元素先出场才来得及打；饰品/冰脉放后面不浪费它们的持续时间。
                // 水元素走统一入口：没有宠物才召，失败留一条可区分的 [DPSFSM-PET] 诊断
                if (SummonPetIfNeeded(ai, m, s, "summon water elemental"))
                    return ai::dpsfsm::TickResult::Acted;
                if (TP(m, "burst_trinket", 1.0) >= 1.0 && UseTrinket(ai, m, s))
                    return ai::dpsfsm::TickResult::Acted;
                if (CastFirst(ai, m, s, { "icy veins" }))
                    return ai::dpsfsm::TickResult::Acted;
                {
                    int const snapRound = int(TP(m, "burst_cold_snap_round", 2.0));
                    if (m->burstRounds >= snapRound && CastFirst(ai, m, s, { "cold snap" }))
                        return ai::dpsfsm::TickResult::Acted;
                }
                return FsmResult(CastFirst(ai, m, s, { "frostbolt" }));

            case State::Burn:
                // [2026-10-31 站长口径] 单体常规输出每 tick 先确认宠物在咬当前目标
                //   （宠物掉队/换目标时要重新指令；宠物仇恨不算在 bot 头上，Wait 档也让它继续咬）。
                CommandPetAttack(s);
                // [2026-10-31 站长口径] Hold 的测试通路：`burn_hold=1` 时本 tick **有意空着**
                //   （用于验证 TickResult::Hold 真的能让引擎收手）。默认 0 ⇒ 行为与改造前一致。
                //   [2026-11-01 站长口径] 走 `HoldWait()` 登记：这是**明确的有意空着**，
                //   不能被 Tick() 的通用兜底降级（否则这个自检通路就失效了）。
                if (TP(m, "burn_hold", 0.0) >= 1.0)
                    return HoldWait(m, "burn_hold(test)");
                // [2026-10-31 站长口径] 仇恨 Wait 档（Maintain）：**不施法、也不让引擎动**。
                //   此时抢在坦克前面打，换来的是一只追着法师的怪（治疗多花蓝、坦克多花时间），
                //   就像把家门让给了对方；等一下让坦克把仇恨拉开，比多打一发寒冰箭划算。
                //   Throttle 档不 Hold：照常打低威胁填充（寒冰箭/冰枪），只是不开爆发、不用冰锥。
                //   [2026-11-01] 登记为有意等（仇恨纪律）；降级成 Decline 会让引擎按它自己的
                //   AttackAction 出手，抢在坦克前面 —— 这条是"有意等"而不是"没判清楚"。
                if (threat == ThreatLevel::Wait)
                    return HoldWait(m, "threat-wait");
                // 平稳核心：寒冰箭是**唯一填充**（节能施法时也照打寒冰箭，不插别的）；
                //   移动中读条会被取消 ⇒ 先试瞬发冰枪。
                if (TP(m, "burn_lance_moving", 1.0) >= 1.0 && s.moving
                    && CastFirst(ai, m, s, { "ice lance" }))
                    return ai::dpsfsm::TickResult::Acted;
                return FsmResult(CastFirst(ai, m, s, { "frostbolt" }));

            case State::Idle:
            default:
                break;
        }
        return FsmResult(CastFirst(ai, m, s, { "frostbolt" }));
    }

    // ==========================================================================
    // [2026-10-31 站长口径] 奥法状态图（mode=5 专用；legacy 的 `TickMage` 与 `DpsPolicy.inc`
    //   里的 3+3（`ExecuteArcane33` / planId=1）**一个字节都不动**）。
    //
    //   平稳核心 = **蓝量驱动**：
    //     蓝够（≥ `burn_mana`，默认 60%）= 无脑奥冲（叠层既加伤害也加耗蓝，这是"烧蓝换 DPS"）；
    //     蓝见底（< `burn_mana`）= 切 3+3：3 发奥冲把 8 秒 debuff 叠满 3 层 → 在窗口里塞寒冰箭
    //       （寒冰箭不吃奥冲的耗蓝加成）→ 卡 debuff 最后 `weave_margin`（默认 500ms）读下一发奥冲
    //       （这一发起手时还吃到 3 层的加速，落地时叠层已回落 ⇒ 高速低费，同时是下一轮的第一发）。
    //   爆发 = 奥强 → 冰脉（学会了才放）→ 全程奥冲连发；恢复 = 宝石 → 大蓝 → 唤醒。
    //
    //   复用 legacy 的现成口径（不重新发明）：
    //     · 叠层 debuff 是**独立 id 36032**，不在 30451 的 spell_chain 里（见 TickMage 的注释）；
    //     · 卡秒判据用 `GetSpellAuraHolder(36032)->GetAuraDuration()`（同 `ExecuteArcane33`）；
    //     · 读条时长用 `GetSpellCastTime(entry, bot)`（同 `Arcane33GroupScore` / `ExecuteArcane33`）。
    // ==========================================================================
    uint32 const kArcaneBlastDebuff = 36032;    // 奥术冲击的叠层 debuff（TBC 独立 id）

    // [2026-10-31 站长口径] 某个法术在**当前急速下**的实际读条毫秒数（奥法预算排程要用的那个数）。
    //   [2026-11-01 站长口径] **全部候选（含 frostbolt / scorch / 奥冲）统一走这一份**，不再分口径：
    //     ① `GetSpellCastTime(entry, bot)`（不传 Spell 对象）**不含** `SPELLMOD_CASTING_TIME`
    //        —— 改良寒冰箭 −0.5 秒这类天赋修正只有核心带 Spell 对象时才套得上，所以自动值会偏高
    //        （实测寒冰箭 3000ms，真实 2500ms）⇒ 这里直接调 `Player::ApplySpellMod`
    //        （与 `GetSpellCastTime` 内部同一个函数、同一条判据，`finalUse=false` 不消耗一次性充能）；
    //     ② 再乘 `UNIT_MOD_CAST_SPEED`（冰脉/饰品/英勇走这个字段；核心只在"普通法术"上乘它）。
    //   fallback：拿不到模板、或读条异常（瞬发 / 数据缺失）时的回落值。
    int CastMsWithMod(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name, int fallback)
    {
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        SpellEntry const* entry = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
        if (!entry)
            return fallback;

        int castMs = int(GetSpellCastTime(entry, s.bot));
        // 天赋/装备的 SPELLMOD_CASTING_TIME（改良寒冰箭、强化灼烧…）：核心在
        //   `GetSpellCastTime` 里只对"带 Spell 对象"的调用套这一层，本模块没有 Spell 对象 ⇒ 自己补。
        if (castMs > 0 && s.bot)
        {
            int32 modded = castMs;
            s.bot->ApplySpellMod(id, SPELLMOD_CASTING_TIME, modded, false);
            castMs = std::max<int32>(0, modded);
        }
        if (castMs > 0
            && !entry->HasAttribute(SPELL_ATTR_IS_ABILITY)
            && !entry->HasAttribute(SPELL_ATTR_IS_TRADESKILL)
            && !entry->HasAttribute(SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS))
        {
            float const mod = s.bot->GetFloatValue(UNIT_MOD_CAST_SPEED);
            if (mod > 0.2f && mod < 2.0f)
                castMs = int(float(castMs) * mod + 0.5f);
        }
        if (castMs < 0 || castMs > 6000)
            return fallback;
        return castMs;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **填充改成"按窗口筛候选"**（奥法先做，冰法/火法复用同一套结构）
    //
    //   旧口径的填充是**写死的技能顺序**（火焰冲击 → 冰枪），两个实测病：
    //     ① 1.5 秒级的技能（`scorch`，本核心 27078 一带）根本没被用上 —— 窗口 1.6~2.4 秒时
    //        它才是唯一放得下的读条填充，写死顺序只会"寒冰箭塞不进 ⇒ 丢一对瞬发 ⇒ 空等"；
    //     ② `fire blast`（火焰冲击）射程只有 **20 码**，站在 25~30 码放必然
    //        `SPELL_FAILED_OUT_OF_RANGE` ⇒ **白丢一个 GCD**（写死顺序里它还永远排第一）。
    //   新口径：候选表 + 过滤器 ——
    //     窗口 W = 叠层 debuff 剩余（不在 3+3 时用一个很大的值）；
    //     ① 过滤：学会了（`SpellId` ≠ 0）、**射程够**（核心 `GetSpellMaxRange(SpellRangeEntry)`）、
    //        `Ready()`、蓝够（`SpellEntry->manaCost` ≤ 当前法力）；
    //     ② 过滤 `实际读条 > W`（瞬发 castMs=0 恒过）；
    //     ③ 剩下的按 `weight` 从高到低排序，逐个别试着放（放不出就下一个，绝不空等）；
    //     ④ 一个都不剩 ⇒ 调用方 Hold。
    //   `castMs` 是**基准**读条（无急速时的值），实际读条一律再走 `CastMsWithMod`
    //   （按当前急速算；`fb_cast_ms` / `fill_margin` 那套 A/B 口径照旧生效）。
    // --------------------------------------------------------------------------
    struct FillCand
    {
        char const* name;
        int castMs;      // 基准读条毫秒（瞬发 = 0）
        float weight;    // 相对价值（越大越优先；默认值按 TBC 常识，用 TP() 可调）
        uint32 gate;     // 额外门槛 FillGate（0 = 通用填充）
    };

    // 通用过滤（学会/射程/冷却/蓝/读条≤W）之外的那几种"只在特定场合才对"的候选。
    enum FillGate : uint32
    {
        kFillAlways   = 0,
        kFillTailBand = 1u << 0,   // 只在"卡秒叠层相位"可用（奥冲：读条正好落在 debuff 尾巴上）
        kFillFrozen   = 1u << 1,   // 只在目标被冻住时可用（冰枪：TBC 只对冰冻目标有 3 倍伤害）
    };

    // 门槛求值要用到的那几个数，由调用方算好传进来（别在过滤器里重算一遍）。
    struct FillGateCtx
    {
        int remain = -1;        // 3+3 debuff 剩余毫秒（-1 = 没有 / 读不到时长）
        int tailCastMs = 0;     // 卡秒相位用的基准读条（奥冲）
        int tailMarginMs = 0;   // 卡秒容差（`fill_margin`）
        bool frozen = false;    // 目标是否被冻住（`Unit::isFrozen()`，与冰枪脚本同一判据）
        bool frozenOnly = true; // `ice_lance_frozen_only`：0 ⇒ 冰枪不看冻结（A/B 兜底）
    };

    // 候选读条（**统一口径**：[2026-11-01 站长口径] 全部候选都走 `CastMsWithMod`，
    //   含天赋的 SPELLMOD_CASTING_TIME + 当前急速；瞬发返回 0，没学会返回 -1）。
    //   旧的 `c.castMs` 只当"表里的基准值/兜底值"用，不再直接参与窗口判定。
    int CandCastMs(PlayerbotAI* ai, BotMem* m, Snapshot& s, FillCand const& c)
    {
        uint32 const id = SpellId(ai, s.bot, m, c.name, false);
        SpellEntry const* entry = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
        if (!entry) return -1;
        if (IsChanneledSpell(entry))
        {
            int32 duration = GetSpellDuration(entry);
            if (duration <= 0) return -1;
            if (!entry->HasAttribute(SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS))
            {
                s.bot->ApplySpellMod(id, SPELLMOD_DURATION, duration, false);
                if (entry->HasAttribute(SPELL_ATTR_EX5_SPELL_HASTE_AFFECTS_PERIODIC))
                    duration = int32(duration * s.bot->GetFloatValue(UNIT_MOD_CAST_SPEED));
            }
            return std::max<int32>(0, duration);
        }
        if (c.castMs <= 0) return 0;
        return CastMsWithMod(ai, m, s, c.name, c.castMs);
    }

    struct FillEvaluation
    {
        uint32 id = 0;
        char const* reason = "unknown";
        float rawRange = 0, range = 0, distance = 0;
        int cost = 0, budget = -1;
    };

    // Mirror the core mana-cost order without consuming Clearcasting or other charges.
    int FillManaCost(Player* bot, SpellEntry const* entry)
    {
        int32 cost = entry->manaCost + entry->manaCostPerlevel
            * (int32(bot->GetSpellRank(entry)) / 5 - entry->baseLevel);
        cost += entry->ManaCostPercentage * bot->GetCreateMana() / 100;
        SpellSchools const school = GetFirstSchoolInMask(GetSpellSchoolMask(entry));
        cost += bot->GetInt32Value(UNIT_FIELD_POWER_COST_MODIFIER + school);
        bot->ApplySpellMod(entry->Id, SPELLMOD_COST, cost, false);
        cost = int32(cost * (1.0f + bot->GetFloatValue(UNIT_FIELD_POWER_COST_MULTIPLIER + school)));
        return std::max<int32>(0, cost);
    }

    int FillCastMs(PlayerbotAI* ai, BotMem* m, Snapshot& s, FillCand const& c,
        int windowMs, FillGateCtx const& g, FillEvaluation* evaluation = nullptr)
    {
        FillEvaluation e;
        e.id = SpellId(ai, s.bot, m, c.name, false);
        SpellEntry const* entry = e.id ? sServerFacade.LookupSpellInfo(e.id) : nullptr;
        auto reject = [&](char const* reason) { e.reason = reason; if (evaluation) *evaluation = e; return -1; };
        if (!entry || !s.bot->HasSpell(e.id)) return reject("unlearned");
        if (s.target && (s.target->IsImmuneToSpell(entry, false, EFFECT_MASK_ALL, s.bot)
            || s.target->IsImmuneToDamage(GetSpellSchoolMask(entry))))
            return reject("target-immune");
        e.rawRange = GetSpellMaxRange(sSpellRangeStore.LookupEntry(entry->rangeIndex));
        e.range = e.rawRange;
        s.bot->ApplySpellMod(e.id, SPELLMOD_RANGE, e.range, false);
        if (s.target)
        {
            // Core CheckRange compares center distance with modified range + combat reaches.
            float const dx = s.bot->GetPositionX() - s.target->GetPositionX();
            float const dy = s.bot->GetPositionY() - s.target->GetPositionY();
            float const dz = s.bot->GetPositionZ() - s.target->GetPositionZ();
            e.distance = sqrtf(dx * dx + dy * dy + dz * dz);
            e.range += s.bot->GetCombatReach() + s.target->GetCombatReach();
        }
        e.cost = FillManaCost(s.bot, entry);
        e.budget = CandCastMs(ai, m, s, c);
        if (!Ready(s.bot, e.id)) return reject("cooldown-or-school-lock");
        if (GcdActive(s.bot, e.id)) return reject("gcd");
        if (s.silenced && entry->PreventionType == SPELL_PREVENTION_TYPE_SILENCE) return reject("silenced");
        if (e.range > 0 && e.distance > e.range - 1.0f) return reject("range");
        if (int(s.bot->GetPower(POWER_MANA)) < e.cost) return reject("mana");
        if (c.gate & kFillTailBand)
        {
            bool const tail = g.remain < 0 || (g.remain >= g.tailCastMs
                && g.remain - g.tailCastMs < g.tailMarginMs);
            if (!tail) return reject("tail-band");
        }
        if ((c.gate & kFillFrozen) && g.frozenOnly && !g.frozen) return reject("not-frozen");
        if (e.budget < 0) return reject("duration");
        if (e.budget > windowMs) return reject("window");
        e.reason = "accepted";
        if (evaluation) *evaluation = e;
        return e.budget;
    }

    float FillExpectedDamage(Snapshot& s, SpellEntry const* spell, unsigned depth = 0)
    {
        if (!spell || !s.target || depth > 1 || s.target->IsImmuneToSpell(spell, false, EFFECT_MASK_ALL, s.bot)
            || s.target->IsImmuneToDamage(GetSpellSchoolMask(spell))) return 0.0f;
        SpellSchoolMask const school = GetSpellSchoolMask(spell);
        float damage = 0.0f;
        for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            SpellEffectIndex const effect = SpellEffectIndex(i);
            bool const periodic = spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_DAMAGE;
            int const ticks = spell->EffectAmplitude[i] > 0
                ? std::max(1, GetSpellDuration(spell) / int(spell->EffectAmplitude[i])) : 1;
            if (spell->Effect[i] == SPELL_EFFECT_SCHOOL_DAMAGE || periodic)
            {
                // Deterministic midpoint, no RNG and no finite spell-mod charge consumption.
                int32 base = s.bot->CalculateSpellEffectValue(s.target, spell, effect, nullptr, true, false);
                base -= std::max(0, spell->EffectDieSides[i] - int(spell->EffectBaseDice[i])) / 2;
                DamageEffectType const type = periodic ? DOT : SPELL_DIRECT_DAMAGE;
                uint32 done = s.bot->SpellDamageBonusDone(s.target, school, spell, effect,
                    uint32(std::max(0, base)), type, 1, false);
                done = s.target->SpellDamageBonusTaken(s.bot, school, spell, effect, done, type, 1, false);
                float crit = 0.0f;
                if (!periodic && !spell->HasAttribute(SPELL_ATTR_EX2_CANT_CRIT))
                {
                    crit = s.bot->GetCritChance(school);
                    s.bot->ApplySpellMod(spell->Id, SPELLMOD_CRITICAL_CHANCE, crit, false);
                    crit += s.target->GetCritTakenChance(school, SPELL_DAMAGE_CLASS_MAGIC);
                    for (auto aura : s.bot->GetScriptedLocationAuras(SCRIPT_LOCATION_CRIT_CHANCE))
                        if (aura->isAffectedOnSpell(spell)) aura->OnCritChanceCalculate(s.target, crit, spell);
                }
                float multiplier = 1.5f * (1.0f + 0.01f * (
                    s.bot->GetTotalAuraModifierByMiscMask(SPELL_AURA_MOD_CRIT_DAMAGE_BONUS, school)
                    + s.bot->GetTotalAuraModifierByMiscMask(SPELL_AURA_MOD_CRIT_PERCENT_VERSUS, s.target->GetCreatureTypeMask())));
                float bonus = multiplier - 1.0f;
                s.bot->ApplySpellMod(spell->Id, SPELLMOD_CRIT_DAMAGE_BONUS, bonus, false);
                float const resistance = s.target->CalculateEffectiveMagicResistancePercent(s.bot, school, IsBinarySpell(*spell));
                damage += ai::filldamage::Expected(float(done), crit, bonus + 1.0f, 0.0f, resistance) * (periodic ? ticks : 1);
            }
            if (spell->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_TRIGGER_SPELL)
                damage += FillExpectedDamage(s, sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[i]), depth + 1) * ticks;
        }
        if (sSpellMgr.GetFirstSpellInChain(spell->Id) == 30455 && s.target->isFrozen()) damage *= 3.0f;
        return damage;
    }

    // Sort viable candidates by estimated effective damage per occupied second.
    //   调用方按返回顺序逐个试着放：第一个被拒（移动打断/朝向/核心条件）就试下一个，
    //   一个都放不出才 Hold —— "能读寒冰箭就必须读"这件事由权重保证，不需要再写死顺序。
    int PickFill(PlayerbotAI* ai, BotMem* m, Snapshot& s, FillCand const* cands, int candCount,
                 int windowMs, FillGateCtx const& g, char const* out[], int maxOut)
    {
        float weights[8] = { 0.0f };
        uint32 const now = WorldTimer::getMSTime();
        bool const diagnose = !m->lastFillDiag || WorldTimer::getMSTimeDiff(m->lastFillDiag, now) >= 10000;
        if (diagnose) m->lastFillDiag = now ? now : 1;
        int n = 0;
        if (maxOut > 8)
            maxOut = 8;
        for (int i = 0; i < candCount; ++i)
        {
            if (n >= maxOut)
                break;
            FillCand const& c = cands[i];
            FillEvaluation evaluation;
            int const budget = FillCastMs(ai, m, s, c, windowMs, g, &evaluation);
            if (diagnose)
                sLog.outError("[DPSFSM-FILL-CAND] %s spell=%s id=%u reason=%s W=%d budget=%d rawRange=%.2f range=%.2f centerDist=%.2f mana=%u cost=%d ready=%u gcd=%u silenced=%u frozen=%u remain=%d tail=%d",
                    s.bot->GetName(), c.name, evaluation.id, evaluation.reason, windowMs, evaluation.budget,
                    evaluation.rawRange, evaluation.range, evaluation.distance, s.bot->GetPower(POWER_MANA), evaluation.cost,
                    uint32(Ready(s.bot, evaluation.id)), uint32(GcdActive(s.bot, evaluation.id)),
                    uint32(s.silenced), uint32(g.frozen), g.remain, g.tailCastMs);
            if (budget < 0) continue;
            float const damage = FillExpectedDamage(s, sServerFacade.LookupSpellInfo(evaluation.id));
            int32 gcd = 1500;
            s.bot->ApplySpellMod(evaluation.id, SPELLMOD_GLOBAL_COOLDOWN, gcd, false);
            gcd = std::max<int32>(1000, int32(gcd * s.bot->GetFloatValue(UNIT_MOD_CAST_SPEED)));
            float const dps = ai::filldamage::Score(damage, budget, gcd, c.weight);
            if (diagnose)
                sLog.outError("[DPSFSM-FILL-SCORE] %s spell=%s damage=%.1f castMs=%d gcdMs=%d weight=%.2f score=%.1f",
                    s.bot->GetName(), c.name, damage, budget, gcd, c.weight, dps);
            if (dps <= 0.0f) continue;
            // 插入排序（候选最多 6 个，没必要为它上 std::sort 的 lambda）
            int k = n;
            while (k > 0 && weights[k - 1] < dps)
            {
                weights[k] = weights[k - 1];
                out[k] = out[k - 1];
                --k;
            }
            weights[k] = dps;
            out[k] = c.name;
            ++n;
        }
        return n;
    }

    // Neutral default weights: learned rank, spell power/talents, target modifiers,
    // crit, resistance and actual occupied time determine the order.
    int ArcaneFillCands(BotMem* m, FillCand out[6])
    {
        out[0] = FillCand{ "arcane blast",    2500, float(TP(m, "w_fill_ab", 1.0)),        kFillTailBand };
        out[1] = FillCand{ "frostbolt",       2500, float(TP(m, "w_fill_frostbolt", 1.0)), kFillAlways };
        out[2] = FillCand{ "scorch",          1500, float(TP(m, "w_fill_scorch", 1.0)),    kFillAlways };
        out[3] = FillCand{ "fire blast",         0, float(TP(m, "w_fill_fireblast", 1.0)), kFillAlways };
        out[4] = FillCand{ "ice lance",          0, float(TP(m, "w_fill_icelance", 1.0)), kFillFrozen };
        out[5] = FillCand{ "arcane missiles", 2500, float(TP(m, "w_fill_missiles", 1.0)),  kFillAlways };
        return 6;
    }

    // [2026-10-31 站长口径] **冰脉尾巴窗口按"还能不能放下下一发奥冲"动态算**：
    //   tail = 当前急速下奥术冲击的实际读条 + `iv_tail_margin`（默认 0）；
    //   冰脉剩余 `ivRemain > tail` ⇒ 还塞得下一发奥冲 ⇒ 先不放唤醒（继续吃冰脉）；
    //   `ivRemain <= tail` ⇒ 已经放不完一发奥冲 ⇒ 就是开唤醒（拉满引导落在冰脉尾巴里）的时机。
    //   固定的 `iv_tail_window`（2500ms）不再是主判据，只留作"查不到奥冲读条"时的兜底
    //   （例如 bot 没学会奥冲 / SpellEntry 缺失）；正常路径一律用 `iv_tail_margin`。
    //   [2026-10-31 站长口径] 读条本身走 `CastMsWithMod`（与 Maintain 的寒冰箭预算同一份实现），
    //   两种异常（模板缺失 / 读条异常）统一回落到 `iv_tail_window`。
    int IvTailMs(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        int const fallback = int(TP(m, "iv_tail_window", 2500.0));
        return CastMsWithMod(ai, m, s, "arcane blast", fallback)
            + int(TP(m, "iv_tail_margin", 0.0));
    }

    // [2026-10-31 站长口径] 法力宝石：法师 Recover 的第一顺位（瞬发、应急回蓝）。
    //   复用引擎现成的 "mana gem" 动作（`UseManaGemAction` 自己按等级挑宝石；`BOT_CHEATS=item`
    //   时免物品），不自己扫背包——`UseManaPotion` 那条扫包路已经证明了"物品识别"容易走偏。
    //   `DoSpecificAction` 的返回值分不出"没宝石"和"宝石在 CD"，所以 2 秒节流，别每 tick 走引擎。
    bool UseManaGem(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (m->lastGemTry && WorldTimer::getMSTimeDiff(m->lastGemTry, safeNow) < 2000)
            return false;
        m->lastGemTry = safeNow;
        if (!ai->DoSpecificAction("mana gem", Event(), true))
            return false;
        sLog.outError("[DPSFSM] %s 吃法力宝石（res=%.0f%%）", s.bot->GetName(), s.power);
        return true;
    }

    // 状态转移（顺序 = 站长口径）：Idle → Recover（蓝见底）→ Aoe（群架）→ Burst（仇恨稳定 + CD 到）
    //   → Approach（够不着）→ Maintain（平稳输出，里面跑 3+3）。
    State EvalArcane(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;

        // 蓝见底先回蓝：`recover_enter`（默认 6%）进、`recover_exit`（默认 20%）出。
        //   滞回是必须的：没滞回时只有 6%~7% 这一条缝会留在 Recover，唤醒一落地就被打回 Maintain，
        //   而唤醒是**引导**（8 秒）——引导期间本函数不决策，落地即出，正好回到 3+3 的起点。
        float const recoverEnter = float(TP(m, "recover_enter", 6.0));
        float const recoverExit = float(TP(m, "recover_exit", 20.0));
        bool const alreadyRecover = (m->state == State::Recover);
        if (alreadyRecover ? (s.power < recoverExit) : (s.power < recoverEnter))
            return State::Recover;

        if (AoeCount30(s, m) >= AoEPack(m))
            return State::Aoe;

        // 爆发：仇恨 Open 且间隔到了就开；进入后 `burst_window` 秒内保持 Burst，
        //   让"奥强 → 冰脉 → 奥冲"能跨几个 tick 依次放完（早用早 CD）。
        time_t const now = time(nullptr);
        if (now < m->burstUntil)
            return State::Burst;
        if (threat == ThreatLevel::Open
            && now - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0)))
            return State::Burst;

        if (RangedDistance(s) > MageCastRange(ai, m))
            return State::Approach;

        return State::Maintain;
    }

    // --------------------------------------------------------------------------
    // Maintain = 蓝量驱动 + **预判排程 + 空档填充**（[2026-10-31 站长口径]）
    //
    //   旧口径（3+3 硬上限）的实测病：寒冰箭塞满 3 发后**一律 Hold 到 debuff 掉到
    //   `arc_weave_margin`(500ms)**，日志实况是 `abaRemain=2873` 就已经开始空等 ⇒
    //   60 秒木桩 `mode=5` 只有 27 次施法（2.22 秒/发），而 `mode=3` 有 39 次（1.54 秒/发）。
    //   差的那 12 个 GCD 全是白丢的伤害 —— 不是不会打，是在空等。
    //
    //   新口径照猎人 Maintain 那套（先算窗口还放得下什么，放得下就放，绝不放空等）：
    //   规则表（顺序，命中即停）：
    //     ⓪ 叠层（沿用）：debuff 没满 3 层 ⇒ 奥冲（不叠满就没有 3 层的增伤/加速）
    //     ①~③ [2026-11-01 站长口径] 合成一步：**按窗口筛候选**（候选表 `ArcaneFillCands()`、
    //        过滤器 `PickFill()`）—— 学会了 + 射程够 + 冷却好 + 蓝够 + 读条 ≤ 窗口 W 的候选里，
    //        按权重从高到低逐个别试，挑中的那一手就是本 GCD。
    //        （旧口径是写死顺序"寒冰箭 → 火焰冲击 → 冰枪 → 卡秒奥冲"：1.5 秒的灼烧永远轮不到，
    //          而 20 码的火焰冲击在 25~30 码必然施法失败、白丢一个 GCD。）
    //     ④ 候选一个都不剩且确实什么都放不进 ⇒ Hold（**并自己转向**：Hold 时引擎整 tick 不跑，
    //        朝向会冻结 ⇒ 下一发施法/挥击被 IsInFront 判掉，战士那套的坑对法系一样成立）
    //     ⑤ 蓝不足放任何技能 ⇒ 交回引擎（下一 tick `recover_enter` 判据会把它送进 Recover）
    //
    //   planId=2 保留为"蓝见底、在 3+3 里"的标记（和 legacy 的 planId=1 分开，两边不共用状态）；
    //   planStep 从"上一轮放了几发寒冰箭"退化成**纯诊断计数**（真实节奏由窗口预算决定，不再当上限用）。
    //   打断条件：目标没了/换了、进 Burst 或 Recover（由 TickArcaneFsm 清计划）、
    //             蓝回到 `burn_mana` 以上（回到无脑奥冲）。
    // --------------------------------------------------------------------------
    // --------------------------------------------------------------------------
    // Arcane Blast applies its stacking aura to the caster. Once the aura can
    // expire during the next blast, start rebuilding stacks immediately.

    ai::dpsfsm::TickResult TickArcaneMaintain(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;
        if (s.casting)
        {
            m->arcBranch = 'G';
            return TickResult::Acted;
        }
        if (!s.target)
            return TickResult::Decline;

        if (m->planId != 0 && m->planId != 2)
        {
            m->planId = 0;
            m->planStep = 0;
        }
        if (m->planId == 2 && m->planTarget != s.target->GetObjectGuid())
        {
            m->planId = 0;
            m->planStep = 0;
            m->arc33Stacking = false;
            m->arc33FrostCount = 0;
        }

        float const burnMana = float(TP(m, "burn_mana", 60.0));
        if (m->planId == 2 && s.power >= burnMana)
        {
            m->planId = 0;
            m->planStep = 0;
            m->arc33Stacking = false;
            m->arc33FrostCount = 0;
        }
        if (m->planId != 2)
        {
            if (s.power >= burnMana)
            {
                m->arcBranch = 'U';
                return FsmResult(CastFirst(ai, m, s, { "arcane blast" }));
            }
            m->planId = 2;
            m->planStep = 0;
            m->planTarget = s.target->GetObjectGuid();
            m->arc33Stacking = false;
            m->arc33FrostCount = 0;
        }

        uint32 const abId = SpellId(ai, s.bot, m, "arcane blast", false);
        uint32 const frostId = SpellId(ai, s.bot, m, "frostbolt", false);
        if (!abId || !frostId)
            return TickResult::Decline;

        SpellAuraHolder* holder = s.bot->GetSpellAuraHolder(kArcaneBlastDebuff);
        int const stacks = std::min(3, int(s.bot->GetAuraCount(kArcaneBlastDebuff)));
        int remain = -1;
        if (holder)
            remain = holder->GetAuraDuration();
        int const abCastMs = CastMsWithMod(ai, m, s, "arcane blast", 2500);

        bool const blastWindow = remain <= abCastMs;
        if (!m->arc33Stacking && (stacks < 3 || blastWindow))
        {
            m->arc33Stacking = true;
            m->arc33FrostCount = 0;
        }
        if (m->arc33Stacking && stacks >= 3 && !blastWindow)
        {
            m->arc33Stacking = false;
            m->arc33FrostCount = 0;
        }

        if (m->arc33Stacking)
        {
            m->arcBranch = 'S';
            if (!CastFirst(ai, m, s, { "arcane blast" }))
            {
                return HoldWait(m, "33-blast-pending");
            }
            m->planStep = std::min(3, stacks + 1);
            return TickResult::Acted;
        }

        // 3+3固定三发寒冰箭；三发已经完成但奥冲尚未到临界时短暂等待，
        // 不能为了填充多打一发而把下一发奥冲推迟。
        int const frostCastMs = CastMsWithMod(ai, m, s, "frostbolt", 2500);
        if (m->arc33FrostCount >= 3 || frostCastMs > remain)
        {
            m->arcBranch = 'H';
            return HoldWait(m, "33-frost-budget");
        }

        // 三层后只用寒冰箭填充。下一次tick仍先执行上面的debuff临界检查。
        m->arcBranch = 'F';
        if (CastFirst(ai, m, s, { "frostbolt" }))
        {
            if (m->arc33FrostCount < 3)
                ++m->arc33FrostCount;
            ++m->planStep;
            return TickResult::Acted;
        }
        return GcdActive(s.bot, frostId) ? TickResult::Hold : TickResult::Decline;
    }

    ai::dpsfsm::TickResult TickArcaneFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        // 仇恨档位本 tick 只算一次（诊断由 EvalThreat 内部按 10 秒节流）
        ThreatLevel const threat = EvalThreat(m, s);
        State const st = EvalArcane(ai, m, s, threat);
        uint32 const blastId = SpellId(ai, s.bot, m, "arcane blast", false);
        SpellEntry const* blast = sServerFacade.LookupSpellInfo(blastId);
        if (s.target && blast && st != State::Recover && st != State::Approach
            && (s.target->IsImmuneToSpell(blast, false, EFFECT_MASK_ALL, s.bot)
                || s.target->IsImmuneToDamage(GetSpellSchoolMask(blast))))
        {
            m->planId = 0;
            m->planStep = 0;
            m->state = State::Maintain;
            if (threat == ThreatLevel::Wait) return TickResult::Hold;
            FillCand cands[6];
            int const count = ArcaneFillCands(m, cands);
            FillGateCtx gate;
            gate.frozen = s.target->isFrozen();
            char const* picks[6];
            int const picked = PickFill(ai, m, s, cands, count, 30000, gate, picks, 6);
            for (int i = 0; i < picked; ++i)
                if (TryCast(ai, m, s, picks[i], nullptr)) return TickResult::Acted;
            return TickResult::Hold;
        }

        // 进入 Burst 的那一刻打点（不是每 tick 重置）：窗口才能跨 tick 放完"奥强 → 冰脉"
        if (st == State::Burst && m->state != State::Burst)
        {
            ++m->burstRounds;
            m->lastBurst = time(nullptr);
            m->burstUntil = m->lastBurst + time_t(TP(m, "burst_window", 6.0));
        }
        m->state = st;

        // 计划只在 Maintain 里活着：进 Burst / Recover / Aoe / 目标没了 ⇒ 整个 3+3 重来
        if (st != State::Maintain && m->planId == 2)
        {
            m->planId = 0;
            m->planStep = 0;
        }

        // [2026-10-31 站长口径] 冰脉尾巴判据本 tick 只算一次：Recover 用它决定"放不放唤醒"，
        //   [DPSFSM-ARC] 也用它解密 —— 日志里的 ivRemain/ivTail 必须就是刚才判据用的那两个数。
        int const ivRemain = AuraRemain(ai, m, s, "icy veins");
        int const ivTail = IvTailMs(ai, m, s);

        TickResult result = TickResult::Decline;
        m->arcBranch = '?';     // 分支取证（arc_diag）本 tick 重新记；非 Maintain 状态保持 '?'
        switch (st)
        {
            case State::Recover:
                // [站长口径] 恢复顺序：宝石 → 大蓝（缺口 > potion_mana_deficit，默认 3000）→ 唤醒。
                //   唤醒落地 = 切回 3+3 的节点（`EvalArcane` 下一 tick 就会给回 Maintain）。
                //   三样都不行 ⇒ 交回引擎（喝水/魔杖）。
                // [2026-10-31 站长口径] **唤醒要卡在冰脉的尾巴上**：尾巴窗口不再写死，
                //   `ivTail = 当前急速下奥冲实际读条 + iv_tail_margin`（见 IvTailMs）；
                //   `ivRemain > ivTail` ⇒ 还塞得下一发奥冲 ⇒ 先不放，继续吃冰脉；
                //   `ivRemain <= ivTail` ⇒ 放不完一发奥冲了 ⇒ 现在开唤醒，让引导落在冰脉窗口里。
                //   冰脉没开时 ivRemain=0 ⇒ 不等，蓝到阈值就放。
                if (UseManaGem(ai, m, s))
                    result = TickResult::Acted;
                else if (UseManaPotion(m, s))
                    result = TickResult::Acted;
                else
                {
                    // [2026-10-31 站长口径] 冰脉尾巴判据是**预判**，不是"等"：
                    //   `ivRemain > ivTail` ⇒ 这一发读下来还不会跨过冰脉结束 ⇒ **不开唤醒，回去继续打**；
                    //   `ivRemain <= ivTail` ⇒ 再读一发就会跨过 ⇒ 现在开唤醒，让引导落在冰脉窗口里。
                    //   旧口径在中段一律 Hold（"等尾巴"），实测就是冰脉尾巴那串空转的 GCD ——
                    //   与 Maintain 里"等 debuff 掉到 500ms"是同一个病，这里一起改掉。
                    bool const atIvTail = (ivRemain <= ivTail);
                    if (!atIvTail)
                    {
                        TickResult const fill = TickArcaneMaintain(ai, m, s);
                        if (fill != TickResult::Decline)
                            result = fill;                       // 继续吃冰脉输出（填充逻辑与 Maintain 同一份）
                        else if (TryCastSelf(ai, m, s, "evocation"))
                            result = TickResult::Acted;          // 填窗也放不出（蓝空/技能全 CD）⇒ 别干等，唤醒
                        else
                            result = TickResult::Hold;
                    }
                    else if (TryCastSelf(ai, m, s, "evocation"))
                        result = TickResult::Acted;
                    else
                        result = TickResult::Decline;
                }
                break;

            case State::Aoe:
                // 奥法没有专门的群伤循环：近身魔爆术 → 远处暴风雪（学会了才放）→ 兜底奥冲。
                if (s.dist <= float(TP(m, "aoe_melee_range", 10.0))
                    && TryCast(ai, m, s, "arcane explosion", nullptr))
                    result = TickResult::Acted;
                else if (SpellId(ai, s.bot, m, "blizzard", false)
                    && TryCastAt(ai, m, s, "blizzard", s.target->GetPositionX(),
                        s.target->GetPositionY(), s.target->GetPositionZ()))
                    result = TickResult::Acted;
                else
                    result = FsmResult(CastFirst(ai, m, s, { "arcane blast" }));
                break;

            case State::Burst:
                // [站长口径] 奥强 → 冰脉（学会了才放）→ 全程奥冲连发。
                //   冰脉先用 `SpellId(..., false)` 探一次：没点天赋时不打"[DPSFSM] 没有可用技能"的错日志。
                if (CastFirst(ai, m, s, { "arcane power" }))
                    result = TickResult::Acted;
                else if (SpellId(ai, s.bot, m, "icy veins", false)
                    && CastFirst(ai, m, s, { "icy veins" }))
                    result = TickResult::Acted;
                else
                    result = FsmResult(CastFirst(ai, m, s, { "arcane blast" }));
                break;

            case State::Approach:
                result = TickResult::Decline;   // 走位归引擎
                break;

            case State::Maintain:
                result = TickArcaneMaintain(ai, m, s);
                break;

            case State::Idle:
            default:
                result = TickResult::Decline;
                break;
        }

        // [2026-10-31 站长口径] `arc_diag=1` 的分支取证（默认关，1 秒一条）：
        //   回答"这一秒为什么没出手/出的是哪一手" —— 只有窗口预算与分支都在手里，才谈得上调排程。
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (TP(m, "arc_diag", 0.0) >= 1.0
            && (!m->arcDiagAt || WorldTimer::getMSTimeDiff(m->arcDiagAt, safeNow) >= 1000))
        {
            m->arcDiagAt = safeNow;
            int diagStacksD = std::min(3, int(s.bot->GetAuraCount(kArcaneBlastDebuff)));
            int diagRemainD = -1;
            if (SpellAuraHolder* holder = s.bot->GetSpellAuraHolder(kArcaneBlastDebuff))
                diagRemainD = holder->GetAuraDuration();
            uint32 const abId = SpellId(ai, s.bot, m, "arcane blast", false);
            uint32 const fbIdD = SpellId(ai, s.bot, m, "frostbolt", false);
            int const fbCastD = (int(TP(m, "fb_cast_ms", 0.0)) >= 300)
                ? int(TP(m, "fb_cast_ms", 0.0)) : CastMsWithMod(ai, m, s, "frostbolt", 2500);
            char const* resTxt = (result == TickResult::Acted) ? "acted"
                : (result == TickResult::Hold ? "hold" : "decline");
            sLog.outError("[DPSFSM-ARC-DIAG] %s state=%s branch=%c res=%s remain=%d stacks=%d "
                "fbCast=%d fbBudget=%d mana=%.0f casting=%d gcdAb=%d gcdFb=%d moving=%d dist=%.1f",
                s.bot->GetName(), ai::dpsfsm::StateName(st), m->arcBranch, resTxt, diagRemainD,
                diagStacksD, fbCastD, fbCastD + int(TP(m, "fill_margin", 200.0)),
                s.power, s.casting ? 1 : 0, GcdActive(s.bot, abId) ? 1 : 0,
                GcdActive(s.bot, fbIdD) ? 1 : 0, s.moving ? 1 : 0, s.dist);
        }

        // [2026-10-31 站长口径] 奥法诊断：10 秒一条，字段固定 plan/step/stacks/mana/abaRemain，
        //   便于脚本直接切（abaRemain = 奥冲叠层 debuff 剩余毫秒，没有该 debuff 时为 -1）；
        //   [2026-10-31] 追加 ivRemain/ivTail：唤醒尾巴判据的两个原始数（ivTail 已含急速与 iv_tail_margin），
        //   一眼能看出"这次为什么还在等 / 为什么现在开唤醒"。
        //   [2026-10-31 站长口径] 再追加 holds/casts（**本轮 10 秒窗口**的计数，打一条清一次）：
        //     holds = 本窗口 Hold 的 tick 数，casts = 本窗口成功施法数。
        //     这两个数是"空转 GCD"的直接证据 —— 旧口径的 27 次施法/60 秒就是 holds 堆出来的；
        //     只要 casts 上不去，就说明还在等，而不是"不会打"。
        if (result == TickResult::Hold)
            ++m->arcHolds;
        else if (result == TickResult::Acted && m->castThisTick)
            ++m->arcCasts;

        if (!m->lastArcLog || WorldTimer::getMSTimeDiff(m->lastArcLog, safeNow) >= 10000)
        {
            m->lastArcLog = safeNow;
            int const diagStacks = std::min(3, int(s.bot->GetAuraCount(kArcaneBlastDebuff)));
            int diagRemain = -1;
            if (SpellAuraHolder* holder = s.bot->GetSpellAuraHolder(kArcaneBlastDebuff))
                diagRemain = holder->GetAuraDuration();
            sLog.outError("[DPSFSM-ARC] %s plan=%d step=%d stacks=%d mana=%.0f abaRemain=%d ivRemain=%d ivTail=%d holds=%u casts=%u",
                s.bot->GetName(), m->planId, m->planStep, diagStacks, s.power, diagRemain, ivRemain,
                ivTail, m->arcHolds, m->arcCasts);
            m->arcHolds = 0;            // 本轮窗口的计数打一条清一次（累计值看 [DPSFSM-HB] 的 casts=）
            m->arcCasts = 0;
        }

        return result;
    }

    // ==========================================================================
    // [2026-10-31 站长口径] 猎人状态图（兽王/射击/生存，mode=5；legacy TickHunter 不动）
    //   四计时器：平射隐藏施法 0.5s（受急速）｜平射独立冷却（武器速度−0.5s，受急速）
    //            ｜GCD 1.5s（不受急速）｜稳固读条 1.5s 基础（受急速）。
    //   Maintain 的动作表只读 Snapshot 里的 autoRemainMs / steadyCastMs / *Ready，
    //   窗口不够就返回 Hold（有意空着，引擎也不许插），而不是"随便放一个"把平射顶掉。
    // ==========================================================================
    bool SeparateOverload(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        if (!bot->HasAura(29768) || !bot->GetGroup() || !ai->CanMove()) return false;
        float radius = 10.0f;
        if (SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(29766))
            for (int effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[effect]))
                    radius = std::max(radius, GetSpellRadius(entry) + 1.0f);
        std::vector<Player*> members;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource())
                if (member != bot && member->IsAlive() && member->IsInMap(bot)) members.push_back(member);
        auto clear = [&](float x, float y) -> bool
        {
            for (Player* member : members)
                if (partypos::Dist2d(x, y, member->GetPositionX(), member->GetPositionY()) < radius) return false;
            return true;
        };
        if (clear(bot->GetPositionX(), bot->GetPositionY())) return false;
        uint32 const now = WorldTimer::getMSTime();
        if (m->hunterRangeMoveAt && WorldTimer::getMSTimeDiff(m->hunterRangeMoveAt, now) < 750) return bot->IsMoving();
        m->hunterRangeMoveAt = now ? now : 1;
        auto const hostiles = partypos::ScanHostiles(bot, 40.0f);
        for (float r = 0.75f; r <= 35.0f; r += 0.75f)
            for (int direction = 0; direction < 24; ++direction)
            {
                float const angle = float(direction) * float(M_PI) / 12.0f;
                float const x = bot->GetPositionX() + r*cosf(angle), y = bot->GetPositionY() + r*sinf(angle);
                float z;
                if (!clear(x,y) || !partypos::TerrainOK(bot->GetMap(), bot->GetPositionZ(), x,y,z)
                    || !partypos::SafeFromIdleHostiles(bot,x,y,hostiles) || !partypos::SafeFromHazards(bot,x,y)
                    || !partypos::PathLooksWalkable(bot->GetMap(),bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),x,y,z)
                    || !partypos::PathSafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),x,y,z)) continue;
                if (!ai::pullback::MoveAllowed(bot, x, y, z)
                    || !bot->GetMotionMaster()->CanChangeMovement()) continue;
                bot->InterruptNonMeleeSpells(false);
                bot->GetMotionMaster()->MovePoint(0,x,y,z, FORCED_MOVEMENT_RUN);
                return true;
            }
        return false;
    }

    // [2026-11-17 站长口径] 开战窗口：进战后前 10 秒，远程把"太近"阈值抬到 15 码，
    //   先站位再输出 —— 拉怪/接敌阶段 boss 还压在队伍里（实测前 10~20 秒是 <12 码样本的唯一来源，
    //   30 秒后为 0）。离开战斗即清零，下次拉怪重新计时。
    static bool RangedOpeningWindow(Player* bot, uint32 now)
    {
        static std::mutex mutex;
        static std::map<uint32, uint32> starts;
        std::lock_guard<std::mutex> lock(mutex);
        auto it = starts.find(bot->GetGUIDLow());
        if (!bot->IsInCombat())
        {
            if (it != starts.end())
                starts.erase(it);
            return false;
        }
        if (it == starts.end())
        {
            starts[bot->GetGUIDLow()] = now ? now : 1;
            return true;
        }
        return WorldTimer::getMSTimeDiff(it->second, now ? now : 1) < 10000;
    }

    bool MoveIntoAttackRange(PlayerbotAI* ai, BotMem* m, Player* bot, Unit* target,
        float minimum, float maximum)
    {
        float const distanceSq = bot->GetDistance(target, true, DIST_CALC_NONE);
        if (distanceSq >= minimum * minimum && distanceSq <= maximum * maximum
            && !partypos::MeleeFrontUnsafe(bot, target, bot->GetPositionX(), bot->GetPositionY())
            && bot->IsWithinLOSInMap(target, true))
        {
            if (!bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Combat))
                bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Combat);
            return false;
        }
        if (!ai->CanMove() || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        uint32 const now = WorldTimer::getMSTime();
        if (m->hunterRangeMoveAt && WorldTimer::getMSTimeDiff(m->hunterRangeMoveAt, now) < 750)
            return !bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Combat);
        m->hunterRangeMoveAt = now ? now : 1;
        spread::Point goal;
        if (partypos::FindNearestCombatPosition(bot, target, minimum,
            std::max(minimum, maximum - 0.5f), goal.x, goal.y, goal.z, false, true,
            partypos::AdmitApproachTarget(bot, target))
            && partypos::TcMayMoveTo(bot, goal.x, goal.y, goal.z))
        {
            G3D::Vector3 const end(goal.x, goal.y, goal.z);
            if (!bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::Combat)
                && (bot->movespline->FinalDestination() - end).squaredLength() <= 0.25f)
                return true;
            if (encounterposition::mechanics::MoveToPoint(bot, goal, nullptr, 0.5f))
                return true;
        }
        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Combat);
        return false;
    }

    bool CorrectOffensivePosition(PlayerbotAI* ai, BotMem* m, Player* bot, Unit* target)
    {
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Combat);
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
        if (target && bot->GetMapId() == 532 && ai::dpsfsm::policy::IsCuratorFlare(target->GetEntry())) return false;
        if (!target || !target->IsAlive() || !target->IsInMap(bot) || !bot->CanAttack(target)
            || PlayerbotAI::IsHeal(bot) || PlayerbotAI::IsTank(bot)
            || bot->HasAura(29768)
            || aurahazard::Active(bot) || partypos::CastCoverActive(bot)
            || (bot->getClass() == CLASS_WARLOCK && partypos::MechanicOwnsPosition(bot))
            || bot->getClass() == CLASS_HUNTER
            || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        // A cone hold protects the assigned safe spot until the cast ends.
        bool const coneOwns = partypos::TcHoldsSlot(bot);
        bool const melee = ai->IsMelee(bot);
        if (bot->GetMapId() == 532 && (target->GetEntry() == 16524
            || (target->GetEntry() == 17167 && encounteradds::PolicyBoss(bot))))
        {
            float const reach = melee ? bot->GetCombinedCombatReach(target, true)
                : partypos::RangedRotationRange(bot, 30.0f) + bot->GetCombatReach() + target->GetCombatReach();
            float const centerSq = bot->GetDistance(target, true, DIST_CALC_NONE);
            if (!melee || centerSq > reach * reach || !bot->IsWithinLOSInMap(target, true))
                return MoveIntoAttackRange(ai, m, bot, target, 0.0f, reach);
        }
        float minimum = 0.0f;
        float maximum = bot->GetCombinedCombatReach(target, true);
        if (!melee)
        {
            float const range = bot->getClass() == CLASS_MAGE ? MageCastRange(ai, m)
                : partypos::RangedRotationRange(bot, 0.0f);
            if (range <= 0.0f) return false;
            maximum = range + bot->GetCombatReach() + target->GetCombatReach();

            if (bot->getClass() == CLASS_MAGE && m->spec == Spec::Frost && !KargathSingleTarget(bot)
                && TP(m, "aoe_blizzard", 1.0) >= 1.0
                && CountEngagedHostilesNear(ai, bot, 30.0f) >= AoEPack(m))
                minimum = std::min(maximum - 1.0f, 15.0f + bot->GetObjectBoundingRadius() + target->GetObjectBoundingRadius());
            // [2026-11-17 站长口径] 远程默认远离 boss：除上面已经另有安排的 AoE 距离外，
      //   任何远程专精的最小距离都是 8 码（含双方体积）；开战前 10 秒抬到 15 码，
      //   先站位再输出。这条只影响"太近就后撤"，射程上限仍由 maximum 决定。
      if (minimum <= 0.0f)
      {
          uint32 const nowMs = WorldTimer::getMSTime();
          float const keep = RangedOpeningWindow(bot, nowMs) ? 15.0f : 8.0f;
          minimum = keep + bot->GetObjectBoundingRadius() + target->GetObjectBoundingRadius();
      }
      if (minimum >= maximum)
          minimum = 0.0f;   // 射程本身不足 12 码的职业不制造来回抖
        }
        bool const tooClose = minimum > 0.0f
            && bot->GetDistance(target) + bot->GetObjectBoundingRadius() + target->GetObjectBoundingRadius() < minimum;
        bool const inMeleeFront = partypos::MeleeFrontUnsafe(bot, target, bot->GetPositionX(), bot->GetPositionY());
        if (coneOwns && !tooClose && !inMeleeFront) return false;
        bool const inRange = melee ? bot->CanReachWithMeleeAttack(target)
            : bot->GetDistance(target, true, DIST_CALC_NONE) <= maximum * maximum;
        if (!inRange || !bot->IsWithinLOSInMap(target, true))
            return MoveIntoAttackRange(ai, m, bot, target, minimum, maximum);
        if (melee)
        {
            Snapshot position;
            position.bot = bot;
            position.target = target;
            position.dist = bot->GetDistance(target);
            return GetBehind(ai, m, position);
        }
        if (!tooClose && !inMeleeFront) return false;
        if (!ai->CanMove()) return false;
        uint32 const now = WorldTimer::getMSTime();
        if (m->hunterRangeMoveAt && WorldTimer::getMSTimeDiff(m->hunterRangeMoveAt, now) < 750)
            return bot->IsMoving();
        m->hunterRangeMoveAt = now ? now : 1;
        float x, y, z;
        // [2026-11-17 站长口径] 查找顺序由 `FindNearestCombatPosition()` 内部负责：
        //   原地 → 沿 mmap 路径由近到远 → 绕目标四周。仍然找不到才走上去（下一段）。
        bool found = partypos::FindNearestCombatPosition(bot, target, minimum, maximum, x, y, z, false, !melee);
        if (!found)
        {
            // 最后一级：连路径上和目标四周都没有可用点 ⇒ 直接朝目标挪到"够得着"的内侧。
            float const reach = bot->GetCombinedCombatReach(target, true);
            float const want = (reach > 1.0f) ? reach * 0.8f : 2.0f;
            float const tx = bot->GetPositionX() - target->GetPositionX();
            float const ty = bot->GetPositionY() - target->GetPositionY();
            float const len = sqrtf(tx * tx + ty * ty);
            if (len < 0.05f)
                return false;
            x = target->GetPositionX() + tx / len * want;
            y = target->GetPositionY() + ty / len * want;
            z = target->GetPositionZ();
            bot->UpdateGroundPositionZ(x, y, z);
            if (partypos::EpochBreathUnsafe(target, x, y)
                || partypos::MeleeFrontUnsafe(bot, target, x, y)
                || !partypos::SafeFromHazards(bot, x, y)
                || !partypos::PathSafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), x, y, z)
                || !MovementAction::IsCombatMovePointSafe(ai, WorldPosition(bot->GetMapId(), x, y, z), 0.0f, target))
                return false;
            found = true;
        }
        if (!found)
            return false;
        if (bot->GetDistance(x, y, z) <= 0.5f) return false;

        if (!ai::pullback::MoveAllowed(bot, x, y, z)) return false;
        // [2026-11-17] 临时安全点持位：射程修正不得把 bot 拉出安全临时槽、也不得拉回危险锥
        //   （DESIGN §5.3 "只阻止会离开当前安全临时槽/重新进入危险锥的移动写入"）。
        if (!partypos::TcMayMoveTo(bot, x, y, z)) return false;
        behavoraudit::Note(bot, behavoraudit::Kind::Move, "offensive-position", "range-correction", "");
        bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_RUN);
        return true;
    }

    bool HunterCorrectRange(PlayerbotAI* ai, BotMem* m, Player* bot, Unit* target)
    {
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Combat);
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
        if (target && bot->GetMapId() == 532 && ai::dpsfsm::policy::IsCuratorFlare(target->GetEntry())) return false;
        // [2026-11-17 站长口径] 远程最小距离在 tracked_cone 场次也必须生效：
        //   以前这里一句 TrackedConeEnemy 就把整个猎手距离修正挡掉，夸格米拉实测
        //   猎人最小 4.38/5.29 码（死区 8 码都没守住）。现在只让 tracked_cone 管站位，
        //   "太近"仍然由这里把猎人拉出去；超距/换位继续交给执行器。
        bool const coneOwns = partypos::TcHoldsSlot(bot);
        if (bot->HasAura(29768) || aurahazard::Active(bot) || partypos::CastCoverActive(bot)) return false;
        if (!target || !target->IsAlive() || !target->IsInMap(bot)
            || !bot->GetWeaponForAttack(RANGED_ATTACK, true, true))
            return false;
        float const distanceSq = bot->GetDistance(target, true, DIST_CALC_NONE);
        uint32 const nowWindow = WorldTimer::getMSTime();
        float const shotMinimum = partypos::HunterMinimumShotCenterRange(bot, target);
        float const maximum = partypos::RangedRotationRange(bot, float(TP(m, "hunter_range", 35.0)))
            + bot->GetCombinedCombatReach(target, false);
        float const openingDistance = 15.0f + bot->GetObjectBoundingRadius() + target->GetObjectBoundingRadius();
        float const minimum = RangedOpeningWindow(bot, nowWindow) && openingDistance < maximum
            ? std::max(openingDistance, shotMinimum) : shotMinimum;
        if (minimum > maximum) return false;
        if (bot->GetMapId() == 532 && (target->GetEntry() == 16524
            || (target->GetEntry() == 17167 && encounteradds::PolicyBoss(bot))))
        {
            return MoveIntoAttackRange(ai, m, bot, target, minimum, maximum);
        }
        bool const inMeleeFront = partypos::MeleeFrontUnsafe(bot, target, bot->GetPositionX(), bot->GetPositionY());
        if (coneOwns && distanceSq >= minimum * minimum && !inMeleeFront) return false;
        bot->MeleeAttackStop(target);
        if (distanceSq > maximum * maximum || !bot->IsWithinLOSInMap(target, true))
            return MoveIntoAttackRange(ai, m, bot, target, minimum, maximum);
        if (!inMeleeFront && distanceSq >= minimum * minimum && distanceSq <= maximum * maximum
            && bot->IsWithinLOSInMap(target, true))
        {
            MovementGeneratorType const movement = bot->GetMotionMaster()->GetCurrentMovementGeneratorType();
            if (movement == CHASE_MOTION_TYPE || movement == FOLLOW_MOTION_TYPE)
            {
                bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Combat);
            }
            return false;
        }
        if (!ai->CanMove()) return false;
        uint32 const now = WorldTimer::getMSTime();
        if (m->hunterRangeMoveAt && WorldTimer::getMSTimeDiff(m->hunterRangeMoveAt, now) < 750)
            return bot->IsMoving();
        m->hunterRangeMoveAt = now ? now : 1;
        auto const hostiles = MovementAction::GetNearbyCombatHostiles(ai);
        float const cx = bot->GetPositionX(), cy = bot->GetPositionY(), cz = bot->GetPositionZ();
        float const margin = std::min(0.75f, (maximum - minimum) * 0.25f);
        for (float step = 0.75f; step <= 40.0f; step += 0.75f)
            for (int direction = 0; direction < 24; ++direction)
            {
                float const angle = float(direction) * float(M_PI) / 12.0f;
                float const x = cx + cosf(angle) * step;
                float const y = cy + sinf(angle) * step;
                float z = cz;
                bot->UpdateGroundPositionZ(x, y, z);
                float const candidateDistanceSq = target->GetDistance(x, y, z, DIST_CALC_NONE);
                if (candidateDistanceSq < (minimum + margin) * (minimum + margin)
                    || candidateDistanceSq > (maximum - margin) * (maximum - margin)) continue;
                if (partypos::EpochBreathUnsafe(target, x, y)
                    || partypos::MeleeFrontUnsafe(bot, target, x, y)
                    || !partypos::SafeFromHazards(bot, x, y)
                    || !partypos::PathSafeFromHazards(bot, cx, cy, cz, x, y, z)
                    || !partypos::PathLooksWalkable(bot->GetMap(), cx, cy, cz, x, y, z)
                    || !partypos::SlotHasLosTo(target, bot->GetMap(), x, y, z)
                    || !MovementAction::IsCombatMovePointSafe(ai, hostiles,
                        WorldPosition(bot->GetMapId(), x, y, z), 0.0f, target))
                    continue;
                bool routeSafe = true;
                for (int sample = 1; sample <= 8; ++sample)
                {
                    float const fraction = float(sample) / 8.0f;
                    if (!MovementAction::IsCombatMovePointSafe(ai, hostiles,
                        WorldPosition(bot->GetMapId(), cx + (x - cx) * fraction,
                            cy + (y - cy) * fraction, cz + (z - cz) * fraction), 0.0f, target))
                    { routeSafe = false; break; }
                }
                if (!routeSafe || !ai::pullback::MoveAllowed(bot, x, y, z)) continue;
                // [2026-11-17] 临时安全点持位：猎人距离修正同样不得拉离安全临时槽
                if (!partypos::TcMayMoveTo(bot, x, y, z)) return false;
                bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                bot->clearUnitState(UNIT_STAT_FOLLOW | UNIT_STAT_CHASE);
                behavoraudit::Note(bot, behavoraudit::Kind::Move, "hunter-range", "min/max-range", "");
                bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_RUN);
                return true;
            }
        // [2026-11-17 站长口径] 本地 360° 没找到 ⇒ **绕到目标周围换方向找**有视线的射程点；
        //   真的绕不过去才走上去（下一段）。
        {
            float ax = 0.0f, ay = 0.0f, az = 0.0f;
            if (partypos::FindCombatPositionAroundTarget(bot, target, minimum, maximum, ax, ay, az,
                    partypos::AdmitApproachTarget(bot, target), true)
                && partypos::TcMayMoveTo(bot, ax, ay, az)
                && ai::pullback::MoveAllowed(bot, ax, ay, az))
            {
                bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                bot->clearUnitState(UNIT_STAT_FOLLOW | UNIT_STAT_CHASE);
                behavoraudit::Note(bot, behavoraudit::Kind::Move, "hunter-range", "los-around-target", "");
                bot->GetMotionMaster()->MovePoint(0, ax, ay, az, FORCED_MOVEMENT_RUN);
                return true;
            }
        }
        // Keep the direct approach inside the shooting interval as well.
        {
            float const want = minimum + margin;
            float const dx = cx - target->GetPositionX(), dy = cy - target->GetPositionY();
            float const len = sqrtf(dx * dx + dy * dy);
            if (len >= 0.05f)
            {
                float const x = target->GetPositionX() + dx / len * want;
                float const y = target->GetPositionY() + dy / len * want;
                float z = target->GetPositionZ();
                bot->UpdateGroundPositionZ(x, y, z);
                float const candidateDistanceSq = target->GetDistance(x, y, z, DIST_CALC_NONE);
                if (candidateDistanceSq >= minimum * minimum && candidateDistanceSq <= maximum * maximum
                    && partypos::SlotHasLosTo(target, bot->GetMap(), x, y, z)
                    && !partypos::EpochBreathUnsafe(target, x, y)
                    && !partypos::MeleeFrontUnsafe(bot, target, x, y)
                    && partypos::SafeFromHazards(bot, x, y)
                    && partypos::PathSafeFromHazards(bot, cx, cy, cz, x, y, z)
                    && MovementAction::IsCombatMovePointSafe(ai, hostiles,
                        WorldPosition(bot->GetMapId(), x, y, z), 0.0f, target)
                    && partypos::TcMayMoveTo(bot, x, y, z)
                    && ai::pullback::MoveAllowed(bot, x, y, z))
                {
                    bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
                    bot->clearUnitState(UNIT_STAT_FOLLOW | UNIT_STAT_CHASE);
                    behavoraudit::Note(bot, behavoraudit::Kind::Move, "hunter-range", "los-walkup", "");
                    bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_RUN);
                    return true;
                }
            }
        }
        return false;
    }

    State EvalHunter(BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;

        // 资源：蓝 < recover_enter 进 Recover，回到 recover_exit 才出（滞回，避免抖动）
        float const recoverEnter = float(TP(m, "recover_enter", 10.0));
        float const recoverExit = float(TP(m, "recover_exit", 30.0));
        bool const alreadyRecover = (m->state == State::Recover);
        if (alreadyRecover ? (s.power < recoverExit) : (s.power < recoverEnter))
            return State::Recover;

        if (AoeCount30(s, m) >= AoEPack(m))
            return State::Aoe;

        // 爆发：仇恨 Open 且间隔到了就开；进入后 burst_window 秒内保持 Burst，
        //   让"急速射击 → 狂野怒火 → 杀戮命令 → 饰品"能跨几个 tick 依次放完。
        time_t const now = time(nullptr);
        if (now < m->burstUntil)
            return State::Burst;
        if (threat == ThreatLevel::Open
            && now - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0)))
            return State::Burst;

        if (RangedDistance(s) > partypos::RangedRotationRange(s.bot, float(TP(m, "hunter_range", 35.0))))
            return State::Approach;

        return State::Maintain;
    }

    // Maintain 动作表（顺序，命中即停）：
    //   1 杀戮命令（兽王）→ 2 auto_remain <= autoshot_land → 奥射/否则 Hold
    //   3 autoshot_land < auto_remain < steady_window → 多重 → 奥射 → 否则 Hold
    //   4 auto_remain >= steady_window → 稳固 → 5 兜底 Hold
    ai::dpsfsm::TickResult TickHunterMaintain(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        // 宠物掉队/换目标就重新下令（宠物仇恨不算在 bot 头上，Wait 档也让它继续咬）
        CommandPetAttack(s);

        // 1) 杀戮命令：GCD 外、最高优先（只有兽王点得出来，且必须有宠物在打）
        if (s.killCommandReady && PetPresent(s)
            && TryCast(ai, m, s, "kill command", s.target))
            return TickResult::Acted;

        int const land = int(float(TP(m, "autoshot_land_ms", 500.0)) * HunterRangedSpeedMod(s.bot) + 0.5f);
        int const steadyWindow = s.steadyCastMs + 50;

        // [站长口径] 瞄准射击只有 boss 策略点名（use_aimed=1）才允许出现；
        //   默认 0 ⇒ 本分支恒不进，瞄准射击不会出现在任何常规循环里。
        if (TP(m, "use_aimed", 0.0) >= 1.0 && !s.moving)
        {
            int const aimedCast = int(TP(m, "aimed_cast_ms", 3000.0));
            if (s.autoRemainMs >= aimedCast + land && CastFirst(ai, m, s, { "aimed shot" }))
                return TickResult::Acted;
        }

        // 2) 平射马上落地：只能打瞬发；奥射没好就**空着等这一发**（读稳固等于白送平射）
        //    [2026-11-01 站长口径] 登记为有意等（平射时间轴窗口）：这一手的价值就是"什么都别放"。
        if (s.autoRemainMs <= land)
        {
            if (s.arcaneReady && TryCast(ai, m, s, "arcane shot", s.target))
                return TickResult::Acted;
            return HoldWait(m, "autoshot-window");
        }

        // 3) 窗口放不下稳固、但够一发瞬发：多重 → 奥射 → 否则空着
        if (s.autoRemainMs < steadyWindow)
        {
            if (s.multiReady && TryCast(ai, m, s, "multi-shot", s.target))
                return TickResult::Acted;
            if (s.arcaneReady && TryCast(ai, m, s, "arcane shot", s.target))
                return TickResult::Acted;
            return HoldWait(m, "autoshot-window");
        }

        // 4) 窗口够：稳固填充（移动中读条会被取消 ⇒ 空着走位）
        if (!s.moving && TryCast(ai, m, s, "steady shot", s.target))
            return TickResult::Acted;

        // 5) 兜底：窗口不明/技能都没好 ⇒ 有意空着，别让引擎插一手把平射顶掉
        return HoldWait(m, "autoshot-window");
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **任务 A：猎人自动射击（75）由状态机自己维持**
    //   事故：mode=5 独占战斗施法权之后，引擎的 `ranged` 策略不再跑，而状态机没接手
    //   ⇒ 自动射击（top 里的 75）整场消失：120 秒 dps 766.7 → 267.9、casts 108 → 58。
    //   口径：自动射击是猎人的"平砍"，**优先级最高**（先于稳固/多重/奥射），每 tick 只做一件事
    //   —— 没挂着就补挂、挂着就一点不动它（重挂会吃掉 0.5s 起手，所以绝不每 tick 重挂）。
    //   为什么直接走核心 `Unit::CastSpell`：本模块里**根本没有名为 "auto shot" 的引擎动作**
    //   （`DoSpecificAction("auto shot")` 一直是空转，自动射击此前靠 `ranged` 策略挂），
    //   而核心 `Spell::GetCurrentSpellType()` 对 `IsAutoRepeat()` 的法术返回
    //   CURRENT_AUTOREPEAT_SPELL ⇒ 这一发 CastSpell 就登记了自动重复槽，之后
    //   `Unit::_UpdateAutoRepeatSpell()` 按武器速度自己续射（每发还自增 `botSpellCounts[75]`，
    //   `top=75:..` 就是这么来的）。
    //   两个挂上之后才成立的前提（都是核心 `_UpdateAutoRepeatSpell()` 里判的）：
    //     · `UNIT_FIELD_TARGET` 必须是可攻击的敌人，否则当场 InterruptSpell —— 而
    //       PlayerbotAI::CastSpellBody 结束时会恢复旧选择（常是 bot 自己）⇒ 这里对准 victim；
    //     · 不能正在移动 / 正在读条（那两种情况下挂了也不飞，等下一 tick）。
    //   参数：`hunter_auto_shot`（默认 1，可关）。
    // ==========================================================================
    bool HunterEnsureAutoShot(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (TP(m, "hunter_auto_shot", 1.0) < 1.0)
            return false;

        Player* bot = s.bot;
        if (!bot || !bot->IsAlive() || !s.target || !s.target->IsAlive())
            return false;

        // 已经挂着：这就是想要的稳态，什么都不做（挂着就一直飞）
        if (bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL))
            return true;

        if (bot->IsMoving())
            return false;
        if (bot->IsNonMeleeSpellCasted(false, false, true))
            return false;
        float minimum, maximum;
        if (!ai->GetSpellRange("auto shot", &maximum, &minimum, s.target))
            return false;
        float const distanceSq = bot->GetDistance(s.target, true, DIST_CALC_NONE);
        if (distanceSq < minimum * minimum || distanceSq > maximum * maximum)
            return false;

        // 战斗中保持对准 victim（见上面第 1 条前提）
        if (bot->GetVictim() != s.target)
            bot->SetSelectionGuid(s.target->GetObjectGuid());

        ai::dpsfsm::FaceForCombat(bot, s.target);
        uint32 const id = SpellId(ai, bot, m, "auto shot", false);
        if (!id)
            return false;

        SpellCastResult res = FsmCast(bot, __func__, s.target, id, uint32(TRIGGERED_NONE));
        bool on = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr;

        if (!on)
        {
            // 兜底 ①：状态机的统一施法入口（自己转向/站直 + 记 failUntil，日志有据可查）
            if (TryCast(ai, m, s, "auto shot", s.target))
                on = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr;
        }
        if (!on)
        {
            // 兜底 ②：旧调用留着（某些策略集里确实注册过同名动作），也是最后一条可诊断的路
            ai->DoSpecificAction("auto shot", Event(), true);
            on = bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) != nullptr;
        }

        if (TP(m, "hunter_diag", 0.0) >= 1.0)
        {
            uint32 const nowSec = uint32(time(nullptr));
            if (m->lastEngageLog + 10 <= nowSec)
            {
                m->lastEngageLog = nowSec;
                sLog.outError("[DPSFSM-AUTO] %s 自动射击: res=%d registered=%d dist=%.1f moving=%d casting=%d",
                    bot->GetName(), int(res), on ? 1 : 0, s.dist, bot->IsMoving() ? 1 : 0,
                    bot->IsNonMeleeSpellCasted(false, false, true) ? 1 : 0);
            }
        }
        return on;
    }

    ai::dpsfsm::TickResult TickHunterFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        // [2026-11-01 站长口径] 任务 A：自动射击优先级最高（= 猎人的平砍）。
        //   每 tick 先确保它在飞；它不占 GCD、不结束本 tick（挂上之后照样可以放稳固/多重/奥射）。
        HunterEnsureAutoShot(ai, m, s);

        if (Ready(s.bot, SpellId(ai, s.bot, m, "tranquilizing shot")))
        {
            std::string dispelSpell;
            if (Unit* enemy = ai::FindDispelEnemy(ai, dispelSpell, /*requireCastable=*/true))
                if (TryCast(ai, m, s, dispelSpell.c_str(), enemy))
                    return TickResult::Acted;
        }

        // [2026-10-31 站长口径] **宠物生命周期守卫放在状态机之前**：宠物在不在，直接决定
        //   兽王的杀戮命令能不能出现（`[DUMMY] ... pet=0` 就是这条链断了）。
        //   守卫放了技能（mend/revive/call）时它已经占掉本 tick 的 GCD ⇒ 直接 Acted，不抢第二手；
        //   创建宠物不占 GCD，但同一个 tick 里也不该再放技能（新宠物要时间上召），同样按 Acted 收尾。
        if (HunterPetGuard(ai, m, s))
            return TickResult::Acted;

        // 仇恨档位本 tick 只算一次（诊断日志在 EvalThreat 内部按 10 秒节流）
        ThreatLevel const threat = EvalThreat(m, s);
        State const st = EvalHunter(m, s, threat);

        // 进入 Burst 的那一刻打点（不是每 tick 重置）：窗口才能跨 tick 放完整套爆发
        if (st == State::Burst && m->state != State::Burst)
        {
            m->lastBurst = time(nullptr);
            m->burstUntil = m->lastBurst + time_t(TP(m, "burst_window", 6.0));
        }
        m->state = st;

        TickResult result = TickResult::Decline;
        switch (st)
        {
            case State::Recover:
                // 蝰蛇守护回蓝（没有该光环才挂）；否则用普通攻击，放不出就空着
                if (AuraStacks(ai, s.bot, m, "aspect of the viper", s.bot) == 0
                    && TryCastSelf(ai, m, s, "aspect of the viper"))
                    result = TickResult::Acted;
                else if (TryCast(ai, m, s, "shoot", s.target))
                    result = TickResult::Acted;
                else
                    result = TickResult::Hold;
                break;

            case State::Aoe:
                CommandPetAttack(s);
                // 箭雨（地面）→ 多重 → 回落到 Maintain 计时器表
                if (!s.moving && TryCastAt(ai, m, s, "volley",
                        s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ()))
                    result = TickResult::Acted;
                else if (s.multiReady && TryCast(ai, m, s, "multi-shot", s.target))
                    result = TickResult::Acted;
                else
                    result = TickHunterMaintain(ai, m, s);
                break;

            case State::Burst:
                CommandPetAttack(s);
                // 顺序：急速射击 → 狂野怒火 → 杀戮命令 → 饰品；都放完就回 Maintain 继续输出
                if (CastFirst(ai, m, s, { "rapid fire" }))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "bestial wrath" }))
                    result = TickResult::Acted;
                else if (s.killCommandReady && PetPresent(s)
                    && TryCast(ai, m, s, "kill command", s.target))
                    result = TickResult::Acted;
                else if (UseTrinket(ai, m, s))
                    result = TickResult::Acted;
                else
                    result = TickHunterMaintain(ai, m, s);
                break;

            case State::Approach:
                result = TickResult::Decline;   // 走位归引擎
                break;

            case State::Maintain:
                result = TickHunterMaintain(ai, m, s);
                break;

            case State::Idle:
            default:
                result = TickResult::Decline;
                break;
        }

        // ------------------------------------------------------------------
        // L6 不变量：核心 `Player::CastSpell()` 每次施法前都会
        //   `InterruptSpell(CURRENT_AUTOREPEAT_SPELL)` —— 所以**任何施法之后**自动射击
        //   都会被顶掉。只要没挂着就立刻重挂（自动射击不吃 GCD），这一步必须在 Tick 末尾，
        //   否则中间那 0.5 秒起手会把自动射击饿死。
        // ------------------------------------------------------------------
        //   [2026-11-01] 与 Tick 开头的调用合并成同一个实现（HunterEnsureAutoShot），
        //   这里是"本轮施法之后立刻补挂"的那一次：核心每次施法前都会
        //   InterruptSpell(CURRENT_AUTOREPEAT_SPELL)，不补挂就每挂最多一发。
        HunterEnsureAutoShot(ai, m, s);

        // [2026-10-31] `hunter_diag=1` 时的窗口取证（默认关，2 秒一条）：
        //   平射剩余 / 平射落地 / 稳固窗口 / 自动射击是否挂着 / 本 tick 放出了什么。
        if (TP(m, "hunter_diag", 0.0) >= 1.0)
        {
            uint32 const nowMs = WorldTimer::getMSTime();
            uint32 const safeNow = nowMs ? nowMs : 1;
            if (!m->hunterDiagAt || WorldTimer::getMSTimeDiff(m->hunterDiagAt, safeNow) >= 2000)
            {
                m->hunterDiagAt = safeNow;
                char const* res = (result == TickResult::Acted) ? "acted"
                    : (result == TickResult::Hold ? "hold" : "decline");
                int const land = int(float(TP(m, "autoshot_land_ms", 500.0))
                    * HunterRangedSpeedMod(s.bot) + 0.5f);
                sLog.outError("[DPSFSM-HUNTER-DIAG] %s spec=%s state=%s auto=%dms land=%d win=%d steady=%d "
                    "rawTimer=%ums interval=%ums autoRepeat=%d moving=%d mult=%d arc=%d kc=%d res=%s",
                    s.bot->GetName(), ai::dpsfsm::SpecName(m->spec),
                    ai::dpsfsm::StateName(m->state), s.autoRemainMs, land,
                    s.steadyCastMs + land, s.steadyCastMs,
                    s.bot->getAttackTimer(RANGED_ATTACK), m->autoShotInterval,
                    s.bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) ? 1 : 0,
                    s.moving ? 1 : 0, s.multiReady ? 1 : 0, s.arcaneReady ? 1 : 0,
                    s.killCommandReady ? 1 : 0, res);
            }
        }

        return result;
    }

    // ==========================================================================
    // [2026-10-31 站长口径] 近战接进 mode=5：战士（武器/狂暴）+ 盗贼（刺杀/战斗/敏锐）。
    //   legacy 的 `TickWarrior` / `TickRogue` **一个字节都不动**（mode=0 仍走它们），
    //   这里只复用它们已经验证过的口径：
    //     · 战士：怒气是"能不能放这一手"的唯一门槛，`rage_enter` / `rage_exit` 做滞回；
    //       不够放关键技能时**有意空着等普攻回怒**（Hold）—— 交回引擎它就会插自己的技能，
    //       把怒气换成非关键技能，节奏就散了；
    //     · 盗贼：能量同理（`energy_enter` / `energy_exit`）。
    //       满星但能量不够终结技时也 Hold：连击点上限 5，继续攒星全浪费，交回引擎更糟；
    //     · 近战都要找背（`NeedsBehind` + `GetBehind`）：站背后不吃招架/躲闪，毁伤这类还**要求**背后。
    //       走位不占 GCD，但既然这一手已经交给移动，就不再抢第二个动作 ⇒ 按 Acted 收尾。
    //   阈值一律走 TP()：rage_enter/rage_exit/range_melee/execute_hp/cleave_rage/rage_reserve/
    //   energy_enter/energy_exit/snd_refresh/snd_cp/fin_cp/fin_energy/aoe_pack/burst_interval/burst_window。
    //   防护战不接管：`Spec::Protection` 在派发处就被排除，这里再兜一次 Decline（防御有另一套职责）。
    // ==========================================================================

    // [DPSFSM-MELEE] <bot> spec= state= rage= energy= combo= targetHp=：10 秒一条（节流，别每 tick 刷屏）。
    //   字段固定，方便脚本直接切（站长口径的格式按这个念）。
    void MeleeLogTick(BotMem* m, Snapshot& s, State st)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (m->lastMeleeLog && WorldTimer::getMSTimeDiff(m->lastMeleeLog, safeNow) < 10000)
            return;
        m->lastMeleeLog = safeNow;
        // 怒气按真实值打（战士的存储值 ×10，见 RageReal 的说明）；盗贼没有怒气恒为 0
        int const rageShown = (s.bot && s.bot->getClass() == CLASS_WARRIOR) ? s.rage / 10 : s.rage;
        sLog.outError("[DPSFSM-MELEE] %s spec=%s state=%s rage=%d energy=%d combo=%u targetHp=%.0f dist=%.1f pack10=%d",
            s.bot ? s.bot->GetName() : "-", ai::dpsfsm::SpecName(m->spec), ai::dpsfsm::StateName(st),
            rageShown, s.energy, uint32(s.combo), s.targetHp, s.dist, s.pack10);
    }

    // "学会了才放"：SpellId(warn=false) 不会往 unresolved 里塞噪音，也不会去试没学的技能。
    bool MeleeLearned(PlayerbotAI* ai, Player* bot, BotMem* m, char const* name)
    {
        uint32 const id = SpellId(ai, bot, m, name, false);
        return id != 0 && bot->HasSpell(id);
    }

    // [2026-10-31 站长口径] **怒气是"×10"存储的，阈值必须换算成真实怒气再比**。
    //   本核心 `POWER_RAGE_DEFAULT = 1000`（Unit.h），怒气增益走
    //   `Player::RewardRage()` → `ModifyPower(POWER_RAGE, addRage * 10)`，
    //   所以 `Unit::GetPower(POWER_RAGE)` 给的是 0..1000 的**存储值**，而技能表里的消耗
    //   （`SpellEntry->manaCost`：英勇 15 / 嗜血 30 / 致死 30）是**真实怒气**。
    //   `Snapshot.rage` 直接存的是存储值 ⇒ 这里统一 /10 之后再跟 TP 的 10/30/60/75 比。
    //   ⚠️ 不直接改 `Snapshot.rage` 本身：legacy `TickWarrior` 也读它，一动就把 mode=0 的行为
    //      一起改了（何况它自己就是按 1/10 在比：`hs_rage=75` 实际只有 7.5 怒就泄英勇打击，
    //      这就是它 40 秒刷 1000+ 次英勇、致死几乎放不出来的原因）。
    //   实测印证（本修正前，mode=5 60 秒单目标）：fury 只有 1 次嗜血、78 次英勇打击、
    //   怒气常年顶在 205（=20.5 真实怒气）；修正后见实测表。
    int RageReal(Snapshot& s)
    {
        return s.rage / 10;
    }

    // --------------------------------------------------------------------------
    // 战士：Idle → Recover（怒气 < enter，回到 exit）→ Aoe（pack10 + 近身）
    //       → Burst（仇恨 Open + 间隔到）→ Execute（目标血 <= execute_hp）→ Approach → Maintain。
    // --------------------------------------------------------------------------
    State EvalWarrior(BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;

        // 怒气滞回：没滞回时会在 10 怒这条线上反复进出 Recover（每 tick 抖一次）
        //   ⚠️ 单位：RageReal() 是真实怒气，TP 的 10/30 也是真实怒气（见 RageReal 的说明）
        int const rageNow = RageReal(s);
        // [2026-11-01 站长口径·C] **武器战的滞回线必须比狂暴战低**（只影响 Arms，Fury 一字不动）：
        //   武器战的怒气收入≈4.5/秒、核心致死是 **CD 绑定**（6 秒 CD ⇒ 45 秒最多 7 手，实测 6 手），
        //   所以"等怒气"等不到任何东西，只会把 GCD 空掉。实测 mode=5 45 秒：
        //   Recover 档位占了绝大半（HB 行 res=2~28 反复），casts 只有 13、猛击 0 次。
        //   10/30 那组线是"攒够一发致死(30)才动"，而致死根本不在等怒 —— 它在等 CD。
        //   ⇒ 武器战 5/15：只要够 15（猛击/英勇的价码）就回 Maintain，让动作表自己按价码挑。
        bool const armsLowLine = (m->spec == Spec::Arms);
        int const rageEnter = int(TP(m, "rage_enter", armsLowLine ? 5.0 : 10.0));
        int const rageExit = int(TP(m, "rage_exit", armsLowLine ? 15.0 : 30.0));
        bool const alreadyRecover = (m->state == State::Recover);
        if (alreadyRecover ? (rageNow < rageExit) : (rageNow < rageEnter))
            return State::Recover;

        float const meleeRange = float(TP(m, "range_melee", 6.5));
        if (AoeCount10(s, m) >= AoEPack(m) && s.dist <= meleeRange)
            return State::Aoe;

        // 爆发 = 仇恨放开 + 间隔到（早用早 CD）。窗口内保持 Burst，
        //   让"饰品 → 死亡之愿 → 鲁莽 → 核心"跨几个 tick 依次放完（一个 GCD 只能放一个）。
        time_t const now = time(nullptr);
        if (now < m->burstUntil)
            return State::Burst;
        if (threat == ThreatLevel::Open
            && now - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0)))
            return State::Burst;

        if (s.targetHp <= float(TP(m, "execute_hp", 20.0)))
            return State::Execute;

        if (s.dist > meleeRange)
            return State::Approach;

        return State::Maintain;
    }

    // Maintain 动作表（顺序，命中即停）：核心（武器=致死 / 狂暴=嗜血）→ 旋风斩 → 压制 → 猛击(*)
    //   → 英勇打击（怒气 >= `rage_reserve` 才泄怒；它是"下一次挥击附带"，用 TrySwing 防重复挂）。
    //   (*) 猛击**分专精**默认：狂暴战 0（关）、武器战 1（开，且要求"怒气 ≥ 致死 + 猛击"）—— 见下面的实测注释。
    ai::dpsfsm::TickResult TickWarriorMaintain(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        bool const fury = (m->spec == Spec::Fury);
        char const* core = fury ? "bloodthirst" : "mortal strike";

        if (CastFirst(ai, m, s, { core }))
            return TickResult::Acted;
        if (CastFirst(ai, m, s, { "whirlwind" }))
            return TickResult::Acted;
        if (CastFirst(ai, m, s, { "overpower" }))
            return TickResult::Acted;
        // [2026-10-31 站长口径] 猛击默认**不读**（`use_slam` 默认 0）：实测它的 1.5 秒读条会把白字压掉
        //   （melee 40 → 63、每轮还要放 8~14 次），读条期间不能挥击 ⇒ 白字和怒气两头亏。
        //   代码路径保留（`use_slam=1` 可开）就是为了 A/B —— 别把这条删了，否则拿不出对照。
        // [2026-11-01 站长口径·B] **分专精给默认值**（狂暴战继续关，武器战默认开）：
        //   实测（同 bot 同轮，120 秒，mode=5）：武器战 `top=30330:18,29707:4`、casts=22、dps=344.3,
        //   而 legacy mode=3 是 `top=25242:24,29707:16,25225:14,30330:5`、casts=61、dps=408.9
        //   —— 差距全在**填充技**：致死吃光怒气之后 mode=5 一手都不放。
        //   武器战的怒气≈4.5/秒，猛击 15 怒的**每怒伤害高于英勇打击**（且不顶掉白字的那一下，
        //   只占 1.5 秒读条），所以武器战默认开猛击；但必须给下一发致死留够怒（`coreCost + slamCost`），
        //   否则就是上一版实测的"猛击吃光怒气、致死 18 次掉到 9 次"。
        //   狂暴战保持 `use_slam=0`：它的白字是双持/高攻速流，读条压白字更疼。
        int const coreCost = SpellCost(ai, m, core);
        int const slamCost = SpellCost(ai, m, "slam");
        // [2026-11-01 站长口径·C] 武器战填充技诊断：10 秒一条，直接看"为什么一手猛击都没放"。
        //   slamId/msId = 已学会的最高 rank；ready=IsSpellReady（含 GCD）；cost = 模板 manaCost（战士=真实怒气）。
        if (m->spec == Spec::Arms)
        {
            uint32 const nowMs = WorldTimer::getMSTime();
            uint32 const safeNow = nowMs ? nowMs : 1;
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            uint32& last = s_armsDiagAt[s.bot->GetGUIDLow()];
            if (!last || WorldTimer::getMSTimeDiff(last, safeNow) >= 10000)
            {
                last = safeNow;
                uint32 const slamId = SpellId(ai, s.bot, m, "slam", false);
                uint32 const msId = SpellId(ai, s.bot, m, core, false);
                sLog.outError("[DPSFSM-ARMS-DIAG] %s state=%s rage=%d coreCost=%d slamCost=%d slamId=%u msId=%u "
                    "slamReady=%d msReady=%d swing=%d gcd=%d",
                    s.bot->GetName(), ai::dpsfsm::StateName(m->state), RageReal(s), coreCost, slamCost,
                    slamId, msId,
                    (slamId && s.bot->IsSpellReady(slamId)) ? 1 : 0,
                    (msId && s.bot->IsSpellReady(msId)) ? 1 : 0,
                    s.bot->GetCurrentSpell(CURRENT_MELEE_SPELL) ? 1 : 0,
                    s.gcd ? 1 : 0);
            }
        }
        double const slamDefault = fury ? 0.0 : 1.0;
        // [2026-11-01 站长口径·C] 武器战猛击的门（狂暴战仍用旧门且 `use_slam=0`，行为不变）。
        //   沿革：45(coreCost+slamCost) → 25 → 15，前两档实测猛击**整场 0 次**（mode=5 45 秒 casts 只有 13/9），
        //   同二进制 legacy mode=3 有 8 手猛击、casts=23 ⇒ 差的全是填充技。
        //   [2026-11-01 站长口径·C3] **`SpellCost()` 给的是"存储怒气"（×10），必须再 /10 才和 `RageReal()` 同单位。**
        //   实测 [DPSFSM-ARMS-DIAG]：`coreCost=300 slamCost=150`（= 致死 30 / 猛击 15 真实怒气 ×10）。
        //   ⇒ 旧的两道门 `RageReal >= 45` / `>= 25` 其实分别是 450 / 250 存储怒 = **45 / 25 真实怒的十倍**，
        //   武器战 rage 采样只有 15~51 ⇒ 猛击整场 0 次、casts 只有 13，全是这一处单位错。
        //   legacy `TickWarrior` 之所以"能放"是**同一个 bug 的巧合**：它拿存储值 `s.rage` 直接比 `slamCost`
        //   （150 存储 = 15 真实），正好是正确价码 —— 所以 legacy 有 8 手猛击，而 mode=5 两手都错。
        // Both costs use stored rage (x10). A filler must leave enough for the
        // next core strike; spending every 15 rage on Slam starves Mortal Strike.
        int const slamReserve = (coreCost + slamCost) / 10;
        if (TP(m, "use_slam", slamDefault) >= 1.0
            && RageReal(s) >= slamReserve
            && CastFirst(ai, m, s, { "slam" }))
            return TickResult::Acted;
        // 英勇打击会顶掉这次普攻（等于用普攻的怒换伤害）⇒ 只有怒气高出保留线才泄
        //   （真实怒气 vs `rage_reserve`，见 RageReal 的说明）
        //   [2026-10-31 站长口径] 保留线默认 75 → **45**：上一轮 A/B 落在噪声里（方向是"敢花"），
        //   怒气压着不用就是手上没有伤害，所以照方向把默认值调下来。
        //   [2026-11-01 站长口径·B] 再按专精分：武器战怒气收入只有狂暴战的一半（单持 2H、没有嗜血的
        //   额外转化），45 这条线它几乎永远够不到（实测 4 次/120 秒）。改为 **30**：
        //   实测 `top=29707:16,30330:16`、casts=32、dps=377.5（同一 bot 同轮，比 45 的 344.3 高 9.6%），
        //   而白字 melee=30（与 45 时的 32 基本不变）⇒ 没有饿到白字。
        double const hsDefault = fury ? 45.0 : 30.0;
        int const hsReserve = (coreCost + SpellCost(ai, m, "heroic strike")) / 10;
        if (RageReal(s) >= std::max(hsReserve, int(TP(m, "rage_reserve", hsDefault))) && TrySwing(ai, m, s, "heroic strike"))
            return TickResult::Acted;

        return TickResult::Decline;
    }

    ai::dpsfsm::TickResult TickWarriorFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        if (m->spec == Spec::Protection)
            return TickResult::Decline;     // 防御战不归 DPS 状态机

        // 读条中（猛击有 1.5 秒读条）：一个技能都不插，否则会把这一发顶掉
        if (s.casting)
        {
            MeleeLogTick(m, s, m->state);
            return TickResult::Acted;
        }

        // [2026-10-31 站长口径] 近战**自己负责朝向**：Hold 时引擎整 tick 都不跑，
        //   而引擎的 AttackAction/ChaseAction 正是每 tick 把 bot 转向目标的那个地方。
        //   状态机一 Hold，朝向就冻结 ⇒ `Unit::AttackSwing()` 每发都判
        //   SWING_ERROR_BAD_FACING，只把攻击计时器重置成 100ms、**既不产生伤害也不产生怒气**
        //   ⇒ 战士永远攒不到怒、永远出不了 Recover（实测 40 秒 dmg=594、melee=1、swing 恒 100ms、
        //   rage 只从 0 爬到 26）。所以这里自己转一次，和 CastChecked 里对施法目标转一次同理。
        if (s.target && s.target != s.bot)
            ai::dpsfsm::FaceForCombat(s.bot, s.target);

        // 仇恨档位本 tick 只算一次（诊断日志在 EvalThreat 内部按 10 秒节流）
        ThreatLevel const threat = EvalThreat(m, s);
        State const st = EvalWarrior(m, s, threat);

        // 进入 Burst 的那一刻打点（不是每 tick 重置）：窗口才能跨 tick 放完整套爆发
        if (st == State::Burst && m->state != State::Burst)
        {
            m->lastBurst = time(nullptr);
            m->burstUntil = m->lastBurst + time_t(TP(m, "burst_window", 6.0));
        }
        m->state = st;

        // 狂暴战必须在**狂暴姿态**：旋风斩只要狂暴姿态，实测默认战斗姿态时它整场 0 次
        //   （见 legacy TickWarrior 的注释）。只占一个 GCD，开场切一次就一直保持。
        //   [2026-11-01 站长口径·B] 门槛从"Aoe/Burst/Execute/Maintain"放宽到"**有目标就纠**"：
        //     引擎的战士策略里有一张 "battle stance" buff 动作（见 WarriorStrategy 的 BUFF_ACTION），
        //     它在状态机 Decline 的 tick 里会把姿态改回战斗姿态。姿态切换会把怒气压到
        //     "姿态/战术掌握"保留值（`SpellAuras.cpp` 的 FORM_*STANCE 分支；没点天赋 = 0）⇒
        //     实测 fury 120 秒 berserker stance 51 次 + battle stance 50 次（101 个 GCD）而
        //     嗜血只有 4 次、dps=335.8。Recover（怒气 < enter）正是引擎最常插手的档位，
        //     所以这里必须把 Recover 也包进来，纠姿态才能收敛。
        if ((m->spec == Spec::Fury) && s.target && st != State::Idle
            && s.bot->GetShapeshiftForm() != FORM_BERSERKERSTANCE)
        {
            if (TryCastSelf(ai, m, s, "berserker stance"))
            {
                MeleeLogTick(m, s, st);
                return TickResult::Acted;
            }
        }

        TickResult result = TickResult::Decline;

        // 找背：只放走位、不占 GCD，但这一 tick 已经交给移动 ⇒ 不再抢技能
        bool const wantBehind = (st == State::Aoe || st == State::Burst
            || st == State::Execute || st == State::Maintain);
        if (wantBehind && NeedsBehind(s.bot) && GetBehind(ai, m, s))
        {
            result = TickResult::Acted;
        }
        else switch (st)
        {
            case State::Recover:
                // 等怒气：什么都不放，而且**不让引擎插**（否则它会把怒气换成自己的技能）。
                //   唯一例外是"没怒又够不着"：那就先让引擎把位置带过去，否则永远空等（0 怒 + 远距离 = 死锁）。
                //   [2026-11-01 站长口径] 登记为有意等资源（战士每 tick 都 `SetFacingToObject`，
                //   Hold 期间朝向不会冻住）；这一 tick 引擎插一手只会把怒气花在低价值技能上。
                if (s.dist > float(TP(m, "range_melee", 6.5)))
                    result = TickResult::Decline;
                else
                    result = HoldWait(m, "rage-wait");
                break;

            case State::Aoe:
                // 横扫（战斗姿态）→ 旋风斩（狂暴姿态，武器战放不出就往下落）→ 顺劈（怒气够才用）
                if (CastFirst(ai, m, s, { "sweeping strikes" }))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "whirlwind" }))
                    result = TickResult::Acted;
                else if (RageReal(s) >= int(TP(m, "cleave_rage", 60.0)) && TrySwing(ai, m, s, "cleave"))
                    result = TickResult::Acted;
                else
                    result = TickWarriorMaintain(ai, m, s);
                break;

            case State::Burst:
                // 饰品 → 死亡之愿（狂暴）→ 鲁莽（学会了才放；要狂暴姿态，放不出就落下一手）
                //   → 核心（武器=致死 / 狂暴=嗜血）→ 都放完就回 Maintain 继续输出
                if (UseTrinket(ai, m, s))
                    result = TickResult::Acted;
                else if (m->spec == Spec::Fury && CastFirst(ai, m, s, { "death wish" }))
                    result = TickResult::Acted;
                else if (MeleeLearned(ai, s.bot, m, "recklessness")
                    && CastFirst(ai, m, s, { "recklessness" }))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { m->spec == Spec::Fury ? "bloodthirst" : "mortal strike" }))
                    result = TickResult::Acted;
                else
                    result = TickWarriorMaintain(ai, m, s);
                break;

            case State::Execute:
                // 低血段：先打斩杀（核心对斩杀有 TargetAuraState=2 的门，只有目标 <20% 血才成立）。
                //   放不出（怒气不够）就交回引擎 —— 这个窗口里别再拿怒气去换非斩杀技能。
                if (CastFirst(ai, m, s, { "execute" }))
                    result = TickResult::Acted;
                else
                    result = TickResult::Decline;
                break;

            case State::Approach:
                result = TickResult::Decline;   // 走位归引擎
                break;

            case State::Maintain:
                result = TickWarriorMaintain(ai, m, s);
                break;

            case State::Idle:
            default:
                result = TickResult::Decline;
                break;
        }

        MeleeLogTick(m, s, st);

        // [2026-11-01 站长口径·B] **假人场景里战士不给引擎留缝**（Decline → HoldWait）。
        //   病根：引擎在状态机 Decline 的 tick 里照常跑（`m_fsmCastLock` 只在 fsmHandled 时合上），
        //   而它的战士策略里挂着 "battle stance" 的 buff 动作（缺就补）。狂暴战要求 berserker stance
        //   ⇒ 引擎一切回战斗姿态，状态机下一拍再切回狂暴；核心的姿态切换把怒气压到
        //   "姿态/战术掌握"保留值（`SpellAuras.cpp` 的 FORM_*STANCE 分支；无天赋 = 0）
        //   ⇒ **每次切换怒气清零**。
        //   实测 fury mode=5 120 秒：`top=2458:51,2457:50,30335:4,1719:1`
        //   （berserker 51 + battle 50 = 101 个 GCD 全花在姿态上，嗜血只有 4 次）、dps=335.8；
        //   同轮 melee=98 ⇒ 白字没被饿着，是**怒气被切没了**，不是技能优先级问题。
        //   处置：场景内（`SkipEngine`）且已贴到近战位时，本 tick 一律登记"有意等"，
        //   引擎整 tick 不跑 ⇒ 姿态不再被它改。副本/线上没有场景登记 ⇒ 这段一个字节不生效。
        if (result == TickResult::Decline && s.target
            && s.dist <= float(TP(m, "range_melee", 6.5))
            && dpsfsm::SkipEngine(s.bot->GetGUIDLow()))
            result = HoldWait(m, "scenario-no-engine");

        return result;
    }

    // --------------------------------------------------------------------------
    // 盗贼：Idle → Recover（能量 < enter，回到 exit）→ Aoe（pack10）→ Burst（仇恨 Open + 间隔到）
    //       → Approach（够不着）→ Maintain。
    //   TBC 盗贼没有真正的群伤（刀扇是 WLK）⇒ Aoe 就是把剑刃乱舞/冲动这两张 CD 技顶到最前，
    //   之后完全复用单体表（与 legacy 同一口径）。
    // --------------------------------------------------------------------------
    State EvalRogue(BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;
        if (!s.bot->CanReachWithMeleeAttack(s.target))
            return State::Approach;

        int const energyEnter = int(TP(m, "energy_enter", 20.0));
        int const energyExit = int(TP(m, "energy_exit", 40.0));
        bool const alreadyRecover = (m->state == State::Recover);
        if (alreadyRecover ? (s.energy < energyExit) : (s.energy < energyEnter))
            return State::Recover;

        if (AoeCount10(s, m) >= AoEPack(m))
            return State::Aoe;

        time_t const now = time(nullptr);
        if (now < m->burstUntil)
            return State::Burst;
        if (threat == ThreatLevel::Open
            && now - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0)))
            return State::Burst;

        if (s.dist > float(TP(m, "range_melee", 6.5)))
            return State::Approach;

        return State::Maintain;
    }

    // Maintain 动作表（顺序，命中即停）：
    //   ① 切割（剩余 < snd_refresh 且星够 snd_cp）→ ② 满星且能量 >= fin_energy 放终结技
    //   → ③ 满星但能量不够 ⇒ Hold（等能量、不攒星）→ ④ 攒星：刺杀毁伤 / 其他邪恶攻击。
    ai::dpsfsm::TickResult TickRogueMaintain(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        bool const assassination = (m->spec == Spec::Assassination);
        int const finCp = std::max(1, std::min(5, int(TP(m, "fin_cp", 5.0))));
        int const finCost = SpellCost(ai, m, assassination ? "envenom" : "eviscerate");
        int const finEnergy = std::max(finCost, int(TP(m, "fin_energy", double(finCost))));
        bool const dumpCombo = s.targetHp <= float(TP(m, "fin_dump_hp", 25.0))
            && s.combo >= std::max(1, int(TP(m, "fin_dump_cp", 2.0)));

        // ① 切割常驻：单位目标必须是**当前敌人** —— 核心对连击点法术要求
        //   unitTarget == GetComboTargetGuid()，对自己放会判 NO_COMBO_POINTS(73)（legacy 实测切割整场 0 次）。
        int const sndRefreshMs = int(TP(m, "snd_refresh", 3.0) * 1000.0);
        int const sndCp = int(TP(m, "snd_cp", 4.0));
        if (!dumpCombo && TryTable(ai, m, s, {
                { "slice and dice", nullptr, nullptr, sndRefreshMs, nullptr, sndCp, 0 } }))
            return TickResult::Acted;

        // ② 满星或目标即将死亡：先泄星，避免短战斗一直等五星。
        if (s.combo >= finCp || dumpCombo)
        {
            if (s.energy >= finEnergy)
            {
                // 刺杀毒伤：核心要求目标身上有中毒状态（TargetAuraState=16），假人/没上毒的怪永远不成立
                //   （legacy 实测 res=106）⇒ 放不出就剔骨兜底，别让满星烂在手里。
                if (assassination ? CastFirst(ai, m, s, { "envenom", "eviscerate" })
                                  : CastFirst(ai, m, s, { "eviscerate" }))
                    return TickResult::Acted;
                return TickResult::Decline;     // 不在射程/条件不满足 ⇒ 交回引擎走位
            }
            return HoldWait(m, "combo-energy-wait");
        }

        // ③ 攒星：毁伤要求匕首 + 背后（随机 bot 经常不满足）⇒ 一定留邪恶攻击兜底，
        //   否则整场 0 施法（legacy 实测 assassination 40 秒 casts=0）。
        if (assassination ? CastFirst(ai, m, s, { "mutilate", "sinister strike" })
                          : CastFirst(ai, m, s, { "sinister strike" }))
            return TickResult::Acted;

        return TickResult::Decline;
    }

    ai::dpsfsm::TickResult TickRogueFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        if (s.casting)
        {
            MeleeLogTick(m, s, m->state);
            return TickResult::Acted;
        }

        // 朝向同上（战士那段注释）：Hold 时引擎不跑，没人替 bot 转向，普攻会全部 BAD_FACING
        if (s.target && s.target != s.bot)
            ai::dpsfsm::FaceForCombat(s.bot, s.target);

        ThreatLevel const threat = EvalThreat(m, s);
        State const st = EvalRogue(m, s, threat);

        if (st == State::Burst && m->state != State::Burst)
        {
            m->lastBurst = time(nullptr);
            m->burstUntil = m->lastBurst + time_t(TP(m, "burst_window", 6.0));
        }
        m->state = st;

        TickResult result = TickResult::Decline;

        bool const wantBehind = (st == State::Aoe || st == State::Burst || st == State::Maintain);
        if (wantBehind && NeedsBehind(s.bot) && GetBehind(ai, m, s))
        {
            result = TickResult::Acted;
        }
        else switch (st)
        {
            case State::Recover:
                // 等能量：什么都不放、也不让引擎插（同战士的 Recover）；
                //   够不着时例外（让引擎把位置带过去，别空等）。
                //   [2026-11-01 站长口径] 登记为有意等资源（盗贼 tick 开头已 `SetFacingToObject`）。
                if (s.dist > float(TP(m, "range_melee", 6.5)))
                    result = TickResult::Decline;
                else
                    result = HoldWait(m, "energy-wait");
                break;

            case State::Aoe:
                // 剑刃乱舞 → 冲动 → 落回单体表（TBC 盗贼"群伤"就这两张 CD 技）
                if (CastFirst(ai, m, s, { "blade flurry" }))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "adrenaline rush" }))
                    result = TickResult::Acted;
                else
                    result = TickRogueMaintain(ai, m, s);
                break;

            case State::Burst:
                // 饰品 → 冷血（刺杀）/ 冲动 → 剑刃乱舞 → 落回单体表
                if (UseTrinket(ai, m, s))
                    result = TickResult::Acted;
                else if (m->spec == Spec::Assassination
                    ? CastFirst(ai, m, s, { "cold blood" })
                    : CastFirst(ai, m, s, { "adrenaline rush" }))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "blade flurry" }))
                    result = TickResult::Acted;
                else
                    result = TickRogueMaintain(ai, m, s);
                break;

            case State::Approach:
                CloseToMelee(ai, m, s);
                result = TickResult::Decline;
                break;

            case State::Maintain:
                result = TickRogueMaintain(ai, m, s);
                break;

            case State::Idle:
            default:
                result = TickResult::Decline;
                break;
        }

        MeleeLogTick(m, s, st);
        return result;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] 术士 · 毁灭（Destruction）—— mode=5 的第五张职业图
    //   毁灭是三系里最简单的一系：**主输出只有暗影箭**（shadow bolt），DoT / 燃烧只是
    //   "这一手比暗影箭更值"时的补充。Affliction / Demonology **不接**：
    //   它们继续走 legacy `TickWarlock`（`Tick()` 里不进这张图 ⇒ 行为一个字节都不动）。
    //
    //   口径（2026-11-01 站长，逐条对应）：
    //     ① 诅咒位：目标身上没有任何诅咒 ⇒ 元素诅咒（法系团体收益，比痛苦诅咒更值）；
    //     ② DoT 只在"每 GCD 预期收益 > 暗影箭"时才上 —— 先用**简化判据**：
    //        目标预期存活 > dot_min_lifetime（默认 8 秒）才值得补腐蚀/献祭；
    //     ③ 生命分流（life tap）= **资源填充**：血 > lifetap_hp(55) 且蓝缺口 > lifetap_deficit(2000)
    //        时，用一个 GCD 换蓝；这一手只在"蓝真的不够继续读暗影箭"时抢，不提前换
    //        （提前换 = 白丢一个 GCD，实测直接把 dps 打下来）；
    //     ④ 仇恨**贴着上限跑**（不是压低）：threat_target_ratio(0.95) 以内照打，
    //        越线才收高威胁牌（Throttle 效果）；进爆发前先**预判**：
    //        myThreat + 预计爆发仇恨 > 坦克 ⇒ 先交灵魂碎裂（soul shatter）再爆发；
    //     ⑤ 灵魂碎裂每场战斗只能交一次（长 CD），且战斗时长必须 ≥ shatter_min_engage_ms(20s)：
    //        开局就交等于把牌打空，真正需要的时候反而不在手上。
    //
    //   可复用的现成口径（不重新发明）：`EvalThreat` 的三档、`CastFirst`/`TryCastSelf`/`Ready`、
    //   `AffordSpell`（SpellEntry->manaCost 与当前法力绝对值比）、`SummonPetIfNeeded`/`CommandPetAttack`、
    //   `AuraStacks`（任意 rank 的 debuff 叠层）、`UseTrinket`/`UseManaPotion`。
    //   `FillCand`/`PickFill` 是**按 GCD 窗口排程**的填充筛选器（奥法 3+3 专用，窗口 = 叠层 debuff 剩余）；
    //   毁灭是按固定优先级出手，没有"窗口放得下什么"的问题 ⇒ 不复用，避免把两套语义缝在一起。
    // ==========================================================================

    // [2026-11-01 站长口径] 仇恨线：术士是"贴着上限跑"，不是"离坦克远一点"。
    //   EvalThreat 的通用 Throttle 档（threat_throttle 默认 0.80）是法师的"高威胁牌"线，
    //   对术士过保守（0.80 就收手 = 白让出 15% 的仇恨空间）⇒ 术士真正要收手的位置单独由
    //   threat_target_ratio（默认 0.95）决定。
    //   假人 / 单人 / 状态机独占（SkipEngine）⇒ 没有坦克就没有"上限"可贴，恒放开。
    // [2026-11-08 修·中间那版"全场扫描"不可用]
    //   病根：上一版把判据从"当前目标"扩成"30 码内**所有**敌对"，还一度写成
    //     `CountEngagedHostilesNear(ai, bot, 30.0f, &engaged)` —— 那个函数只有 3 个参数
    //     （没有 out 列表），返回值被丢掉、`engaged` 永远是空表 ⇒ 恒 true（仇恨上限整段失效）；
    //     改成 `CountHostilesNear(..., &engaged)` 之后又变成"扫到没进战的怪也算"：
    //     旁边站着没动的怪坦克当然没有仇恨 ⇒ 术士整场不敢爆发（比原来更糟）。
    //   现在的口径（保留原语义，只加"我自己已经压了仇恨的怪"）：
    //     · 当前目标：沿用原判据 `myThreat <= tankThreat * ratio`（坦克没仇恨 ⇒ 不设限）；
    //     · 其它**已进战**的怪：只有当**我已经有仇恨**时才审（不是我的怪不归我管），
    //       坦克在那只怪上没有仇恨、或我贴到 ratio 以上 ⇒ 收手。
    bool WarlockThreatOk(BotMem* m, Snapshot& s)
    {
        if (dpsfsm::SkipEngine(s.bot->GetGUIDLow()) || !s.tankAlive) return true;
        PlayerbotAI* const ai = s.bot->GetPlayerbotAI();
        if (!ai)
            return true;
        float const ratio = float(TP(m, "threat_target_ratio", 0.95));

        // ① 当前目标（原判据，一个字节不改）
        if (AttackAction::ShouldControlThreat(ai, s.bot, s.target)
            && (s.tankThreat <= 0.0f || s.myThreat > s.tankThreat * ratio)) return false;

        // ② 其它已进战、且我已经压了仇恨的怪
        std::vector<Unit*> engaged;
        CountHostilesNear(ai, s.bot, 30.0f, &engaged, true);
        for (Unit* u : engaged)
        {
            if (!u || !u->IsAlive() || u == s.target
                || !AttackAction::ShouldControlThreat(ai, s.bot, u))
                continue;
            float const myThreat = u->getThreatManager().getThreat(s.bot);
            if (myThreat <= 0.0f)
                continue;                       // 这只不是我在压：不归我收手
            bool const rankedTankCeiling = AttackAction::UsesRankedTankCeiling(u, s.bot);
            if (rankedTankCeiling && AttackAction::WaitingForTankThreat(ai, s.bot, u)) return false;
            float const tankThreat = ThreatValue::GetTankThreat(ai, u, rankedTankCeiling ? 1u : 0u);
            if (tankThreat <= 0.0f || myThreat > tankThreat * ratio)
                return false;
        }
        return true;
    }

    // ==========================================================================
    // [2026-11-08 站长口径] **腐蚀之种的爆炸仇恨预算**（不是 DoT 那份，也不是魔法倍数）。
    // --------------------------------------------------------------------------
    // 病根：上一版只扫"bot 周围 15 码"、拿既有仇恨乘 1.5 —— 两个都不是真实数据：
    //   ① 爆炸中心是**种子目标**，不是 bot；② 半径/伤害/系数/威胁倍率都在 DB/DBC 里。
    //
    // 真实口径（全部从 spell_template / spellradius.dbc / 核心同一个函数取）：
    //   · **学会的是 27243**（Seed of Corruption，挂 DoT/aura）；**爆炸是 27285**
    //     （核心 `Warlock.cpp → SeedOfCorruption` 里固定 cast 的 `SPELL_SEED_DAMAGE`）。
    //     27243 的 Effect0 是 APPLY_AURA，绝不能拿它去找 SCHOOL_DAMAGE。
    //   · 27285 的伤害 effect 在 `spell_template` 里是 `Effect1=2`（DB 列 1 = C++
    //     `Effect[0]`，SCHOOL_DAMAGE）；但**不要写死 0**：旧 bug 正是拿 27243 的
    //     Effect0 去找 SCHOOL_DAMAGE（27243 的 Effect0 是 APPLY_AURA），永远 false。
    //     这里扫描 0..2 找 SCHOOL_DAMAGE，基础伤害 `CalculateSimpleValue(effect)`，
    //     半径 = `EffectRadiusIndex[effect]` → `spellradius.dbc` 的 Radius，
    //     伤害加成走**核心同一个函数** `Unit::SpellDamageBonusDone()`（含法术强度系数
    //     `effectBonusCoefficient`、易伤等，与真实落地同一条路径），
    //     威胁倍率走 `SpellMgr::GetSpellThreatMultiplier()`（与 `Unit::HandleDamageDealt`
    //     里 `AddThreat(damage * GetSpellThreatMultiplier(...))` 完全一致），
    //     再乘 `Unit::ApplyTotalThreatModifier()`（救赎/狡诈等威胁光环）与
    //     `Unit::GetCritMultiplier()`（法术暴击 1.5x，毁灭的 Ruin 会更高；预算取暴击上界）。
    //   · 爆炸对半径内**每个**敌人各算一份（27285 不在核心"均摊伤害"的名单里，见
    //     `Spell::EffectSchoolDMG`），所以每个被炸到的目标都会新增一份威胁。
    //   · **链爆**：已经挂着种子的敌人也会炸，它的爆炸中心在它自己身上、半径相同 ⇒
    //     某个敌人可能同时吃到"新种子 + 若干颗旧种子"的多份伤害。这里按几何关系
    //     逐目标累加"可能命中它的爆炸次数"，不猜时间、不猜谁先炸（上界）。
    //
    // 判据（方向不能反）：`myThreat + Σ(爆炸伤害 × 倍率) <= tankThreat × ratio`。
    //   ratio 是**坦克威胁的安全系数**（0.95 = 预算最多用到坦克的 95%），不是乘在
    //   自己威胁上的放大系数。任何一个被炸到的精英目标坦克还没有仇恨 ⇒ 不放；
    //   非精英跳过预算，但其种子链爆仍计入对精英的伤害。半径/法术读不到 ⇒ 不放并留诊断。
    // ==========================================================================
    bool WarlockSeedThreatSafe(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!ai || !m || !s.bot || !s.target || !s.target->IsAlive())
            return false;
        // 学会的那条是 27243（DoT/aura）；这里只拿它证明"学会了"，不拿它当爆炸数据。
        uint32 const learnedSeedId = SpellId(ai, s.bot, m, "seed of corruption", false);
        if (!learnedSeedId || s.target->GetSpellAuraHolder(learnedSeedId, s.bot->GetObjectGuid()))
            return false;
        SpellEntry const* explosion = sServerFacade.LookupSpellInfo(ai::dpsfsm::policy::kSeedExplosionSpell);
        if (!explosion)
        {
            uint32 const nowSafe = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            if (!m->wlSeedRadiusLogAt || WorldTimer::getMSTimeDiff(m->wlSeedRadiusLogAt, nowSafe) >= 60000)
            {
                m->wlSeedRadiusLogAt = nowSafe;
                sLog.outError("[DPSFSM-WARLOCK] %s seed=%u 找不到爆炸法术 %u ⇒ 不预测、不放种子",
                    s.bot->GetName(), learnedSeedId, ai::dpsfsm::policy::kSeedExplosionSpell);
            }
            return false;
        }

        // 爆炸的伤害 effect 不一定是 index 0：扫描 3 个 effect，找不到就按不安全处理。
        uint32 const effects[3] = {
            explosion->Effect[EFFECT_INDEX_0],
            explosion->Effect[EFFECT_INDEX_1],
            explosion->Effect[EFFECT_INDEX_2],
        };
        int const effectIdx = ai::dpsfsm::policy::FindEffectIndex(effects, SPELL_EFFECT_SCHOOL_DAMAGE);
        if (effectIdx < 0)
        {
            uint32 const nowSafe = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            if (!m->wlSeedRadiusLogAt || WorldTimer::getMSTimeDiff(m->wlSeedRadiusLogAt, nowSafe) >= 60000)
            {
                m->wlSeedRadiusLogAt = nowSafe;
                sLog.outError("[DPSFSM-WARLOCK] %s boom=%u 没有 SCHOOL_DAMAGE effect（e0=%u e1=%u e2=%u）⇒ 不放种子",
                    s.bot->GetName(), ai::dpsfsm::policy::kSeedExplosionSpell,
                    effects[0], effects[1], effects[2]);
            }
            return false;
        }
        SpellEffectIndex const effect = SpellEffectIndex(effectIdx);

        SpellRadiusEntry const* radiusEntry = sSpellRadiusStore.LookupEntry(explosion->EffectRadiusIndex[effect]);
        float const blastRadius = GetSpellRadius(radiusEntry);
        if (blastRadius <= 0.0f)
        {
            uint32 const nowSafe = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            if (!m->wlSeedRadiusLogAt || WorldTimer::getMSTimeDiff(m->wlSeedRadiusLogAt, nowSafe) >= 60000)
            {
                m->wlSeedRadiusLogAt = nowSafe;
                sLog.outError("[DPSFSM-WARLOCK] %s boom=%u effect=%d radiusIndex=%u 读不到爆炸半径 ⇒ 不预测、不放种子",
                    s.bot->GetName(), ai::dpsfsm::policy::kSeedExplosionSpell, effectIdx,
                    explosion->EffectRadiusIndex[effect]);
            }
            return false;
        }

        float const threatMul = sSpellMgr.GetSpellThreatMultiplier(explosion);
        // 核心 `Unit::HandleDamageDealt()` 的威胁 = damage × spellThreatMultiplier，再经
        //   `ThreatCalcHelper::CalcThreat()` 应用 `ApplyTotalThreatModifier()`；预算用同一份口径。
        float const threatModifier = s.bot->ApplyTotalThreatModifier(1.0f, GetSpellSchoolMask(explosion));
        float const threatMod = threatModifier > 0.0f ? threatModifier : 1.0f;
        // 暴击上界：法术默认 1.5x，毁灭的 Ruin 等天赋会提高；预算按"每一发都暴击"取上界。
        float critMultiplier = s.bot->GetCritMultiplier(GetSpellSchoolMask(explosion), 0, explosion, false);
        if (!(critMultiplier >= 1.0f))
            critMultiplier = 1.0f;
        float const ratio = float(TP(m, "threat_target_ratio", 0.95));
        // 伤害取**最大掷骰**（保守上界）：核心落地值是 `简单值 + urand(0, EffectDieSides-1)`。
        int32 baseDamage = explosion->CalculateSimpleValue(effect);
        if (explosion->EffectDieSides[effect] > 0)
            baseDamage += explosion->EffectDieSides[effect] - 1;
        if (baseDamage <= 0)
            return false;

        Unit* const primary = s.target;

        // 候选：以 bot 为中心扫一次（半径 = 到种子的距离 + 爆炸半径），再按"到种子目标的距离"过滤。
        //   `CountHostilesNear` 与 pack/AoE 判据同一份过滤（敌对 + 存活 + 假人场景目标），
        //   不用另一套扫描口径。
        float const scanRange = s.bot->GetDistance(primary) + blastRadius + 5.0f;
        std::vector<Unit*> nearby;
        CountHostilesNear(ai, s.bot, scanRange, &nearby);

        // ① 会被**新种子**炸到的目标（爆炸中心 = primary，不是 bot）
        std::vector<Unit*> blast;
        for (Unit* u : nearby)
        {
            if (!u || !u->IsAlive() || u == s.bot
                || !ai::spelladmission::CanAffect(s.bot, explosion, u))
                continue;
            float const dx = u->GetPositionX() - primary->GetPositionX();
            float const dy = u->GetPositionY() - primary->GetPositionY();
            float const dz = u->GetPositionZ() - primary->GetPositionZ();
            if (!ai::dpsfsm::policy::WithinRadius(dx, dy, dz, blastRadius))
                continue;
            blast.push_back(u);
        }
        if (std::none_of(blast.begin(), blast.end(), [&](Unit* unit)
            { return unit != primary && (partypos::EngagedByParty(s.bot, unit) || dpsfsm::SkipEngine(s.bot->GetGUIDLow())); }))
            return false;
        if (dpsfsm::SkipEngine(s.bot->GetGUIDLow())
            || !AttackAction::ShouldControlThreat(ai, s.bot))
            return true;

        // ② 已经挂着种子、可能链爆的敌人（它的爆炸中心在它自己身上）
        std::vector<Unit*> seeded;
        for (Unit* u : nearby)
        {
            if (!u || !u->IsAlive() || u == primary)
                continue;
            if (!u->GetSpellAuraHolder(learnedSeedId, s.bot->GetObjectGuid()))
                continue;
            seeded.push_back(u);
        }

        for (Unit* victim : blast)
        {
            if (targetpolicy::IgnoresAll(PossibleAttackTargetsValue::IgnoreModeOf(victim))) return false;
            if (!AttackAction::ShouldControlThreat(ai, s.bot, victim)) continue;
            // 这一发新种子对 victim 的真实伤害（核心同一个加成函数；virgin 目标也要算）
            uint32 damage = uint32(baseDamage > 0 ? baseDamage : 0);
            damage = s.bot->SpellDamageBonusDone(victim, GetSpellSchoolMask(explosion), explosion,
                effect, damage, SPELL_DIRECT_DAMAGE);
            if (!damage)
                damage = uint32(baseDamage);

            int explosions = 1;                 // 新种子自己这一发
            for (Unit* src : seeded)
            {
                if (src == victim)
                {
                    // 自己身上那颗也会炸到自己（中心的敌人同样吃伤害）
                    ++explosions;
                    continue;
                }
                float const sx = src->GetPositionX() - victim->GetPositionX();
                float const sy = src->GetPositionY() - victim->GetPositionY();
                float const sz = src->GetPositionZ() - victim->GetPositionZ();
                if (ai::dpsfsm::policy::WithinRadius(sx, sy, sz, blastRadius))
                    ++explosions;
            }

            float const myThreat = victim->getThreatManager().getThreat(s.bot);
            bool const rankedTankCeiling = AttackAction::UsesRankedTankCeiling(victim, s.bot);
            if (AttackAction::WaitingForTankThreat(ai, s.bot, victim)) return false;
            float const tankThreat = ThreatValue::GetTankThreat(ai, victim, rankedTankCeiling ? 1u : 0u);
            bool const safe = ai::dpsfsm::policy::SeedThreatBudgetOk(
                myThreat, tankThreat, float(damage), threatMul, threatMod,
                critMultiplier, explosions, ratio);
            if (!safe)
            {
                uint32 const nowSafe = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                if (!m->wlSeedThreatLogAt || WorldTimer::getMSTimeDiff(m->wlSeedThreatLogAt, nowSafe) >= 30000)
                {
                    m->wlSeedThreatLogAt = nowSafe;
                    float const predicted = myThreat
                        + float(damage) * threatMul * threatMod * critMultiplier * float(explosions);
                    sLog.outError("[DPSFSM-WARLOCK] %s 种子爆炸仇恨不足：tgt=%s boom=%u eff=%d r=%.1f dmg=%u x%d "
                                  "my=%.0f tank=%.0f need=%.0f budget=%.0f mul=%.2f mod=%.2f crit=%.2f",
                        s.bot->GetName(), victim->GetName(), ai::dpsfsm::policy::kSeedExplosionSpell,
                        effectIdx, blastRadius, damage, explosions, myThreat, tankThreat,
                        predicted, tankThreat * ratio, threatMul, threatMod, critMultiplier);
                }
                return false;
            }
        }

        return true;
    }

    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, Unit* target)
    {
        if (!spell) return false;
        if (spell->Id == 27243)
        {
            Snapshot seed;
            seed.bot = bot;
            seed.target = target;
            return WarlockSeedThreatSafe(bot->GetPlayerbotAI(), Mem(bot->GetGUIDLow()), seed);
        }
        if (target && target != bot && !IsPositiveSpell(spell, bot, target))
            for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                if (spell->EffectChainTarget[effect] > 1
                    && spell->EffectImplicitTargetA[effect] == TARGET_UNIT_ENEMY)
                    return FsmAreaCanAffect(bot, spell, target->GetPositionX(),
                        target->GetPositionY(), target->GetPositionZ(), true, target);
        return FsmAreaCanAffect(bot, spell, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }

    bool CanStartDamageArea(Player* bot, SpellEntry const* spell, float x, float y, float z)
    {
        return FsmAreaCanAffect(bot, spell, x, y, z);
    }

    // [2026-11-01 站长口径] "目标预期存活"的简化估计（DoT 判据的输入）：
    //   用**同一目标**最近一次观测的血量斜率推"还要几秒打完"。
    //   为什么要它：DoT 的收益 = 还能跳几下；目标马上要死时补腐蚀等于白丢一个 GCD
    //   （直接暗影箭就打死了）。返回值：<0 = 还没有斜率（开局第一 tick，按"还很久"处理）；
    //   9999 = 血量没在掉（假人/坦克在扛），视为长命目标。
    int WarlockDotLifetimeSec(BotMem* m, Snapshot& s)
    {
        if (!s.target)
            return 0;
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        ObjectGuid const guid = s.target->GetObjectGuid();
        if (m->dotTarget != guid || !m->dotPrevAt)
        {
            m->dotTarget = guid;
            m->dotPrevHp = s.targetHp;
            m->dotPrevAt = safeNow;
            m->dotLastLifeSec = -1;
            return -1;
        }
        uint32 const dt = WorldTimer::getMSTimeDiff(m->dotPrevAt, safeNow);
        if (dt < 1000)
            return m->dotLastLifeSec;             // 1 秒采一次，别每 tick 都算斜率
        float const dropped = m->dotPrevHp - s.targetHp;
        m->dotPrevHp = s.targetHp;
        m->dotPrevAt = safeNow;
        if (dropped <= 0.01f)
        {
            m->dotLastLifeSec = 9999;             // 血没掉（被扛着/刚上手）⇒ 长命
            return m->dotLastLifeSec;
        }
        float const perSec = dropped * 1000.0f / float(dt);      // 每秒掉多少 %
        float const life = s.targetHp / std::max(0.01f, perSec);
        m->dotLastLifeSec = int(std::min(9999.0f, life));
        return m->dotLastLifeSec;
    }

    // [2026-11-01 站长口径] 状态转移只看 Snapshot + TP，不读世界、不打日志：
    //   Idle → Recover(蓝见底/该换蓝) → Aoe(群架) → Burst(仇恨有量 && 间隔到) → Approach(射程) → Maintain
    //   两处与口述顺序一致但**有意**保留的细节：
    //     · Prep（护甲/宠物）放在最前：这是"开打前"的准备，缺了它整场都少一块输出；
    //     · Approach 放在 Burst 之前：出射程时先走位，否则爆发牌全打在 OUT_OF_RANGE 上，白丢 GCD。
    // [2026-11-08 站长口径] **恶魔牺牲在身 = 故意的无宠状态**，不是"缺宠物"：
    //   补一只新恶魔会驱散 18788 的增益（增益本身就是把宠物吃了换来的）。判据只读光环，
    //   与 `SummonPetIfNeeded()` 里的拦截同一份口径 —— 两边都改才不会"状态机想补、召唤被拦"。
    namespace {
    bool WarlockSacrificeActive(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        (void)ai;
        (void)m;
        // 与 SummonPetIfNeeded 共用同一份"实际光环"实现，避免两处口径漂移。
        return WarlockSacrificeAuraActive(s.bot);
    }
    } // namespace (WarlockSacrificeActive)

    State EvalWarlock(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;

        // ⓪ 开打前准备：恶魔护甲（fel armor，没学会就不算"缺"）或宠物不在场
        bool const needArmor = SpellId(ai, s.bot, m, "fel armor", false)
            && AuraRemain(ai, m, s, "fel armor") == 0;
        bool const needPet = !PetPresent(s) && !WarlockSacrificeActive(ai, m, s);
        if (needArmor || needPet)
            return State::Prep;

        // ① 资源：蓝见底 ⇒ Recover（life tap 是资源填充，见 Tick 的动作表）
        if (s.power < float(TP(m, "recover_power", 12.0)))
            return State::Recover;

        // ② 群架
        if (AoeCount30(s, m) >= AoEPack(m))
            return State::Aoe;

        // ③ 射程：先到位再谈爆发
        if (RangedDistance(s) > partypos::RangedRotationRange(s.bot, 30.0f))
            return State::Approach;

        // ④ 爆发：仇恨还有余量（贴着 0.95 上限跑）+ burst_interval 到
        //    EvalThreat 的 Wait（≥95% 坦克）是硬线；Throttle 档不拦爆发 —— 术士的收手线由
        //    threat_target_ratio 决定（这就是"贴着上限跑"的含义）。
        time_t const now = time(nullptr);
        if (now < m->burstUntil)
            return State::Burst;
        if (threat != ThreatLevel::Wait && WarlockThreatOk(m, s)
            && now - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0)))
            return State::Burst;

        return State::Maintain;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] 术士 · 痛苦（Affliction）+ 恶魔（Demonology）
    //   两系**复用毁灭的骨架**（同一份 TickWarlockFsmCore / 同一套 TP 键 / 同一条日志前缀），
    //   只把"单体输出表"换成 DoT 续期表、把群架档换个打法：
    //
    //   痛苦：**没有心爆式锚点 ⇒ 不需要时间轮**
    //     DoT 到期续期（剩余 < refresh_dot 就补）+ 剩余 GCD 用 drain life / shadow bolt 填。
    //     顺序：诅咒位（无诅咒 ⇒ 元素诅咒）→ 腐蚀 → 吸血（siphon life）→ 痛苦无常（UA）→ 填充。
    //     每条 DoT 都要过"每 GCD 预期收益 > 填充技"的简化判据：目标预期存活 > dot_min_lifetime(8s)
    //     （存活用血量斜率估，读不到就当长命）。生命分流 = 资源填充。
    //     多目标：先给 30 码内**血量最多的前 multidot_max(5) 个**都铺上腐蚀，再谈单体；超过 5 个不扩。
    //
    //   恶魔：复杂度介于毁灭与痛苦之间
    //     Prep：恶魔护甲（缺则补）+ 召唤恶魔卫士（未学会退小鬼）—— 与毁灭共用同一段 Prep；
    //     Maintain：诅咒位 → 腐蚀 → 暗影箭填充；宠物持续咬当前目标（CommandPetAttack）；
    //     爆发：饰品 + 恶魔牺牲（学会了、且宠物不是刚召唤的）或直接暗影箭；回蓝同样靠生命分流。
    // ==========================================================================

    // [DPSFSM-WARLOCK] 的 spec= 标签（验收脚本按它切日志）。
    char const* WarlockSpecTag(Spec sp)
    {
        switch (sp)
        {
            case Spec::Affliction:  return "aff";
            case Spec::Demonology:  return "demo";
            case Spec::Destruction: return "destro";
            default:                return "?";
        }
    }

    // 目标身上"术士这一套"的 DoT/诅咒已挂几个（只给日志 dots= 用，不参与任何决策）。
    int WarlockDotCount(PlayerbotAI* ai, Player* bot, BotMem* m, Unit* u)
    {
        if (!u)
            return 0;
        static char const* kDots[] = {
            "corruption", "siphon life", "unstable affliction", "immolate",
            "curse of the elements", "curse of shadows", "curse of agony", "curse of doom",
        };
        int n = 0;
        for (char const* d : kDots)
            if (AuraStacks(ai, bot, m, d, u) > 0)
                ++n;
        return n;
    }

    // [2026-11-01 站长口径] 痛苦·多目标：**按 `Snapshot::NearbyEnemy` 列表执行**，
    //   取**血量最高的前 multidot_max(5) 个**才铺（超过 5 个不扩）。列表来自快照侧现成的
    //   `possible targets`（与 CountHostilesNear 同一份过滤：敌对 + 存活 + 射程内 + 假人场景
    //   只数自己这一轮声明的目标），所以副本里也用同一套"看得见的敌人"。
    //   排序用**当前绝对血量**降序：血最多的死得最慢 ⇒ 铺上去的腐蚀跳得最多。
    //   跳过：① 当前目标交给单体表；② 腐蚀剩余 > `refresh_dot` 的（重复铺会顶掉上一颗）；
    //         ③ **仇恨档位不是 Open** 的（给马上要 OT 的怪补 DoT = 把仇恨再顶高一截）。
    //   返回 true = 本 tick 真的铺出一颗（占掉 GCD）；outCount = 参与铺场的敌人数（日志 multi=）。
    bool WarlockMultiCorruption(PlayerbotAI* ai, BotMem* m, Snapshot& s, int& outCount)
    {
        outCount = 1;
        int const cap = int(TP(m, "multidot_max", 5.0));
        int const minTargets = int(TP(m, "multidot_min_targets", 2.0));
        if (cap <= 1 || minTargets <= 1 || s.pack30 < minTargets || KargathSingleTarget(s.bot))
            return false;
        if (s.nearby.empty())           // 没有列表（非多目标专精/视野里没敌人）⇒ 不做
            return false;

        int const refreshMs = int(TP(m, "refresh_dot", 3000.0));
        int placed = 0;
        int seen = 0;
        for (Snapshot::NearbyEnemy const& e : s.nearby)
        {
            if (placed >= cap)
                break;
            ++placed;
            ++seen;
            if (s.target && e.guid == s.target->GetObjectGuid())
                continue;               // 当前目标交给单体 DoT 表（那里有续期判据）
            if (!e.threatOpen)
                continue;               // 仇恨档位不是 Open ⇒ 不给新 DoT
            if (e.dotFull)
                continue;               // 已经满 DoT ⇒ 跳过
            Unit* u = s.bot->GetMap() ? s.bot->GetMap()->GetUnit(e.guid) : nullptr;
            if (!u || !u->IsAlive())
                continue;               // 列表是快照，目标可能已经死了/走了
            if (TargetAuraRemain(ai, s.bot, m, "corruption", u) > refreshMs)
                continue;               // 还早 ⇒ 不动（同一目标重复铺会顶掉上一颗）
            if (TryCast(ai, m, s, "corruption", u))
            {
                outCount = seen;
                return true;
            }
        }
        outCount = seen ? seen : 1;
        return false;
    }

    // [2026-11-01 站长口径] 恶魔牺牲（demonic sacrifice 18788）的"能不能交"判据：
    //   ① 学会了（SpellId 为 0 就静默跳过，不打"没有可用技能"的错日志）；
    //   ② 增益还没在身上（重复交只是白杀一只宠物）；
    //   ③ 宠物在场，而且**不是刚召唤的**（demo_pet_min_ms 默认 8 秒）—— 刚召出来就牺牲等于把
    //      召唤那个 GCD 白扔；④ 开关 demo_sacrifice（默认 1）便于 A/B。
    //   ⚠️ 这个法术的目标是**自己的恶魔**（对着自己放会 BAD_TARGETS）⇒ 必须走 TryCastPet()。
    namespace {
    bool WarlockCanSacrifice(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 safeNow)
    {
        if (TP(m, "demo_sacrifice", 1.0) < 1.0)
            return false;
        if (!SpellId(ai, s.bot, m, "demonic sacrifice", false))
            return false;
        if (WarlockSacrificeActive(ai, m, s))
            return false;
        if (!PetPresent(s))
        {
            m->demoPetAt = 0;
            return false;
        }
        // 第一次看见宠物 ⇒ 从这里开始计时（准备阶段也要能走到牺牲，不能只靠
        //   TickWarlockFsmCore 里那次记账）。刚召出来的 8 秒内不牺牲。
        if (!m->demoPetAt)
        {
            m->demoPetAt = safeNow ? safeNow : 1;
            return false;
        }
        return WorldTimer::getMSTimeDiff(m->demoPetAt, safeNow)
            >= uint32(TP(m, "demo_pet_min_ms", 8000.0));
    }
    } // namespace (WarlockCanSacrifice)

    // [2026-11-01 站长口径] 痛苦 / 恶魔的状态转移（骨架与 EvalWarlock 同构，只差两处）：
    //   ① 痛苦的**群架不单开 Aoe 档**：多目标 = "多铺腐蚀"，落在 Maintain 里按血量前 5 铺，
    //      铺满自然回单体表 ⇒ 状态表上少一档、少一处会漂移的分支；
    //   ② 恶魔照旧用 Aoe（种子 + 暗影箭）：它的重心在宠物与暗影箭，不是铺 DoT。
    //   其余（Prep 的护甲/宠物、Recover 的换蓝、Burst 的碎裂预判）与毁灭共用同一份判据与 TP 键。
    State EvalWarlockDots(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;

        // ⓪ 开打前准备：恶魔护甲（没学会就不算"缺"）或宠物不在场
        //    [2026-11-08] 恶魔牺牲在身时"没宠物"是**故意的**（补宠会驱散增益）⇒ 不算缺。
        bool const needArmor = SpellId(ai, s.bot, m, "fel armor", false)
            && AuraRemain(ai, m, s, "fel armor") == 0;
        bool const needPet = !PetPresent(s) && !WarlockSacrificeActive(ai, m, s);
        if (needArmor || needPet)
            return State::Prep;

        // ① 资源：蓝见底 ⇒ Recover（life tap 是资源填充，见动作表）
        if (s.power < float(TP(m, "recover_power", 12.0)))
            return State::Recover;

        // ② 群架（只有恶魔单开这一档，理由见函数头）
        if (m->spec == Spec::Demonology && AoeCount30(s, m) >= AoEPack(m))
            return State::Aoe;

        // ③ 射程：先到位再谈爆发
        if (RangedDistance(s) > partypos::RangedRotationRange(s.bot, 30.0f))
            return State::Approach;

        // ④ 爆发：与毁灭同一份判据（仇恨贴着 0.95 上限跑 + burst_interval 到）
        time_t const now = time(nullptr);
        if (now < m->burstUntil)
            return State::Burst;
        if (threat != ThreatLevel::Wait && WarlockThreatOk(m, s)
            && now - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0)))
            return State::Burst;

        return State::Maintain;
    }

    // [2026-11-01 站长口径] 痛苦 / 恶魔的**单体输出表**（两系共用一份骨架，只差 DoT 清单与填充技）：
    //   痛苦：诅咒位 → 腐蚀 → 吸血 → 痛苦无常 → drain life 填充（shadow bolt 兜底）；
    //   恶魔：诅咒位 → 腐蚀 → 暗影箭填充。
    //   每条 DoT 走**同一个续期判据**：`TargetAuraRemain() < refresh_dot(3000ms)` 就补，
    //   不是"没挂才补"—— 这才是站长要的"到期续期"，旧口径会让 DoT 在到期的那一刻才想起来补。
    // [2026-11-01 实测修正] 诅咒位：用 TargetAuraRemain（任意 rank）判"有没有"，
    //   旧的 `AuraStacks()==0` 在"挂上了但读不到层数"时会每 tick 重放诅咒。
    //   另加保护：连续 2 次放出去仍读不到 ⇒ 退避 30 秒，避免整场空转。
    bool WarlockCurseTick(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!s.target)
            return false;
        uint32 const nowMs = WorldTimer::getMSTime();
        if (m->wlCurseSkipUntil && nowMs < m->wlCurseSkipUntil)
            return false;
        bool const cursed =
            TargetAuraRemain(ai, s.bot, m, "curse of the elements", s.target) > 0 ||
            TargetAuraRemain(ai, s.bot, m, "curse of shadows", s.target) > 0 ||
            TargetAuraRemain(ai, s.bot, m, "curse of agony", s.target) > 0 ||
            TargetAuraRemain(ai, s.bot, m, "curse of doom", s.target) > 0;
        if (cursed)
        {
            m->wlCurseTries = 0;
            return false;
        }
        if (!TryCast(ai, m, s, "curse of the elements", nullptr))
            return false;
        if (++m->wlCurseTries >= 2)
        {
            m->wlCurseSkipUntil = nowMs + 30000;
            m->wlCurseTries = 0;
            sLog.outError("[DPSFSM-WARLOCK] %s 连续 2 次放诅咒仍读不到目标 debuff ⇒ 退避 30s",
                s.bot->GetName());
        }
        return true;
    }
    ai::dpsfsm::TickResult TickWarlockDotsMaintain(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        // 宠物：掉队/换目标就重新下令（宠物仇恨不算在 bot 头上）
        CommandPetAttack(s);

        bool const aff = (m->spec == Spec::Affliction);

        // ① 诅咒位：目标身上没有任何诅咒 ⇒ 元素诅咒（判据与退避见 WarlockCurseTick）
        if (WarlockCurseTick(ai, m, s))
            return TickResult::Acted;

        // ② 多目标（痛苦）：先把血量最多的前 multidot_max 个都铺上腐蚀，再谈单体；
        //    multi 只用于日志（铺满之后仍报"这一场有几个目标"）。
        m->wlMulti = 1;
        if (aff)
        {
            int multi = 1;
            bool const spread = WarlockMultiCorruption(ai, m, s, multi);
            m->wlMulti = multi;
            if (spread)
            {
                m->wlDots = WarlockDotCount(ai, s.bot, m, s.target);
                return TickResult::Acted;
            }
        }

        // ③ DoT 续期：只有"目标预期存活 > dot_min_lifetime"才值得花一个 GCD
        int const lifeSec = WarlockDotLifetimeSec(m, s);
        bool const dotWorth = (lifeSec < 0) || (float(lifeSec) > float(TP(m, "dot_min_lifetime", 8.0)));
        int const refreshMs = int(TP(m, "refresh_dot", 3000.0));

        if (dotWorth)
        {
            struct DotEntry { char const* name; bool affOnly; };
            static DotEntry const kDots[] = {
                { "corruption",          false },   // 两系都要
                { "siphon life",         true  },   // 痛苦专属
                { "unstable affliction", true  },   // 痛苦专属
            };
            for (DotEntry const& d : kDots)
            {
                if (d.affOnly && !aff)
                    continue;
                if (!SpellId(ai, s.bot, m, d.name, false))
                    continue;                     // 没学会（天赋没点）：跳过，不刷"没有可用技能"
                if (TargetAuraRemain(ai, s.bot, m, d.name, s.target) > refreshMs)
                    continue;
                if (TryCast(ai, m, s, d.name, nullptr))
                {
                    m->wlDots = WarlockDotCount(ai, s.bot, m, s.target);
                    return TickResult::Acted;
                }
            }
        }

        // ④ 资源填充：填充技都放不起时，用一个 GCD 换蓝（血够 + 蓝缺口 > 阈值）
        char const* fill = aff ? "drain life" : "shadow bolt";
        if (!AffordSpell(ai, m, s, fill)
            && m->wlManaGap > float(TP(m, "lifetap_deficit", 2000.0))
            && s.selfHp > float(TP(m, "lifetap_hp", 55.0))
            && TryCastSelf(ai, m, s, "life tap"))
            return TickResult::Acted;

        // ⑤ 填充：痛苦用吸取生命（引导，顺带回血），恶魔用暗影箭
        m->wlDots = WarlockDotCount(ai, s.bot, m, s.target);
        if (aff)
            return FsmResult(CastFirst(ai, m, s, { "drain life", "shadow bolt" }));
        return FsmResult(CastFirst(ai, m, s, { "shadow bolt" }));
    }

    bool WarlockDestructionUsesFire(PlayerbotAI* ai, BotMem* m, Snapshot const& s)
    {
        // Imp sacrifice grants Burning Wish (fire); succubus grants Touch of
        // Shadow. Follow the buff actually present, rather than a fixed filler.
        return s.bot->HasAura(18789) && !s.bot->HasAura(18791)
            && SpellId(ai, s.bot, m, "incinerate", false);
    }

    bool CastWarlockDestructionFiller(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (WarlockDestructionUsesFire(ai, m, s))
            return CastFirst(ai, m, s, { "incinerate", "shadow bolt" });
        return CastFirst(ai, m, s, { "shadow bolt" });
    }

    // 单体输出表（全部施法前都过 Ready()/射程，由 CastChecked 统一判）。
    ai::dpsfsm::TickResult TickWarlockMaintain(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        // 宠物：掉队/换目标就重新下令（宠物仇恨不算在 bot 头上，Wait 档也让它继续咬）
        CommandPetAttack(s);

        bool const threatOk = WarlockThreatOk(m, s);

        // ① 诅咒位：目标身上没有任何诅咒才补（判据与退避见 WarlockCurseTick）
        if (WarlockCurseTick(ai, m, s))
            return TickResult::Acted;

        // Fire sacrifice: preserve Immolate for Incinerate's bonus damage.
        bool const fire = WarlockDestructionUsesFire(ai, m, s);
        int const lifeSec = WarlockDotLifetimeSec(m, s);
        bool const dotWorth = (lifeSec < 0) || (float(lifeSec) > float(TP(m, "dot_min_lifetime", 8.0)));
        if (!fire && dotWorth && AuraStacks(ai, s.bot, m, "corruption", s.target) == 0
            && TryCast(ai, m, s, "corruption", nullptr))
            return TickResult::Acted;
        if (dotWorth && SpellId(ai, s.bot, m, "immolate", false)
            && AuraStacks(ai, s.bot, m, "immolate", s.target) == 0
            && TryCast(ai, m, s, "immolate", nullptr))
            return TickResult::Acted;

        // Conflagrate consumes Immolate in TBC; fire fillers keep it until expiry.
        if (threatOk && SpellId(ai, s.bot, m, "conflagrate", false)
            && AuraStacks(ai, s.bot, m, "immolate", s.target) > 0
            && (!fire || TargetAuraRemain(ai, s.bot, m, "immolate", s.target) <= 3000)
            && TryCast(ai, m, s, "conflagrate", nullptr))
            return TickResult::Acted;

        if (!AffordSpell(ai, m, s, fire ? "incinerate" : "shadow bolt")
            && m->wlManaGap > float(TP(m, "lifetap_deficit", 2000.0))
            && s.selfHp > float(TP(m, "lifetap_hp", 55.0))
            && TryCastSelf(ai, m, s, "life tap"))
            return TickResult::Acted;

        return FsmResult(CastWarlockDestructionFiller(ai, m, s));
    }

    // [2026-11-01 站长口径] 术士三系共用**同一份骨架**（`dotSpec=false` = 毁灭，`true` = 痛苦/恶魔）：
    //   差别只有三处 —— ①Eval（EvalWarlock / EvalWarlockDots）；②群架档（种子 vs 多铺腐蚀）；
    //   ③单体表（TickWarlockMaintain / TickWarlockDotsMaintain）+ 恶魔爆发里的"恶魔牺牲"一张牌。
    //   毁灭（dotSpec=false）的每一次判断、每一个 TP 键、日志里的每个数值都与引入本次改动之前一致。
    ai::dpsfsm::TickResult TickWarlockFsmCore(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool dotSpec)
    {
        using ai::dpsfsm::TickResult;

        // 读条/引导中一律不插技能（与 legacy `TickWarlock` 同口径：返回"我占着 GCD"）
        if (s.casting)
            return TickResult::Acted;

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;

        // 本 tick 的原始法力缺口（life tap 与日志共用同一份数）
        uint32 const maxMana = s.bot->GetMaxPower(POWER_MANA);
        m->wlManaGap = maxMana ? float(maxMana) - float(s.bot->GetPower(POWER_MANA)) : 0.0f;

        // [2026-11-01 站长口径] 恶魔牺牲的"不是刚召唤的"门：记宠物**第一次被看见在场**的时刻。
        //   不在场 ⇒ 归零（换目标/宠物死/被牺牲都会走到这里，重召之后从头计时）。
        if (PetPresent(s))
        {
            if (!m->demoPetAt)
                m->demoPetAt = safeNow;
        }
        else
        {
            m->demoPetAt = 0;
        }

        // 交战计时：有目标就开始计（换目标不重计，这是"这一场战斗"）；没目标 ⇒ 清场
        if (s.target)
        {
            if (!m->engagedAt)
                m->engagedAt = safeNow;
        }
        else
        {
            m->engagedAt = 0;
            m->shatterUsed = false;
        }

        // [2026-11-08] **恶魔牺牲是开怪/群架前的牌，不能只挂在 Burst 分支里**：
        //   群怪时 Eval 先给 Aoe，Burst 永远轮不到 ⇒ 0/21/40 整场不交牺牲。
        //   放在状态选择之前：任何学会该天赋的术士，宠物在场且过了 demo_pet_min_ms
        //   就交一次；牺牲后增益在身（WarlockSacrificeActive）⇒ 补宠入口全部自动让路。
        if (WarlockCanSacrifice(ai, m, s, safeNow)
            && TryCastPet(ai, m, s, "demonic sacrifice"))
        {
            m->state = State::Burst;
            sLog.outError("[DPSFSM-WARLOCK] %s 恶魔牺牲（开怪/群架前）spec=%s",
                s.bot->GetName(), WarlockSpecTag(m->spec));
            return TickResult::Acted;
        }

        // Refill during the rotation instead of waiting until the next filler is
        // unaffordable. Keep both a health reserve and a meaningful mana deficit.
        if (s.power < float(TP(m, "lifetap_power", 60.0))
            && s.selfHp > float(TP(m, "lifetap_hp", 55.0))
            && m->wlManaGap > float(TP(m, "lifetap_deficit", 2000.0))
            && TryCastSelf(ai, m, s, "life tap"))
            return TickResult::Acted;

        ThreatLevel const threat = EvalThreat(m, s);
        State const st = dotSpec ? EvalWarlockDots(ai, m, s, threat) : EvalWarlock(ai, m, s, threat);

        // 进入 Burst 的那一刻打点（不是每 tick 重置）：窗口才能跨 tick 放完"碎裂 → 饰品 → 暗影灼烧"
        if (st == State::Burst && m->state != State::Burst)
        {
            m->lastBurst = time(nullptr);
            m->burstUntil = m->lastBurst + time_t(TP(m, "burst_window", 6.0));
        }
        m->state = st;

        TickResult result = TickResult::Decline;
        switch (st)
        {
            case State::Prep:
            {
                // [2026-11-01 站长口径] 开打前：恶魔护甲（无该光环时）+ 没有宠物就召。
                //   两样都做不了（没学会/CD 中）⇒ 不能卡在 Prep 空转，直接落回单体表继续打。
                bool acted = false;
                if (AuraRemain(ai, m, s, "fel armor") == 0 && TryCastSelf(ai, m, s, "fel armor"))
                    acted = true;
                // 召唤走统一入口：没有宠物才召，失败只留一条可区分的 [DPSFSM-PET] 诊断。
                // 主召恶魔守卫（毁灭天赋通常点不到 ⇒ 取不到 id），落回小鬼：末日守卫/地狱犬/魅魔
                // 都不是"点一下就常驻"的输出宠物，而小鬼是术士唯一"永远学会"的远程输出宠。
                if (!acted && !PetPresent(s))
                {
                    if (SummonPetIfNeeded(ai, m, s, "summon felguard"))
                        acted = true;
                    else if (SummonPetIfNeeded(ai, m, s, "summon imp"))
                        acted = true;
                }
                result = acted ? TickResult::Acted
                    : (dotSpec ? TickWarlockDotsMaintain(ai, m, s) : TickWarlockMaintain(ai, m, s));
                break;
            }

            case State::Recover:
                // [2026-11-01 站长口径] 生命分流 = 资源填充：血 > lifetap_hp 且蓝缺口 > lifetap_deficit
                //   ⇒ 用一个 GCD 换蓝；血不够时先喝法力药水（有就喝），都没有才 Hold 等回蓝。
                if (s.selfHp > float(TP(m, "lifetap_hp", 55.0))
                    && m->wlManaGap > float(TP(m, "lifetap_deficit", 2000.0))
                    && TryCastSelf(ai, m, s, "life tap"))
                    result = TickResult::Acted;
                else if (UseManaPotion(m, s))
                    result = TickResult::Acted;
                else if (s.power >= float(TP(m, "recover_power", 12.0)))
                    result = dotSpec ? TickWarlockDotsMaintain(ai, m, s) : TickWarlockMaintain(ai, m, s);   // 蓝还够打：别把 GCD 空成 0 DPS
                else
                    // [2026-11-01 站长口径] 登记为有意等资源：生命分流与药水都用不了、蓝血双低，
                    //   这一手放什么都是白花。注意 Hold 会把引擎整 tick 一起挡住，所以只在这一格
                    //   （Recover 的最后一档）登记；技能表正常时它下一 tick 就自己回到输出。
                    result = HoldWait(m, "mana-wait");
                break;

            case State::Aoe:
            {
                // [2026-11-01 站长口径] 群伤先做**单体版**：种子（每个目标只种一颗，重复种会顶掉
                //   上一颗 ⇒ 白读一个 GCD）+ 暗影箭兜底。
                CommandPetAttack(s);
                // [2026-11-01 站长口径] 痛苦进不了这一档（EvalWarlockDots 不给它 Aoe），这里只是防御：
                //   真的走到就把"前 multidot_max 个铺腐蚀"当群架，铺完用吸取生命填充。
                if (dotSpec && m->spec == Spec::Affliction)
                {
                    int multi = 1;
                    bool const spread = WarlockMultiCorruption(ai, m, s, multi);
                    m->wlMulti = multi;
                    if (spread)
                        result = TickResult::Acted;
                    else
                        result = FsmResult(CastFirst(ai, m, s, { "drain life", "shadow bolt" }));
                    break;
                }
                if (TryCast(ai, m, s, "seed of corruption", nullptr))
                    result = TickResult::Acted;
                else
                    result = dotSpec ? FsmResult(CastFirst(ai, m, s, { "shadow bolt" }))
                        : TickWarlockMaintain(ai, m, s);
                break;
            }

            case State::Burst:
            {
                CommandPetAttack(s);
                bool const threatOk = WarlockThreatOk(m, s);

                // TickEmergencySkills owns both urgent and predictive Soulshatter.

                // 饰品 → 恶魔牺牲（恶魔，宠物不是刚召唤的）→ 暗影灼烧（毁灭）→ 暗影箭
                if (TP(m, "burst_trinket", 1.0) >= 1.0 && UseTrinket(ai, m, s))
                    result = TickResult::Acted;
                // Sacrifice is available to any spec that learned the talent; standard 0/21/40 destruction includes it.
                else if (WarlockCanSacrifice(ai, m, s, safeNow)
                    && TryCastPet(ai, m, s, "demonic sacrifice"))
                    result = TickResult::Acted;
                else if (!dotSpec && threatOk
                    && (!WarlockDestructionUsesFire(ai, m, s) || s.targetHp <= 20.0f)
                    && SpellId(ai, s.bot, m, "shadowburn", false)
                    && TryCast(ai, m, s, "shadowburn", nullptr))
                    result = TickResult::Acted;
                else
                    result = dotSpec ? FsmResult(CastFirst(ai, m, s, { "shadow bolt" }))
                        : TickWarlockMaintain(ai, m, s);
                break;
            }

            case State::Approach:
                result = TickResult::Decline;      // 走位归引擎
                break;

            case State::Maintain:
                result = dotSpec ? TickWarlockDotsMaintain(ai, m, s) : TickWarlockMaintain(ai, m, s);
                break;

            case State::Idle:
            default:
                result = TickResult::Decline;
                break;
        }

        // [2026-11-01 站长口径] 每 10 秒一条状态日志（WorldTimer 节流）：
        //   state / threat=自己/坦克 / mana / hp / shatter(0/1) / last=上一手成功施放的法术
        //   [2026-11-01 追加] spec=（aff/demo/destro，验收脚本按它切日志）、
        //   dots=（当前目标已挂的 DoT/诅咒数，证明"到期真的续了"）、multi=（本 tick 铺场的敌人数）。
        if (!m->lastWarlockLog || WorldTimer::getMSTimeDiff(m->lastWarlockLog, safeNow) >= 10000)
        {
            m->lastWarlockLog = safeNow;
            m->wlDots = WarlockDotCount(ai, s.bot, m, s.target);
            char const* last = "-";
            if (m->lastCastId)
                if (SpellEntry const* e = sServerFacade.LookupSpellInfo(m->lastCastId))
                    last = e->SpellName[0];
            sLog.outError("[DPSFSM-WARLOCK] %s spec=%s state=%s threat=%.0f/%.0f mana=%.0f hp=%.0f shatter=%d dots=%d multi=%d last=%s",
                s.bot->GetName(), WarlockSpecTag(m->spec), ai::dpsfsm::StateName(st), s.myThreat, s.tankThreat,
                s.power, s.selfHp, m->shatterUsed ? 1 : 0, m->wlDots, m->wlMulti, last);
        }

        return result;
    }

    // [2026-11-01 站长口径] 三个入口（派发处按专精选）：
    //   毁灭 → TickWarlockFsm()；痛苦 / 恶魔 → TickWarlockDotsFsm()（同一份骨架，dotSpec=true）。
    ai::dpsfsm::TickResult TickWarlockFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        return TickWarlockFsmCore(ai, m, s, false);
    }

    ai::dpsfsm::TickResult TickWarlockDotsFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        return TickWarlockFsmCore(ai, m, s, true);
    }

    // ==========================================================================
    // [2026-11-01 站长口径] 法师 · 火法（Fire）—— mode=5 的第六张职业图
    //   legacy 的 `TickMage`（mode=0/1/2/3/4 的火法路径）**一个字节都不动**：
    //   这张图只在 `mode=5` 且 `Spec::Fire` 时接管（见 `Tick()` 的派发）。
    //
    //   平稳期：**灼烧是轴，火球是体**。
    //     ① 起手 scorch ×5 叠满"强化灼烧"（每层 +5% 火焰伤害、5 层 25%、30 秒、全团火法共享）；
    //        层数读的是**目标身上的 Fire Vulnerability（22959）**，与灼烧本体不是同一个 id（见 SeedFireIds）；
    //     ② 叠满后 fireball 是**唯一填充**（占火法 95% 总伤害），**不用 fire blast 填充**；
    //     ③ 维护节奏：叠满后每 `scorch_refresh_fireballs`(8) 个火球补一次灼烧（≈24 秒）——
    //        **按"已经放了多少个火球"计数**是主判据，剩余时间只当兜底
    //        （`scorch_refresh_ms`(6000) 以下也必须补），**不卡最后 2 秒**；
    //     ④ 被抵抗：补完灼烧后 debuff 既没涨层、也没被续上 ⇒ **立刻再补一次**
    //        （日志 `recast-scorch(resist)`；只重补一次，不退化成链）；
    //     ⑤ 移动中：fire blast（瞬发，读条会被移动取消）；
    //     ⑥ 瞬发炎爆（法术连击）：**绝不打断当前火球读条**（`s.casting` 为真时本函数直接返回），读完再打。
    //
    //   爆发：**按预计战斗时长选三套**（时长是外部输入：`fight_length_est`，读不到才用
    //   `fight_length_default`(180 秒)；**不自己猜**）：
    //     short ≤180s：叠满 5 层 → icy veins + 饰品 打一轮 → 目标 ~25% cold snap 重置
    //                  → 进 20% 斩杀再开 icy veins + combustion + 饰品；
    //     mid 180~210s：起手**直接** icy veins + combustion，**再**叠灼烧；
    //                   结尾约 `fire_tail_sec`(20 秒) 第二轮自然转好，再打一轮；
    //     long >210s：起手叠满 → icy veins + 饰品 + combustion 一起；
    //                 之后 icy veins **单独**按 CD 开（不绑燃烧）；combustion 留给 20% 斩杀。
    //   combustion 机制（暴击叠 3 层即消耗进 3 分钟 CD）⇒ 它只放在"能连续暴击"的火球连发窗口里开，
    //   绝不和"移动/走位/空 GCD"的时段绑一起。
    //
    //   斩杀（目标 < `fire_execute_hp`(20%)）：molten fury 让火球伤害翻倍 ⇒ 所有爆发资源往这个窗口倾斜；
    //   学了 cold snap 就重置一次 icy veins（一场只重置一次，位掩码 8 记账）。
    //
    //   AoE：**起手先等坦克仇恨**（火法没有奥法魔爆那种减仇恨手段）⇒ `EvalThreat != Open` 时不许开；
    //        静止目标 flamestrike 7 级与 6 级交替（两级地面火池互不覆盖，可叠两层）；
    //        近身 blast wave / dragon's breath（学会了才放，仇恨更高，适合收尾）；
    //        blizzard 只用于减速需求（`slow_role`）。
    //   恢复：**宝石 → 大蓝 → 唤醒**（火法耗蓝高于冰法，但唤醒**不改变循环**，与奥法不同）。
    //
    //   可复用的现成口径（不重新发明）：`BuildSnapshot` / `CastFirst` / `TryCast` / `TryCastSelf` /
    //   `CastIdAt` / `CastMsWithMod` 与 `CandCastMs`（同一份真实读条口径）/ `SpellIdAtRank` /
    //   `AuraStacks` / `AuraRemain`（自身 buff）/ `EvalThreat` 三档 / `UseManaPotion` / `UseManaGem` /
    //   `UseTrinket` / `TP` / `TickResult{Acted,Hold,Decline}`。
    //   本图**不用** `FillCand`/`PickFill`：火法没有"按窗口放得下什么"的排程问题
    //   （火球是唯一填充），硬套只会把两套语义缝在一起（与毁灭术同一判断）。
    // ==========================================================================

    // [2026-11-01 站长口径] 强化灼烧挂的 debuff 与灼烧本体**不是同一个 id**：
    //   · 灼烧本体 = Scorch（bot 自己学的，27073/27074 一串 rank 走 `SpellId()` 自动顶最高级）；
    //   · 叠层     = **Fire Vulnerability 22959**（5 层、30 秒；TBC 2.3 起全团火法共享）。
    //     它由天赋"强化灼烧"(Improved Scorch 11095)
    //     的 `SPELL_AURA_ADD_TARGET_TRIGGER`（aura 109 → 触发 22959，见核心 `Spell::ProcSpellAuraTriggers`）
    //     在命中时挂上去 ⇒ **它永远不在 bot 的法术书里**。
    //   而 `AuraStacks()` 是**按名字**反查 id 的（`SpellId()` → "spell id" 值只扫 `bot->GetSpellMap()`）
    //   ⇒ 直接按名字读恒为 0 —— legacy `TickMage` 的火法灼烧分支整段失效就是这个原因
    //   （`scorchStacks` 恒 0，而 `scorch seen` 永远立不起来 ⇒ 一次灼烧都不放）。
    //   修法不是另写一套读层数：把 22959 **播种**进 BotMem 的 id 缓存
    //   （`SpellId()` 命中 `m->ids` 就直接返回、不再问引擎/法术书），之后一律用现成的
    //   `AuraStacks()` 与 spell_chain 遍历。
    uint32 const kFireVulnerability = 22959;

    void SeedFireIds(BotMem* m)
    {
        if (!m->ids.count("fire vulnerability"))
            m->ids["fire vulnerability"] = kFireVulnerability;
    }

    int FireScorchStacks(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        SeedFireIds(m);
        return AuraStacks(ai, s.bot, m, "fire vulnerability", s.target);
    }

    // 目标身上这个 debuff 的剩余毫秒（-1 = 不在 / 读不到）。
    //   `AuraRemain()` 只看 **bot 自己**的 buff，目标身上的 debuff 要自己按链取
    //   （与 `AuraStacks()` 同一条链：`GetFirstSpellInChain` → `GetNextSpellInChain`）。
    int FireDebuffRemain(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        if (!s.target)
            return -1;
        SeedFireIds(m);
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        if (!id)
            return -1;
        int best = -1;
        uint32 const first = sSpellMgr.GetFirstSpellInChain(id);
        for (uint32 cur = first ? first : id; cur; cur = sSpellMgr.GetNextSpellInChain(cur))
            if (SpellAuraHolder* holder = s.target->GetSpellAuraHolder(cur))
            {
                int const dur = holder->GetAuraDuration();
                if (dur > best)
                    best = dur;
            }
        return best;
    }

    // ---- 爆发表：由**外部输入**的战斗时长决定（不自己猜） ----
    enum class FirePlan { Short = 0, Mid = 1, Long = 2 };

    char const* FirePlanName(FirePlan p)
    {
        switch (p)
        {
            case FirePlan::Mid:  return "mid";
            case FirePlan::Long: return "long";
            default:             return "short";
        }
    }

    // 预计战斗时长（秒）。`TP()` 的缺省值机制没法区分"没配"和"配成 0"
    //   ⇒ `fight_length_est` 用 **-1 当哨兵**：读不到才落 `fight_length_default`(180 秒)。
    //   两个键都是**外部输入**（boss 战略数据 / 调用方给），状态机不猜、不按已打时长反推。
    double FireFightLength(BotMem* m)
    {
        double est = TP(m, "fight_length_est", -1.0);
        if (est <= 0.0)
            est = TP(m, "fight_length_default", 180.0);
        if (est <= 0.0)
            est = 180.0;
        return est;
    }

    FirePlan FirePlanFor(double sec)
    {
        if (sec <= 180.0)
            return FirePlan::Short;
        if (sec <= 210.0)
            return FirePlan::Mid;
        return FirePlan::Long;
    }

    // [2026-11-01 站长口径] 瞬发炎爆（法术连击）的**检测**：
    //   TBC 2.4.3 里"瞬发炎爆"只有两个真实来源 ——
    //     ① 气定神闲（presence of mind，奥系天赋）："下一发法术瞬发"；
    //     ② Hot Streak 类 proc：**WLK 才有的天赋**（本核心 2.4.3 的 DBC 里没有这个法术 ⇒ 查不到 id）。
    //   两个都按名字取（`SpellId` 取不到就恒 false），绝不自己编一个"hot streak"状态、
    //   也绝不凭感觉打 6 秒读条的炎爆（那是净亏 DPS）。
    bool FireInstantPyroReady(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (m->flags.count("fire no pyro"))
            return false;
        if (!SpellId(ai, s.bot, m, "pyroblast", false))
        {
            m->flags.insert("fire no pyro");
            return false;
        }
        if (AuraStacks(ai, s.bot, m, "presence of mind", s.bot) > 0)
            return true;
        if (AuraStacks(ai, s.bot, m, "hot streak", s.bot) > 0)
            return true;
        return false;
    }

    // [2026-11-01 站长口径] 用急冷（cold snap）把冰冷血脉重置回来：**一场只交一次**（位掩码 8）。
    //   core 侧口径（`SpellEffects.cpp → Spell::EffectDummy` 的 11958 分支）：急冷只清
    //   **冰霜系 + 有 RecoveryTime** 的冷却 ⇒ 冰冷血脉会被清掉，**燃烧是火焰系、清不掉**
    //   （所以 combustion 必须另有可用窗口 —— 见三套爆发表）。
    //   只在"冰冷血脉已经进 CD"时才交（还在手上就别浪费这张牌）。
    bool FireColdSnap(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (m->fireBurstDone & 8)
            return false;
        bool const dbg = (TP(m, "fire_coldsnap_dbg", 0.0) >= 1.0);
        uint32 const id = SpellId(ai, s.bot, m, "cold snap", false);
        if (!id)
        {
            // 没学急冷 ⇒ 这条分支不存在（一次性留痕，避免"为什么没重置"变成悬案）
            if (dbg && !m->flags.count("fire coldsnap dbg"))
            {
                m->flags.insert("fire coldsnap dbg");
                sLog.outError("[DPSFSM-FIRE] %s 没有 cold snap（11958 未学）⇒ 斩杀窗不会重置冰冷血脉",
                    s.bot->GetName());
            }
            return false;
        }
        uint32 const icyId = SpellId(ai, s.bot, m, "icy veins", false);
        if (!icyId || Ready(s.bot, icyId))
            return false;                        // 冰冷血脉本来就好着（或没学）⇒ 没必要交急冷
        if (!TryCastSelf(ai, m, s, "cold snap"))
        {
            // 一次性诊断（`fire_coldsnap_dbg=1` 才打）：把"到底为什么放不出"留痕。
            if (dbg && !m->flags.count("fire coldsnap dbg"))
            {
                m->flags.insert("fire coldsnap dbg");
                SpellCastResult res = SPELL_FAILED_DONT_REPORT;
                bool const can = ai->CanCastSpell(id, s.bot, 0, false, nullptr, false, false, false, &res);
                sLog.outError("[DPSFSM-FIRE] %s cold snap 放不出：id=%u spellReady=%d canCast=%d res=%d mana=%.0f",
                    s.bot->GetName(), id, Ready(s.bot, id) ? 1 : 0, can ? 1 : 0, int(res), s.power);
            }
            return false;
        }
        m->fireBurstDone |= 8;
        if (dbg)
            sLog.outError("[DPSFSM-FIRE] %s cold snap 已交（icy=%u 重置）", s.bot->GetName(), icyId);
        return true;
    }

    // 灼烧轴的记账与纠错（每 tick 一次，读 Snapshot + 层数，不发技能）：
    //   ① 第一次真的看到层数 ⇒ 记下"有强化灼烧天赋"（静态事实，跨轮保留）；
    //   ② 抵抗判据：补完灼烧后 debuff **既没涨层、也没被续上时长** ⇒ 立刻再补一次；
    //      ⚠️ 只按"层数有没有涨"会误判：满 5 层时的维护性补灼烧**本来就不涨层**
    //      （只续 30 秒时长）⇒ 必须同时看剩余时间是否被续上（`scorch_fresh_ms`）。
    //   ③ 没有天赋的兜底：放了 N 次灼烧目标仍 0 层 ⇒ 别再用 GCD 烧它（只打火球）。
    void FireScorchTick(PlayerbotAI* ai, BotMem* m, Snapshot& s, int stacks, int scorchFull)
    {
        if (stacks > 0 && !m->fireScorchSeen)
        {
            m->fireScorchSeen = true;
            m->fireScorchTries = 0;
            sLog.outError("[DPSFSM-FIRE] %s 强化灼烧 debuff(%u) 已挂上 scorch=%d ⇒ 灼烧轴建立",
                s.bot->GetName(), kFireVulnerability, stacks);
        }

        if (m->fireScorchPending && !s.casting)
        {
            int const remain = FireDebuffRemain(ai, m, s, "fire vulnerability");
            bool const stacksUp = (stacks > m->fireScorchBefore);
            // 只有"续上了时长"才算这一发真的落地：`remain < 0` 是**根本没这个 debuff**
            //   （不是刷新），所以它属于 miss，不能当 refreshed。
            bool const refreshed = (remain >= int(TP(m, "scorch_fresh_ms", 20000.0)));
            m->fireScorchPending = false;
            if (!stacksUp && !refreshed && !m->fireScorchResent)
            {
                m->fireScorchResent = true;
                m->fireScorchForce = true;      // 下一手就补，不再等 8 个火球
                m->fireFbSinceScorch = 0;
                sLog.outError("[DPSFSM-FIRE] %s recast-scorch(resist) scorch=%d before=%d remain=%d",
                    s.bot->GetName(), stacks, m->fireScorchBefore, remain);
            }
        }

        // N 默认 = scorch_stacks + 3：留余量，低等级天赋是"概率挂"，别把它误判成"没天赋"。
        //   [2026-11-01 实测] 没有这个天赋时 debuff **永远不会**出现 ⇒ 起手那 5 发灼烧纯属白丢 GCD
        //   （实测 30 秒单目标：8 发灼烧 0 层 debuff，dps 716 vs 纯火球 938）⇒ 先用**法术书**一票否决，
        //   连 5 发都不试：天赋没点就直接走纯火球，点了一定会挂上（5/5 是 100% 触发）。
        //   诊断字段：天赋 id（0 = 没学）、bot 身上 `ADD_TARGET_TRIGGER` 的 aura 条数（core 侧触发链）。
        if (!m->fireScorchSeen && !m->fireScorchPending && !m->fireScorchForce
            && !m->flags.count("fire scorch absent"))
        {
            uint32 const talent = ScanSpellbookByName(s.bot, "Improved Scorch");
            int const absentTries = int(TP(m, "scorch_absent_tries", double(scorchFull + 3)));
            if (!talent || m->fireScorchTries >= absentTries)
            {
                m->flags.insert("fire scorch absent");
                uint32 triggers = 0;
                for (Aura* aura : s.bot->GetAurasByType(SPELL_AURA_ADD_TARGET_TRIGGER))
                    if (aura)
                        ++triggers;
                sLog.outError("[DPSFSM-FIRE] %s 灼烧轴关闭：Improved Scorch=%u（0=没学）"
                    " ADD_TARGET_TRIGGER=%u 灼烧次数=%d 层数=%d ⇒ 改纯火球填充",
                    s.bot->GetName(), talent, triggers, m->fireScorchTries, stacks);
            }
        }
    }

    // 这一手该不该补灼烧：**按"已经放了几个火球"计数**是主判据（口径 ③），
    //   剩余时间只是兜底（< scorch_refresh_ms 也必须补），**不卡最后 2 秒**。
    bool FireWantScorch(PlayerbotAI* ai, BotMem* m, Snapshot& s, int stacks, int scorchFull)
    {
        if (m->fireScorchForce)
            return true;                                  // 抵抗重补：无条件再来一次
        if (m->flags.count("fire scorch absent"))
            return false;                                 // 没有强化灼烧天赋：灼烧只白占 GCD
        if (!SpellId(ai, s.bot, m, "scorch", false))
            return false;

        int const perFb = int(TP(m, "scorch_refresh_fireballs", 8.0));
        int const floorMs = int(TP(m, "scorch_refresh_ms", 6000.0));
        int const remainMs = FireDebuffRemain(ai, m, s, "fire vulnerability");

        if (scorchFull > 0 && stacks < scorchFull)
            return true;                                  // 起手叠满 / 层数被抵消
        if (perFb > 0 && m->fireFbSinceScorch >= perFb)
            return true;                                  // 已经放了 8 个火球（≈24 秒）：该补
        if (remainMs >= 0 && remainMs < floorMs)
            return true;                                  // 兜底：剩余不足 6 秒
        return false;
    }

    // 该开哪一轮爆发（0 = 不开）。位掩码：1 起手轮 / 2 结尾轮 / 4 斩杀轮。
    //   三套表**只差在"什么时候点火"**，点火之后的出手顺序是同一份（见 TickFireBurst）。
    int FireBurstRound(PlayerbotAI* ai, BotMem* m, Snapshot& s, FirePlan plan,
                       double elapsedSec, double fightLen, int scorchFull)
    {
        if (!s.target)
            return 0;
        int const stacks = FireScorchStacks(ai, m, s);
        bool const execute = (s.targetHp <= float(TP(m, "fire_execute_hp", 20.0)));
        double const remainSec = fightLen - elapsedSec;
        double const tailSec = TP(m, "fire_tail_sec", 20.0);

        switch (plan)
        {
            case FirePlan::Short:
                // 起手：**叠满 5 层之后**才开第一轮（口径：叠满 → icy veins + 饰品）
                if (!(m->fireBurstDone & 1) && (scorchFull <= 0 || stacks >= scorchFull))
                    return 1;
                // 斩杀：进 20% all-in（icy veins + combustion + 饰品）
                if (!(m->fireBurstDone & 4) && execute)
                    return 4;
                break;

            case FirePlan::Mid:
                // 起手**直接**开（不先叠灼烧），叠灼烧放在爆发窗口之后（口径 180~210s）
                if (!(m->fireBurstDone & 1))
                    return 1;
                // 结尾约 `fire_tail_sec`(20 秒)：第二轮自然转好，再打一轮
                if (!(m->fireBurstDone & 2) && remainSec > 0.0 && remainSec <= tailSec)
                    return 2;
                break;

            case FirePlan::Long:
                // 起手叠满 → icy veins + 饰品 + combustion 一起
                if (!(m->fireBurstDone & 1) && (scorchFull <= 0 || stacks >= scorchFull))
                    return 1;
                // combustion 留给 20% 斩杀（icy veins 单独按 CD 开，见 TickFireBurn 的 ⑤）
                if (!(m->fireBurstDone & 4) && execute)
                    return 4;
                break;
        }
        return 0;
    }

    // 点火：记账 + 撑开跨 tick 的爆发窗口（一个 GCD 一手，"饰品 → 冰冷血脉 → 燃烧"要分几个 tick 放完）。
    void FireBurstOpen(BotMem* m, FirePlan plan, int round)
    {
        m->fireBurstDone |= round;
        m->fireBurstRound = round;
        m->lastBurst = time(nullptr);
        m->burstUntil = m->lastBurst + time_t(TP(m, "burst_window", 6.0));

        // 每一轮放哪些牌（逐条对应站长口径）：
        //   short 起手轮   = 冰冷血脉 + 饰品（**combustion 留给 20% 斩杀**）；
        //   short 斩杀轮   = 冰冷血脉 + combustion + 饰品；
        //   mid   两轮     = 冰冷血脉 + combustion（口径没点名饰品，`fire_burst_trinket` 默认开）；
        //   long  起手/斩杀 = 冰冷血脉 + combustion + 饰品（之后 icy veins 单独按 CD 开）。
        m->fireBurstWantIcy = true;
        m->fireBurstWantTrinket = (TP(m, "fire_burst_trinket", 1.0) >= 1.0);
        switch (plan)
        {
            case FirePlan::Short: m->fireBurstWantComb = (round == 4); break;
            case FirePlan::Mid:   m->fireBurstWantComb = true;         break;
            case FirePlan::Long:  m->fireBurstWantComb = true;         break;
        }
    }

    // 状态转移只看 Snapshot + TP + 本 tick 已经点好的爆发窗口（不读世界、不打日志）：
    //   Idle → Recover(蓝见底) → Approach(够不着) → Aoe(群架且仇恨 Open) → Burst → Burn
    State EvalFire(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;

        // ① 资源：蓝见底 ⇒ Recover。`fire:recover_power` 是 conf 里的历史键名，两个都认。
        float const recoverEnter = float(TP(m, "recover_enter", TP(m, "recover_power", 10.0)));
        if (s.power < recoverEnter)
            return State::Recover;

        // ② 射程：先到位再谈别的（爆发牌打在 OUT_OF_RANGE 上等于白丢一个 GCD）
        if (RangedDistance(s) > MageCastRange(ai, m))
            return State::Approach;

        // ③ 群架：火法**没有减仇恨手段** ⇒ 只有 `EvalThreat == Open` 才许开 AoE。
        //    Throttle/Wait 时继续单点：替坦克把怪拉过来，比多打几发烈焰风暴亏得多。
        if (AoeCount30(s, m) >= AoEPack(m) && threat == ThreatLevel::Open)
            return State::Aoe;

        // ④ 爆发窗口（`TickFireFsm` 在调用本函数之前已经点好火）
        if (time(nullptr) < m->burstUntil)
            return State::Burst;

        return State::Burn;
    }

    // 群伤动作表：**仇恨不是 Open 一律不开**（上面已经挡过一次，这里再挡一次：
    //   进段之后仇恨可能变差 —— 火法没有奥法魔爆那种减免）。
    ai::dpsfsm::TickResult TickFireAoe(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        using ai::dpsfsm::TickResult;

        if (threat != ThreatLevel::Open || !s.target)
            return TickResult::Decline;

        bool const inMelee = s.dist <= float(TP(m, "aoe_melee_range", 10.0));
        if (inMelee)
        {
            // 近身收尾牌：冲击波 / 龙息（**学会了才放**：`SpellId` 取不到就自动跳过；
            //   两者仇恨更高，口径把它们定位成"适合收尾"）。
            if (CastFirst(ai, m, s, { "blast wave" }))
                return TickResult::Acted;
            if (CastFirst(ai, m, s, { "dragon's breath" }))
                return TickResult::Acted;
        }

        // 静止目标：烈焰风暴**7 级与 6 级交替**（两级的地面火池互不覆盖，可以叠两层）。
        //   为什么要指定 rank：`SpellId()` 一律顶到最高 rank，只放 7 级就只有一层火。
        uint32 const fsTop = SpellIdAtRank(ai, m, "flamestrike", 7);
        uint32 const fsLow = SpellIdAtRank(ai, m, "flamestrike", 6);
        bool const alternate = (fsTop && fsLow && fsTop != fsLow);
        bool const useTop = ((m->fireFlameToggle % 2) == 0);
        uint32 const id = alternate ? (useTop ? fsTop : fsLow) : (fsTop ? fsTop : fsLow);
        if (!m->aoeLogDone)
        {
            m->aoeLogDone = true;
            sLog.outError("[DPSFSM-AOE] %s spec=fire threat=%s inmelee=%d flamestrike rank7=%u rank6=%u alternate=%d pack30=%d dist=%.1f",
                s.bot->GetName(), ThreatLevelName(threat), inMelee ? 1 : 0, fsTop, fsLow,
                alternate ? 1 : 0, s.pack30, s.dist);
        }
        if (id && CastIdAt(ai, m, s, id, s.target->GetPositionX(), s.target->GetPositionY(),
                s.target->GetPositionZ()))
        {
            ++m->fireFlameToggle;
            return TickResult::Acted;
        }

        // 减速需求（`slow_role`）：暴风雪（1 级一样减速、蓝耗低得多；中心点就是这堆怪）
        if (TP(m, "slow_role", 0.0) >= 1.0)
        {
            uint32 const slowRank = uint32(TP(m, "aoe_slow_rank", 1.0) + 0.5);
            uint32 const blizzardId = SpellIdAtRank(ai, m, "blizzard", slowRank ? slowRank : 1);
            if (blizzardId && CastIdAt(ai, m, s, blizzardId, s.target->GetPositionX(),
                    s.target->GetPositionY(), s.target->GetPositionZ()))
                return TickResult::Acted;
        }

        // 兜底：单体火球（群伤放不出时也别空着一个 GCD）
        return FsmResult(CastFirst(ai, m, s, { "fireball" }));
    }

    // 平稳期动作表：**灼烧是轴，火球是体**（顺序 = 口径 ①②③④⑤⑥）。
    ai::dpsfsm::TickResult TickFireBurn(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat,
                                        int stacks, int scorchFull, FirePlan plan)
    {
        using ai::dpsfsm::TickResult;

        // 仇恨 Wait 档：**不施法、也不让引擎动**（与冰法同一套口径：抢在坦克前面打，
        //   换来的是一只追着法师的怪；火法还没有冰法那种减速自保）。
        //   Throttle 档照常打（火球是低威胁填充），只是不开爆发、不开群伤。
        if (threat == ThreatLevel::Wait)
            return HoldWait(m, "threat-wait");

        // ⑤ 移动中：只有瞬发打得出去（读条会被移动取消）⇒ 火焰冲击，不是火球
        if (s.moving)
            return FsmResult(CastFirst(ai, m, s, { "fire blast" }));

        // short 表第二步：目标约 `cold_snap_hp`(25%) 时用急冷重置冰冷血脉（一场一次，位 8 记账）
        if (plan == FirePlan::Short && s.targetHp <= float(TP(m, "cold_snap_hp", 25.0))
            && FireColdSnap(ai, m, s))
            return TickResult::Acted;

        // ⑥ 瞬发炎爆（法术连击）：上面已经挡掉 `s.casting` ⇒ 这里只可能在**火球读完**之后打
        if (FireInstantPyroReady(ai, m, s) && CastFirst(ai, m, s, { "pyroblast" }))
            return TickResult::Acted;

        // ①③④ 灼烧轴：起手叠满 / 按"已放火球数"维护 / 剩余时间兜底 / 被抵抗重补
        if (FireWantScorch(ai, m, s, stacks, scorchFull)
            && TryCast(ai, m, s, "scorch", nullptr))
        {
            m->fireScorchForce = false;      // 抵抗重补只补一次
            m->fireScorchPending = true;     // 下一 tick 核对（涨层 / 续时长）
            m->fireScorchBefore = stacks;
            m->fireScorchResent = false;
            m->fireFbSinceScorch = 0;
            ++m->fireScorchTries;
            return TickResult::Acted;
        }

        // long 表：冰冷血脉**单独**按 CD 开（不绑燃烧；燃烧留给 20% 斩杀）。
        //   它不吃 GCD（`NoGcd`）⇒ 开了之后这一 tick 照常读火球，不白丢一手。
        bool actedOffGcd = false;
        if (plan == FirePlan::Long && CastFirst(ai, m, s, { "icy veins" }))
            actedOffGcd = true;

        // ② 火球是**唯一填充**（不用火焰冲击填充：它 8 秒 CD、射程 20 码，只给移动/斩杀用）
        if (CastFirst(ai, m, s, { "fireball" }))
        {
            ++m->fireFbSinceScorch;
            return TickResult::Acted;
        }
        return actedOffGcd ? TickResult::Acted : TickResult::Decline;
    }

    // 爆发动作表：三套表共用这一份顺序 —— **饰品 → 冰冷血脉 → 燃烧** →（瞬发炎爆）→ 火球。
    //   饰品先开不浪费持续时间；燃烧最后开，让"连续暴击"的窗口正好落在火球连发上
    //   （combustion 暴击叠 3 层就被消耗进 3 分钟 CD，开在走位/空 GCD 里等于白开）。
    ai::dpsfsm::TickResult TickFireBurst(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        using ai::dpsfsm::TickResult;

        if (threat == ThreatLevel::Wait)
            return HoldWait(m, "threat-wait");

        // 斩杀轮（位 4）：冰冷血脉还在 CD ⇒ 先用急冷重置一次（一场一次，位 8 记账）
        if (m->fireBurstRound == 4 && FireColdSnap(ai, m, s))
            return TickResult::Acted;

        if (m->fireBurstWantTrinket && UseTrinket(ai, m, s))
            return TickResult::Acted;
        if (m->fireBurstWantIcy && CastFirst(ai, m, s, { "icy veins" }))
            return TickResult::Acted;
        if (m->fireBurstWantComb && CastFirst(ai, m, s, { "combustion" }))
            return TickResult::Acted;
        if (FireInstantPyroReady(ai, m, s) && CastFirst(ai, m, s, { "pyroblast" }))
            return TickResult::Acted;
        return FsmResult(CastFirst(ai, m, s, { "fireball" }));
    }

    ai::dpsfsm::TickResult TickFireFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        // 读条/引导中一律不插技能 —— **瞬发炎爆也不打断当前火球**（口径 ⑥）：
        //   炎爆的"瞬发"是它自己瞬发，插进去会把读到一半的火球顶掉，净亏一个火球的伤害。
        if (s.casting)
            return TickResult::Acted;

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;

        // 交战计时（"预计战斗时长"要跟**已经打了多久**比）：有目标就开始计，没目标清场
        if (s.target)
        {
            if (!m->engagedAt)
                m->engagedAt = safeNow;
        }
        else
        {
            m->engagedAt = 0;
            m->fireBurstDone = 0;
        }

        double const fightLen = FireFightLength(m);
        FirePlan const plan = FirePlanFor(fightLen);
        double const elapsedSec = m->engagedAt
            ? double(WorldTimer::getMSTimeDiff(m->engagedAt, safeNow)) / 1000.0 : 0.0;

        int const scorchFull = int(TP(m, "scorch_stacks", 5.0));
        int const stacks = FireScorchStacks(ai, m, s);
        FireScorchTick(ai, m, s, stacks, scorchFull);

        // 仇恨档位本 tick 只算一次：AoE / 爆发 / 平稳三处共用同一份判断
        //   （诊断日志在 EvalThreat 内部按 10 秒节流）。
        ThreatLevel const threat = EvalThreat(m, s);

        // 爆发点火：**唯一一处**写 fireBurstDone / burstUntil（窗口从这一刻撑开）。
        //   出射程时不点火：爆发牌打在 OUT_OF_RANGE 上等于白丢（口径的"先到位"同理）。
        if (time(nullptr) >= m->burstUntil && s.target
            && RangedDistance(s) <= MageCastRange(ai, m))
        {
            int const round = FireBurstRound(ai, m, s, plan, elapsedSec, fightLen, scorchFull);
            if (round)
                FireBurstOpen(m, plan, round);
        }

        State const st = EvalFire(ai, m, s, threat);
        m->state = st;

        TickResult result = TickResult::Decline;
        switch (st)
        {
            case State::Recover:
                // [2026-11-01 站长口径] 恢复顺序：**宝石 → 大蓝 → 唤醒**。
                //   唤醒是 8 秒引导 ⇒ 只在宝石/药水都不行时才用；它**不改变循环**
                //   （与奥法不同：奥法的唤醒是 3+3 的排程起点，火法的唤醒只是回蓝）。
                if (UseManaGem(ai, m, s))
                    result = TickResult::Acted;
                else if (UseManaPotion(m, s))
                    result = TickResult::Acted;
                else if (TryCastSelf(ai, m, s, "evocation"))
                    result = TickResult::Acted;
                else
                    result = TickResult::Decline;      // 喝水/魔杖交回引擎
                break;

            case State::Approach:
                result = TickResult::Decline;          // 走位归引擎
                break;

            case State::Aoe:
                result = TickFireAoe(ai, m, s, threat);
                break;

            case State::Burst:
                result = TickFireBurst(ai, m, s, threat);
                break;

            case State::Burn:
                result = TickFireBurn(ai, m, s, threat, stacks, scorchFull, plan);
                break;

            case State::Idle:
            default:
                result = TickResult::Decline;
                break;
        }

        // [2026-11-01 站长口径] 每 10 秒一条状态日志（WorldTimer 节流，别每 tick 刷屏）：
        //   state / scorch=层数 / sinceFb=自上次补灼烧放出的火球数 / hotstreak=0|1 / mana=% / burstPlan
        if (!m->lastFireLog || WorldTimer::getMSTimeDiff(m->lastFireLog, safeNow) >= 10000)
        {
            m->lastFireLog = safeNow;
            sLog.outError("[DPSFSM-FIRE] %s state=%s scorch=%d sinceFb=%d hotstreak=%d mana=%.0f burstPlan=%s",
                s.bot->GetName(), ai::dpsfsm::StateName(st), stacks, m->fireFbSinceScorch,
                FireInstantPyroReady(ai, m, s) ? 1 : 0, s.power, FirePlanName(plan));
        }

        return result;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] 圣骑士 · 惩戒（Retribution）—— mode=5 的第七张职业图
    //   核心已经实现了 300/400ms 的圣印窗口（`Unit::AddSpellAuraHolder` 的 `[SEALTWIST]` 分支：
    //   换圣印时旧圣印 aura 保留 `CalculateTime(400)` 毫秒再删）。**我们只负责时机**，
    //   不维护影子圣印、不自己算双印伤害。
    //
    //   站长的口径逐条落到代码：
    //     ① **平砍计时驱动**：读 `getAttackTimer(BASE_ATTACK)`（核心 `Unit::Update` 每 tick 递减，
    //        可用；RANGED 那个是死值别用）。`swing=<剩余ms>` 就是"下一刀还有多久"。
    //     ② **圣印舞**：剩余 ≤ `twist_window_ms`（默认 350）且当前挂的是**命令** ⇒ 切**鲜血**
    //        （联盟切**正义**，站长口径）。命令用 rank1（`command_rank`），鲜血/正义用满级。
    //        切完打一条 `[DPSFSM-TWIST]`，便于验收"真的切了"。
    //     ③ **2 刀 1 舞**：`twist_every_swings`（默认 2）——用"平砍计时器读数跳回攻速"数平砍，
    //        到点才舞；其余平砍正常挂着命令（舞完由 `retRestoreSeal` 在**非窗口**时切回命令，
    //        避免回切本身又触发一次双印、把节奏变成"每刀都舞"）。
    //     ④ **审判禁区**：`judgement` 会吃掉当前圣印 ⇒ 只在 `swing > judge_gcd_ms`（默认 1500，
    //        一个 GCD）时放；放完 `retNeedSeal=true`，下一手立刻补命令圣印。
    //     ⑤ **优先级**：舞 > 十字军打击（6s CD）> 审判 > 奉献/驱邪；CS 转好但与舞同 tick 冲突时先舞。
    //
    //   填充与蓝量：
    //     · `consecration` 单体 rank1（`consecration_rank`）；复仇之怒期间用满级；群架（≥aoe_targets）
    //       也用满级并提到最前；蓝 < `consecration_mana`（25%）⇒ 奉献与驱邪一起停。
    //     · `exorcism` 只对亡灵/恶魔（`GetCreatureType()`）进候选。
    //   爆发：`avenging wrath` + 饰品 + `burst_potion`（1=加速药水（默认，骑士有蓝但爆发窗口换的是伤害）、
    //     2=法力药水、0=不喝）；`fight_length_est`（默认 180）≤120 ⇒ 等到 `burst_delay`（默认 60）
    //     才开（等嗜血后半段）；>120 ⇒ 开场就开。
    //   恢复：蓝 < `recover_mana`（20%）⇒ 先 `UseManaPotion`；`use_seal_of_wisdom`（默认 0，先别开）
    //     =1 时改用智慧圣印替换鲜血/命令。
    //   防护/神圣**不接**：派发处就排除，`TickRetFsm` 里再兜一次 Decline。
    //
    //   可复用（不重新发明）：`BuildSnapshot`、`CastFirst/TryCast/TryCastSelf/CastSelfCentered`、
    //   `SpellIdAtRank`、`AuraRemain`、`TickResult{Acted,Hold,Decline}`、`EvalThreat`、
    //   `UseManaPotion`、`UseTrinket`、`TP`。
    // ==========================================================================

    // [2026-11-01 站长口径] 自身中心 AoE 的**按 id** 版本：`CastSelfCentered` 只吃名字（一律顶到
    //   最高 rank），而惩戒单目标要放 1 级奉献省蓝、复仇之怒期间才用满级 ⇒ 必须能指定 id。
    //   入口与 CastSelfCentered 同一口径（核心 `Unit::CastSpell(self)`：奉献是 TARGET_UNIT_CASTER，
    //   不是 DEST_LOCATION；走 bot 的 CanCastSpell 会被判成"负法术 + 友方目标"）。
    bool CastSelfCenteredId(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 id, char const* name)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        if (!Ready(s.bot, id))
            return false;
        SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
        if (entry && s.bot->HasGCD(entry))
            return false;    // 别顶掉正在转的 GCD

        SpellCastResult const res = FsmCast(s.bot, __func__, s.bot, id, uint32(TRIGGERED_NONE));
        if (res != SPELL_CAST_OK)
        {
            time_t const now = time(nullptr);
            if (!m->lastConsLog || now - m->lastConsLog >= 10)
            {
                m->lastConsLog = now;
                sLog.outError("[DPSFSM-RET] %s 放不出 %s：id=%u result=%d",
                    s.bot->GetName(), name, id, int(res));
            }
            return false;
        }
        ++m->castCount;
        m->castThisTick = true;
        m->lastOk[id] = time(nullptr);
        m->lastCastId = id;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        return true;
    }

    // 惩戒这一轮要用到的法术 id（一次取全：SpellId/SpellIdAtRank 都有 per-bot 缓存，取多几次不贵）。
    struct RetSealIds
    {
        uint32 command = 0;          // 命令圣印 rank1（站长口径：命令只用 1 级）
        uint32 twist = 0;            // 鲜血（部落）/ 正义（联盟），满级
        uint32 wisdom = 0;           // 智慧圣印（恢复开关，默认不用）
        uint32 avenging = 0;
        uint32 crusader = 0;
        uint32 judgement = 0;
        uint32 consecration1 = 0;
        uint32 consecrationMax = 0;
        uint32 holyWrath = 0;
        char const* twistName = "seal of blood";
    };

    void RetLoadIds(PlayerbotAI* ai, BotMem* m, RetSealIds& out)
    {
        Player* bot = ai->GetBot();
        // [2026-11-01 站长口径] 联盟没有鲜血圣印 ⇒ 用正义圣印当"舞"的另一半（站长口径原文：联盟：正义）。
        out.twistName = (bot->GetTeam() == HORDE) ? "seal of blood" : "seal of righteousness";
        double const cmdRank = TP(m, "command_rank", 1.0);
        out.command = SpellIdAtRank(ai, m, "seal of command", uint32(cmdRank < 1.0 ? 1 : int(cmdRank)), false);
        out.twist = SpellId(ai, bot, m, out.twistName, false);
        out.wisdom = SpellId(ai, bot, m, "seal of wisdom", false);
        out.avenging = SpellId(ai, bot, m, "avenging wrath", false);
        out.crusader = SpellId(ai, bot, m, "crusader strike", false);
        out.judgement = SpellId(ai, bot, m, "judgement", false);
        out.consecrationMax = SpellId(ai, bot, m, "consecration", false);
        double const consRank = TP(m, "consecration_rank", 1.0);
        out.consecration1 = SpellIdAtRank(ai, m, "consecration", uint32(consRank < 1.0 ? 1 : int(consRank)), false);
        out.holyWrath = SpellId(ai, bot, m, "holy wrath", false);
    }

    bool RetIsUndeadOrDemon(Unit* u)
    {
        if (!u)
            return false;
        uint32 const type = u->GetCreatureType();
        return type == CREATURE_TYPE_UNDEAD || type == CREATURE_TYPE_DEMON;
    }

    // 自身某个 aura 的剩余毫秒（按**精确 id**——命令是 rank1，`AuraRemain(name)` 会去查最高 rank，
    //   对 rank1 的命令圣印恒返回 0，所以这里不能用它）。
    int RetSealRemainMs(Player* bot, uint32 id)
    {
        if (!id)
            return 0;
        SpellAuraHolder* holder = bot->GetSpellAuraHolder(id);
        if (!holder)
            return 0;
        int const dur = holder->GetAuraDuration();
        return dur < 0 ? 999999 : dur;
    }

    // 按 id 挂自身圣印：圣印是 TARGET_UNIT_CASTER 的自身增益，直接走核心 `Unit::CastSpell(self)`
    //   （与 CastChecked 里 TARGET_FRIENDLY 的 selfFix 同一条路），自己守 GCD/会没会。
    bool RetCastSealId(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 id)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        if (!Ready(s.bot, id) || s.bot->HasAura(id))
            return false;
        SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
        if (entry && s.bot->HasGCD(entry))
            return false;    // GCD 没转好：这一 tick 切不了，等下一 tick

        SpellCastResult const res = FsmCast(s.bot, __func__, s.bot, id, uint32(TRIGGERED_NONE));
        if (res != SPELL_CAST_OK)
            return false;
        ++m->castCount;
        m->castThisTick = true;
        m->lastOk[id] = time(nullptr);
        m->lastCastId = id;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        return true;
    }

    // 日志里的 seal=：当前挂的是哪一个（短名，验收脚本好切）。
    char const* RetSealShortName(Player* bot, RetSealIds const& ids)
    {
        if (ids.wisdom && bot->HasAura(ids.wisdom))  return "wisdom";
        if (ids.command && bot->HasAura(ids.command)) return "command";
        if (ids.twist && bot->HasAura(ids.twist))
            return (ids.twistName && strcmp(ids.twistName, "seal of blood") == 0) ? "blood" : "righteousness";
        return "none";
    }

    // [DPSFSM-RET] <bot> swing=<剩余ms> seal=<name> twists=<n> cs=<0/1> mana=<%> target=<hp%>：10 秒一条。
    //   cs = 十字军打击这一 tick 是否可用（学会 + 冷却/GCD 就绪）；twists = 本场累计舞次数。
    void RetLogTick(BotMem* m, Snapshot& s, RetSealIds const& ids, int swingMs)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (m->lastRetLog && WorldTimer::getMSTimeDiff(m->lastRetLog, safeNow) < 10000)
            return;
        m->lastRetLog = safeNow;
        bool const csReady = ids.crusader && Ready(s.bot, ids.crusader);
        sLog.outError("[DPSFSM-RET] %s swing=%d seal=%s twists=%u cs=%d mana=%.0f target=%.0f",
            s.bot ? s.bot->GetName() : "-", swingMs, RetSealShortName(s.bot, ids),
            m->retTwistCount, csReady ? 1 : 0, s.power, s.targetHp);
    }

    // 爆发时间门（站长口径）：
    //   fight_length_est ≤ 120 秒 ⇒ 稍等（等嗜血后半段）：开打后 `burst_delay`（默认 60）秒才开；
    //   > 120 秒 ⇒ 开场就开。
    bool RetBurstTimeOk(BotMem* m, uint32 nowMs)
    {
        if (!m->retEngagedAt)
            return true;
        double const fightLen = TP(m, "fight_length_est", 180.0);
        double const elapsed = double(WorldTimer::getMSTimeDiff(m->retEngagedAt, nowMs)) / 1000.0;
        double delay = 0.0;
        if (fightLen <= 120.0)
            delay = std::min(TP(m, "burst_delay", 60.0), fightLen * 0.5);
        return elapsed >= delay;
    }

    // 状态转移：Idle → Recover（蓝 < recover_mana）→ Aoe（≥aoe_targets）→ Approach（够不着）
    //   → Execute（目标 < execute_hp，锤子）→ Burst（时间门 + 复仇之怒就绪 + 仇恨不是 Wait）→ Maintain。
    State EvalRet(BotMem* m, Snapshot& s, ThreatLevel threat, RetSealIds const& ids)
    {
        if (!s.target)
            return State::Idle;

        // 近战范围用核心判定（与 legacy TickPaladin 同一口径：表面距离会把"中心 5.0 码"误判成在范围内）。
        //   放在最前：够不着就先让引擎把位置带过去，任何自身中心 AoE / 审判都别对着空地放。
        if (!s.bot->CanReachWithMeleeAttack(s.target))
            return State::Approach;

        // 蓝紧：只是"停填充 + 喝药"，不是停手（惩戒的审判/十字军/圣印消耗很低，停手反而白丢 DPS）
        if (s.power < float(TP(m, "recover_mana", 20.0)))
            return State::Recover;

        if (AoeCount10(s, m) >= int(TP(m, "aoe_targets", 3.0)))
            return State::Aoe;

        if (s.targetHp <= float(TP(m, "execute_hp", 20.0)))
            return State::Execute;

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (safeNow < m->retBurstUntil)
            return State::Burst;
        if (threat != ThreatLevel::Wait
            && ids.avenging && Ready(s.bot, ids.avenging)
            && RetBurstTimeOk(m, safeNow))
            return State::Burst;

        return State::Maintain;
    }

    ai::dpsfsm::TickResult TickRetFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        // 防护/神圣不归这张图（派发处已排除，这里再兜一次；派发以后若加专精也不会误接管）
        if (m->spec != Spec::Retribution)
            return TickResult::Decline;
        if (!s.target)
            return TickResult::Decline;

        // 读条中（驱邪 1.5 秒）：一个技能都不插，否则会把这一发顶掉
        if (s.casting)
            return TickResult::Acted;

        Player* bot = s.bot;
        if (s.target != bot)
            ai::dpsfsm::FaceForCombat(bot, s.target);   // Acted/Hold 时引擎整 tick 不跑，朝向得自己转

        // 换目标 = 换一场战斗：交战计时/平砍计数/舞次数/爆发窗口都从头来
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        ObjectGuid const targetGuid = s.target->GetObjectGuid();
        if (targetGuid != m->retTarget)
        {
            m->retTarget = targetGuid;
            m->retEngagedAt = safeNow;
            m->retBurstUntil = 0;
            m->retSwings = 0;
            m->retTwistCount = 0;
            m->retPrevSwingMs = -1;
            m->retNeedSeal = false;
            m->retRestoreSeal = false;
        }
        if (!m->retEngagedAt)
            m->retEngagedAt = safeNow;

        // ① 平砍计时（站长口径：BASE 计时器可用；RANGED 是死值别用）
        int const swingMs = int(bot->getAttackTimer(BASE_ATTACK));
        // 平砍成功 ⇒ 核心 resetAttackTimer() 把读数跳回攻速；读数"突然变大"就说明刚刚过了一刀。
        //   失败挥击（不在范围/朝向错）核心只把计时器设成 100ms，不会触发这个跳变。
        if (m->retPrevSwingMs >= 0 && swingMs > m->retPrevSwingMs + 800)
            ++m->retSwings;
        m->retPrevSwingMs = swingMs;

        RetSealIds ids;
        RetLoadIds(ai, m, ids);

        int twistWindow = int(TP(m, "twist_window_ms", 350.0));
        if (twistWindow < 0) twistWindow = 0;
        // 核心 [SEALTWIST] 的保留窗口是 400ms（Unit.cpp → `CalculateTime(400)`，注释写的是 300ms）。
        //   这里留 20ms 余量 ⇒ 上限 380；默认 350 稳稳落在窗口里。
        if (twistWindow > 380) twistWindow = 380;
        int const twistEvery = std::max(1, int(TP(m, "twist_every_swings", 2.0)));
        int const judgeGcd = int(TP(m, "judge_gcd_ms", 1500.0));

        bool const wisdomMode = (TP(m, "use_seal_of_wisdom", 0.0) >= 1.0)
            && s.power < float(TP(m, "recover_mana", 20.0)) && ids.wisdom != 0;

        bool const commandUp = ids.command && bot->HasAura(ids.command);
        bool const twistUp = ids.twist && bot->HasAura(ids.twist);
        bool const wisdomUp = ids.wisdom && bot->HasAura(ids.wisdom);
        bool const sealUp = commandUp || twistUp || wisdomUp;
        bool const inWindow = swingMs > 0 && swingMs <= twistWindow;

        ThreatLevel const threat = EvalThreat(m, s);
        State const st = EvalRet(m, s, threat, ids);

        TickResult result = TickResult::Decline;

        // ② 圣印舞（最高优先级）：窗口内且当前挂命令、且"2 刀 1 舞"到点 ⇒ 切鲜血/正义。
        //   核心会保留旧命令 aura 400ms ⇒ 这一刀双印；我们只负责在 400ms 之前把新圣印放出来。
        if (!wisdomMode && inWindow && ids.command && ids.twist && commandUp
            && int(m->retSwings) >= twistEvery)
        {
            if (RetCastSealId(ai, m, s, ids.twist))
            {
                sLog.outError("[DPSFSM-TWIST] %s swing=%d from=seal of command to=%s",
                    bot->GetName(), swingMs, ids.twistName);
                ++m->retTwistCount;
                m->retSwings = 0;
                m->retRestoreSeal = true;
                result = TickResult::Acted;
            }
        }

        // ③ 圣印维护 / 舞后回切 / 审判后补印（审判会吃掉圣印，必须立刻补）
        if (result == TickResult::Decline && wisdomMode)
        {
            // 恢复模式：用智慧圣印换续航（默认关，`use_seal_of_wisdom=1` 才走）
            if (!wisdomUp && RetCastSealId(ai, m, s, ids.wisdom))
                result = TickResult::Acted;
        }
        else if (result == TickResult::Decline)
        {
            if (m->retRestoreSeal && !inWindow && commandUp)
                m->retRestoreSeal = false;      // 已经回到命令（舞完的下一手），不用再补

            bool needSeal = false;
            if (m->retNeedSeal)
            {
                needSeal = true;                // 审判刚吃掉圣印：**不管窗口**，下一手立刻补
            }
            else if (m->retRestoreSeal && !inWindow)
            {
                needSeal = true;                // 舞完回切命令（非窗口，避免回切也双印）
            }
            else if (ids.command ? (!commandUp && !twistUp) : !twistUp)
            {
                needSeal = true;                // 开局 / 圣印掉了
            }
            else if (ids.command && commandUp && !inWindow
                && RetSealRemainMs(bot, ids.command) < 2000)
            {
                needSeal = true;                // 命令快到期，非窗口时续一次
            }

            if (needSeal)
            {
                uint32 const want = ids.command ? ids.command : ids.twist;
                if (want && RetCastSealId(ai, m, s, want))
                {
                    m->retNeedSeal = false;
                    m->retRestoreSeal = false;
                    result = TickResult::Acted;
                }
            }
        }

        // ③.5 回切/补印还没成功（多半是上一个 GCD 还在转）：这一手**先别拿 CS/审判去占 GCD**。
        //   实测（60 秒 5 轮）舞次数只有 4.4/轮：舞完想切回命令，GCD 一转好就被十字军打击/审判抢走，
        //   命令迟迟挂不回去 ⇒ 下一轮"2 刀 1 舞"的计数到点了也没有命令可切。
        //   这里让回切优先；蓝不够放圣印（rank1 只花 65）时不拦，避免低蓝时把自己锁死。
        bool const sealBlocked = !wisdomMode && ids.command && !commandUp
            && (m->retRestoreSeal || m->retNeedSeal)
            && bot->GetPower(POWER_MANA) >= 100;
        if (result == TickResult::Decline && sealBlocked)
        {
            if (st == State::Burst && m->state != State::Burst)
                m->retBurstUntil = safeNow + 5000;
            LogTransition(ai, m, s, st);
            RetLogTick(m, s, ids, swingMs);
            return TickResult::Decline;
        }

        // ④ 爆发（Burst 状态）：复仇之怒 → 饰品 → 药水（一个 GCD 一手，跨几个 tick 放完）
        if (result == TickResult::Decline && st == State::Burst)
        {
            if (ids.avenging && TryCastSelf(ai, m, s, "avenging wrath"))
                result = TickResult::Acted;
            else if (UseTrinket(ai, m, s))
                result = TickResult::Acted;
            else
            {
                int const potion = int(TP(m, "burst_potion", 1.0));
                if (potion == 1)
                {
                    if (UseHastePotion(m, s, true))
                        result = TickResult::Acted;
                }
                else if (potion == 2)
                {
                    if (UseManaPotion(m, s))
                        result = TickResult::Acted;
                }
            }
        }

        // ⑤ 锤子（目标 < execute_hp）：TBC 惩戒的斩杀技；木桩满血时这条**永远不触发**（见回报）。
        if (result == TickResult::Decline && st == State::Execute
            && CastFirst(ai, m, s, { "hammer of wrath" }))
            result = TickResult::Acted;

        // ⑥ 群架：奉献优先级上调（满级），亡灵/恶魔再加神圣之怒
        bool const manaOk = s.power >= float(TP(m, "consecration_mana", 25.0));
        if (result == TickResult::Decline && st == State::Aoe)
        {
            uint32 const consId = ids.consecrationMax ? ids.consecrationMax : ids.consecration1;
            if (manaOk && consId && CastSelfCenteredId(ai, m, s, consId, "consecration"))
                result = TickResult::Acted;
            else if (manaOk && RetIsUndeadOrDemon(s.target) && ids.holyWrath
                && CastSelfCenteredId(ai, m, s, ids.holyWrath, "holy wrath"))
                result = TickResult::Acted;
        }

        // ⑦ 十字军打击（6s CD）—— 排在审判之前
        if (result == TickResult::Decline && ids.crusader
            && CastFirst(ai, m, s, { "crusader strike" }))
            result = TickResult::Acted;

        // ⑧ 审判：只在"平砍剩余 > 一个 GCD"时放（否则吃掉圣印、这一刀落空）；
        //    放完 retNeedSeal=true，下一手立刻补印（③ 里处理）。
        if (result == TickResult::Decline && sealUp && swingMs > judgeGcd
            && CastFirst(ai, m, s, { "judgement" }))
        {
            m->retNeedSeal = true;
            result = TickResult::Acted;
        }

        // ⑨ 单体填充：奉献 rank1（复仇之怒期间满级）→ 驱邪（仅亡灵/恶魔）。蓝 < consecration_mana 时都停。
        if (result == TickResult::Decline && manaOk)
        {
            bool const awUp = ids.avenging && bot->HasAura(ids.avenging);
            uint32 const consId = (awUp || st == State::Aoe)
                ? (ids.consecrationMax ? ids.consecrationMax : ids.consecration1)
                : (ids.consecration1 ? ids.consecration1 : ids.consecrationMax);
            if (consId && CastSelfCenteredId(ai, m, s, consId, "consecration"))
                result = TickResult::Acted;
            else if (RetIsUndeadOrDemon(s.target) && AffordSpell(ai, m, s, "exorcism")
                && CastFirst(ai, m, s, { "exorcism" }))
                result = TickResult::Acted;
        }

        // ⑩ 恢复：蓝 < recover_mana ⇒ 先喝法力药水（UseManaPotion 内部按蓝缺口判断）；
        //    智慧圣印在 ③ 里处理。这里不 return，输出照打（填充已被蓝门挡住）。
        if (result == TickResult::Decline && st == State::Recover)
        {
            if (UseManaPotion(m, s))
                result = TickResult::Acted;
        }

        // 进入 Burst 的那一刻开窗口，让"复仇之怒 → 饰品 → 药水"跨几个 tick 依次放完
        if (st == State::Burst && m->state != State::Burst)
            m->retBurstUntil = safeNow + 5000;

        LogTransition(ai, m, s, st);
        RetLogTick(m, s, ids, swingMs);
        return result;
    }

    // =====================================================================================
    // [2026-11-01 站长口径] 萨满接进 mode=5（第八张职业图）：元素（Elemental）+ 增强（Enhancement）。
    //   恢复（Restoration）**不做 DPS**：派发处不选它，`TickShamanFsm` 里也 Decline，
    //   继续走 legacy `TickShaman`（治疗以后单独做）。
    //
    //   ① 图腾子系统（三系共用，必须先做）—— 核心坑（KNOWN_ISSUES §10.53 实证）：
    //     施放图腾后 `GetTotemGuid(slot)` **仍为空**（召唤走 SPELL_EFFECT_SUMMON，没有登记成
    //     玩家的图腾槽位）⇒ **绝不能按槽位判空**，否则每 tick 都重铺、把 GCD 全吃光
    //     （实测：25 秒放了 20 次法力之泉，元素萨 dps 410~818 → 0~250）。
    //     ⇒ 自己记账（BotMem 的 totemCastAt / totemEntry / totemExpireAt / totemPos），四条判据：
    //         ① 槽位没有登记过（从没插过 / 上一轮清过）
    //         ② 剩余时间 < totem_refresh_ms(3000)
    //         ③ 离插下去的位置 > totem_range(40)（队伍移动，光环照不到）
    //         ④ 想要的法术变了（切图腾组：单体↔群体、元素↔增强、图腾舞 优雅↔风怒）
    //     图腾时长取 `SpellEntry` 的 Duration（sSpellMgr.GetSpellDuration）；拿不到/无限按 120 秒兜底。
    //     补图腾占**一个 GCD**，优先级：空槽/快到期 > 输出技能。
    //   ② 三系图腾组（站长口径）：
    //     元素：大地 stoneskin（或 tremor 功能优先）/ 火焰 totem of wrath / 水 mana spring / 空气 wrath of air
    //     增强：大地 strength of earth / 火焰 magma(群) 或 searing(单) / 水 mana spring / 空气 windfury
    //   ③ 图腾舞（增强，可选）：空气槽插风怒后立刻换优雅，twist_period_ms(10s) 后再换回。
    //     `totem_twist_enable` 默认 -1=自动：本小队近战 ≥ twist_melee_min(2) 才开。
    // =====================================================================================

    char const* ShTotemSlotKey(int slot)
    {
        switch (slot)
        {
            case TOTEM_SLOT_EARTH: return "earth";
            case TOTEM_SLOT_FIRE:  return "fire";
            case TOTEM_SLOT_WATER: return "water";
            case TOTEM_SLOT_AIR:   return "air";
        }
        return "?";
    }

    // 图腾时长（毫秒）：从**召唤法术**的 Duration 取。
    //   TBC 的图腾召唤法术 DurationIndex 大多是 4（=120 秒），灼热/熔岩/新星另有值；
    //   拿不到（没有 entry / DurationIndex 缺失）或 -1（无限）都按 120 秒兜底 —— 宁可早补，不要空着。
    int ShTotemDurationMs(uint32 id)
    {
        SpellEntry const* entry = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
        int32 const d = entry ? GetSpellDuration(entry) : 0;
        if (d <= 0)
            return 120000;
        return int(d);
    }

    bool ShHasTotem(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        // warn=false：低等级 bot 本来就可能没学某个图腾，不能每 tick 刷 "没有可用技能"
        return SpellId(ai, s.bot, m, name, false) != 0;
    }

    // 图腾组的上下文（一次 tick 算好，传给规划函数）
    struct ShTotemCtx
    {
        bool elemental = false;
        bool enhance = false;
        bool preparing = false; // No autonomous offensive summons before admission.
        bool inAoe = false;      // 群架：火焰槽换成 magma（增强）/ magma（元素）
        bool twist = false;      // 图腾舞开（只影响空气槽，由 ShTickTwist 单独处理）
        // [2026-11-01 站长口径] **恢复萨**也走这套图腾子系统（HealCore 调 ShTickTotems）：
        //   不加新记账、不重写 ShTotemNeed，只多一档"按小队类型选图腾"的口径。
        bool resto = false;
        bool restoMelee = false; // 本小队近战居多 ⇒ 优雅/大地之力；否则 空气之怒/石甲
        bool restoHealStream = false; // 水槽改用治疗之泉（默认法力之泉）
    };

    // 这一槽这一手**该插哪个**图腾（nullptr = 这槽不插）。
    //   名字一律用 DB 规范名；`SpellId(..., false)` 返回 0（没学）就静默跳过，不报错。
    // Only metadata is shared. Combat observations and throttling belong to each bot.
    void ShUpdateTotemThreat(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 now)
    {
        Player* bot = s.bot;
        if (m->shTotemThreatAt && m->shTotemThreatMap == bot->GetMapId()
            && m->shTotemThreatInstance == bot->GetInstanceId()
            && WorldTimer::getMSTimeDiff(m->shTotemThreatAt, now) < 250) return;
        m->shTotemThreatAt = now;
        m->shTotemThreatMap = bot->GetMapId();
        m->shTotemThreatInstance = bot->GetInstanceId();
        m->shFearFoe = m->shFearCasting = m->shSpellFoe = false;
        m->shEarthRescue = m->shFireBurst = false;
        if (!bot->IsInCombat() && !s.target) return;
        struct FearData
        {
            uint32 loadedAt = 0;
            std::map<uint32, std::pair<bool, bool>> creatures;
        };
        static thread_local std::map<uint32, FearData> cache;
        FearData& data = cache[bot->GetMapId()];
        if (!data.loadedAt || WorldTimer::getMSTimeDiff(data.loadedAt, now) >= 60000)
        {
            data.loadedAt = now;
            std::unique_ptr<QueryResult> rows = CharacterDatabase.PQuery(
                "SELECT `entry`,`has_fear`,`has_spell` FROM `ai_playerbot_cc_creature` WHERE `map`='%u'", bot->GetMapId());
            if (rows)
            {
                data.creatures.clear();
                do
                {
                    Field* f = rows->Fetch();
                    data.creatures[f[0].GetUInt32()] = { f[1].GetUInt32() != 0, f[2].GetUInt32() != 0 };
                } while (rows->NextRow());
            }
        }
        std::vector<Unit*> foes;
        CountHostilesNear(ai, bot, 40.0f, &foes, true);
        auto addKnownFoe = [&](Unit* foe)
        {
            if (!foe || !foe->IsInWorld() || !foe->IsAlive() || !foe->IsInMap(bot)
                || bot->GetDistance(foe) > 40.0f || !sServerFacade.IsHostileTo(bot, foe)) return;
            if (bot->IsInCombat() && !PossibleAttackTargetsValue::IsEngagedAttacker(foe, bot)) return;
            if (std::find(foes.begin(), foes.end(), foe) == foes.end()) foes.push_back(foe);
        };
        addKnownFoe(s.target);
        if (bot->IsInCombat() && bot->GetGroup())
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsInMap(bot)) continue;
                addKnownFoe(member->GetVictim());
                for (Unit* attacker : member->getAttackers()) addKnownFoe(attacker);
            }
        int firePack = 0;
        Unit* fireTarget = nullptr;
        for (Unit* foe : foes)
        {
            if (!foe || !foe->IsAlive() || (!PossibleAttackTargetsValue::IsEngagedAttacker(foe, bot)
                && (bot->IsInCombat() || foe != s.target))) continue;
            if (bot->GetDistance(foe) <= 20.0f && PossibleAttackTargetsValue::AllowsTarget(foe, bot)
                && !AttackAction::WaitingForTankThreat(ai, bot, foe))
            {
                ++firePack;
                if (!fireTarget || foe == s.target || (fireTarget != s.target && partypos::IsBossLike(foe)))
                    fireTarget = foe;
            }
            auto const known = data.creatures.find(foe->GetEntry());
            if (known != data.creatures.end())
            {
                m->shFearFoe = m->shFearFoe || known->second.first;
                m->shSpellFoe = m->shSpellFoe || known->second.second;
            }
            for (CurrentSpellTypes slot : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
            {
                Spell* cast = foe->GetCurrentSpell(slot);
                if (!cast || !cast->m_spellInfo) continue;
                SpellEntry const* spell = cast->m_spellInfo;
                bool fear = spell->Mechanic == MECHANIC_FEAR || spell->Mechanic == MECHANIC_CHARM
                    || spell->Mechanic == MECHANIC_SLEEP;
                for (uint8 e = 0; e < MAX_EFFECT_INDEX; ++e)
                    fear = fear || spell->EffectApplyAuraName[e] == SPELL_AURA_MOD_FEAR
                        || spell->EffectApplyAuraName[e] == SPELL_AURA_MOD_CHARM
                        || spell->EffectMechanic[e] == MECHANIC_SLEEP;
                m->shFearCasting = m->shFearCasting || fear;
            }
            Unit* victim = foe->GetVictim();
            Player* member = victim && victim->GetTypeId() == TYPEID_PLAYER ? static_cast<Player*>(victim) : nullptr;
            bool const inParty = member && (member == bot || (bot->GetGroup()
                && bot->GetGroup()->SameSubGroup(bot, member)));
            if (inParty && !PlayerbotAI::IsTank(member) && member->GetHealthPercent() <= 50.0f
                && !partypos::IsBossLike(foe)) m->shEarthRescue = true;
        }
        if (fireTarget && bot->IsInCombat())
        {
            bool const burst = partypos::IsBossLike(fireTarget)
                && (bot->HasAura(2825) || bot->HasAura(32182) || fireTarget->GetHealthPercent() <= BurstHp(m));
            m->shFireBurst = firePack >= int(TP(m, "aoe_pack", 3.0)) || burst;
        }
        m->shFearFoe = m->shFearFoe || m->shFearCasting;
    }

    void ShSyncTotemSlot(BotMem* m, Snapshot& s, int slot)
    {
        Totem* totem = s.bot->GetTotem(TotemSlot(slot));
        if (totem && totem->IsAlive())
        {
            m->totemObserved[slot] = totem->GetObjectGuid();
            uint32 const id = totem->GetCreatedBySpellId();
            if (id)
            {
                if (m->totemEntry[slot] != id || !m->totemCastAt[slot])
                    m->totemCastAt[slot] = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                m->totemEntry[slot] = id;
                m->totemExpireAt[slot] = WorldTimer::getMSTime() + totem->GetTotemDuration();
                m->totemPos[slot][0] = totem->GetPositionX();
                m->totemPos[slot][1] = totem->GetPositionY();
                m->totemPos[slot][2] = totem->GetPositionZ();
            }
        }
        else if (m->totemObserved[slot])
        {
            // An observed object died or was removed. Do not keep its guardian
            // alive only in the planner's ledger until the original timeout.
            m->totemObserved[slot].Clear();
            m->totemEntry[slot] = m->totemExpireAt[slot] = m->totemCastAt[slot] = 0;
        }
    }

    bool ShElementalTotemActive(PlayerbotAI* ai, BotMem* m, Snapshot& s, int slot, char const* name)
    {
        ShSyncTotemSlot(m, s, slot);
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        uint32 const now = WorldTimer::getMSTime();
        return id && m->totemEntry[slot] == id && m->totemCastAt[slot] && m->totemExpireAt[slot] > now;
    }

    // [2026-11-17 站长口径] 法力之潮图腾（水槽 5 分钟大 CD）：队伍里够多人缺蓝才放。
    //   `mana_tide_mana`(40%)=低于该比例算缺蓝；`mana_tide_count`(2)=至少几个人缺（含自己）。
    //   没人缺蓝就不占水槽 —— 否则顶掉法力之泉/治疗之泉，反而更亏。
    static bool ShManaTideWanted(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        (void)ai;
        if (!bot || !bot->IsInWorld())
            return false;
        float const low = float(TP(m, "mana_tide_mana", 40.0));
        int const need = std::max(1, int(TP(m, "mana_tide_count", 2.0)));
        int lowCount = 0;
        auto check = [&](Player* p)
        {
            if (!p || !p->IsAlive() || !p->IsInWorld() || p->GetMapId() != bot->GetMapId())
                return;
            if (!p->GetMaxPower(POWER_MANA))
                return;
            if (p->GetPowerPercent(POWER_MANA) < low)
                ++lowCount;
        };
        check(bot);
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (ref->getSource() != bot)
                    check(ref->getSource());
        return lowCount >= need;
    }

    char const* ShDesiredTotem(PlayerbotAI* ai, BotMem* m, Snapshot& s, ShTotemCtx const& c, int slot)
    {
        if (slot == TOTEM_SLOT_WATER && partypos::EncounterPoisonTotem(s.bot)
            && ShHasTotem(ai, m, s, "poison cleansing totem"))
            return "poison cleansing totem";
        // [2026-11-17 站长口径] 法力之潮：旧策略图里有、FSM 表里漏了 ⇒ 线上萨满从来不放。
        //   放在水槽最前面（清毒优先），放下去就保持到它自己消失，别被泉图腾顶掉。
        if (slot == TOTEM_SLOT_WATER && ShHasTotem(ai, m, s, "mana tide totem"))
        {
            if (ShElementalTotemActive(ai, m, s, slot, "mana tide totem"))
                return "mana tide totem";
            uint32 const manaTideId = SpellId(ai, s.bot, m, "mana tide totem", false);
            // 只在战斗中放（5 分钟 CD，不值得脱战空放）；已经放着的一直保留到消失。
            if (s.bot->IsInCombat() && manaTideId && Ready(s.bot, manaTideId) && ShManaTideWanted(ai, m, s.bot))
                return "mana tide totem";
        }
        if (slot == TOTEM_SLOT_EARTH && m->shFearFoe && ShHasTotem(ai, m, s, "tremor totem"))
            return "tremor totem";
        if (slot == TOTEM_SLOT_AIR && m->shSpellFoe && ShHasTotem(ai, m, s, "grounding totem"))
            return "grounding totem";
        if (slot == TOTEM_SLOT_FIRE && ShElementalTotemActive(ai, m, s, slot, "fire elemental totem"))
            return "fire elemental totem";
        if (ShElementalTotemActive(ai, m, s, slot, "earth elemental totem") && slot == TOTEM_SLOT_EARTH
            && !(s.bot->IsInCombat() && m->shFearFoe))
            return "earth elemental totem";
        if (!c.preparing && s.bot->IsInCombat())
        {
            if (slot == TOTEM_SLOT_EARTH)
            {
                if (m->shFearFoe && ShHasTotem(ai, m, s, "tremor totem")) return "tremor totem";
                if (ShElementalTotemActive(ai, m, s, slot, "earth elemental totem")
                    || (m->shEarthRescue && Ready(s.bot, SpellId(ai, s.bot, m, "earth elemental totem", false))))
                    return "earth elemental totem";
            }
            if (slot == TOTEM_SLOT_FIRE
                && (ShElementalTotemActive(ai, m, s, slot, "fire elemental totem")
                    || (m->shFireBurst && Ready(s.bot, SpellId(ai, s.bot, m, "fire elemental totem", false)))))
                return "fire elemental totem";
        }
        // Searing/magma/nova can acquire enemies autonomously; defer those to combat.
        if (c.preparing && slot == TOTEM_SLOT_FIRE)
            return ShHasTotem(ai, m, s, "totem of wrath") ? "totem of wrath" : nullptr;
        if (c.elemental)
        {
            switch (slot)
            {
                case TOTEM_SLOT_EARTH:
                    return "stoneskin totem";
                case TOTEM_SLOT_FIRE:
                    // AOE 起手只放一次火元素新星（5 秒后自己炸），之后火焰槽回到熔岩图腾
                    if (c.inAoe && !m->shAoeNova && ShHasTotem(ai, m, s, "fire nova totem"))
                        return "fire nova totem";
                    if (c.inAoe)
                        return ShHasTotem(ai, m, s, "magma totem") ? "magma totem" : "searing totem";
                    // 站长口径：元素火焰槽 = 愤怒图腾（3% 命中 + 3% 法爆）；没这天赋就退回灼热
                    return ShHasTotem(ai, m, s, "totem of wrath") ? "totem of wrath" : "searing totem";
                case TOTEM_SLOT_WATER:
                    return "mana spring totem";
                case TOTEM_SLOT_AIR:
                    return ShHasTotem(ai, m, s, "wrath of air totem") ? "wrath of air totem" : "grace of air totem";
            }
            return nullptr;
        }
        if (c.enhance)
        {
            switch (slot)
            {
                case TOTEM_SLOT_EARTH: return "strength of earth totem";
                case TOTEM_SLOT_FIRE:
                    // 站长口径：群架熔岩图腾、单体灼热图腾；AOE 起手先来一发火元素新星（只一次）
                    if (c.inAoe && !m->shAoeNova && ShHasTotem(ai, m, s, "fire nova totem"))
                        return "fire nova totem";
                    return c.inAoe ? "magma totem" : "searing totem";
                case TOTEM_SLOT_WATER: return "mana spring totem";
                case TOTEM_SLOT_AIR:   return c.twist ? "grace of air totem" : "windfury totem";
            }
            return nullptr;
        }
        // [2026-11-01 站长口径] **恢复萨的图腾组**（按小队类型，不按伤害类型）：
        //   空气 法系 wrath of air / 近战 grace of air；火 totem of wrath（没有就 searing）；
        //   水 mana spring / healing stream；大地 stoneskin / strength。
        //   ⚠ 火焰槽这里**不放火元素新星**：治疗者不该把 GCD 花在召唤物上。
        if (c.resto)
        {
            switch (slot)
            {
                case TOTEM_SLOT_EARTH:
                    return c.restoMelee ? "strength of earth totem" : "stoneskin totem";
                case TOTEM_SLOT_FIRE:
                    return ShHasTotem(ai, m, s, "totem of wrath") ? "totem of wrath" : "searing totem";
                case TOTEM_SLOT_WATER:
                    return c.restoHealStream ? "healing stream totem" : "mana spring totem";
                case TOTEM_SLOT_AIR:
                    return c.restoMelee
                        ? (ShHasTotem(ai, m, s, "grace of air totem") ? "grace of air totem" : "windfury totem")
                        : (ShHasTotem(ai, m, s, "wrath of air totem") ? "wrath of air totem" : "grace of air totem");
            }
            return nullptr;
        }
        return nullptr;
    }

    // 这一槽**要不要补**（四条判据，见节头注释）。
    bool ShTotemNeed(PlayerbotAI* ai, BotMem* m, Snapshot& s, int slot, uint32 wantId, uint32 now)
    {
        if (!wantId)
            return false;
        ShSyncTotemSlot(m, s, slot);
        if (slot == TOTEM_SLOT_WATER && wantId == SpellId(ai, s.bot, m, "poison cleansing totem", false)
            && m->totemEntry[slot] == wantId)
        {
            // The cleansing pulse is 20 yd in the current DBC, not the generic
            // 40 yd buff-totem range. Keep this tied to the real pulse effect.
            SpellEntry const* pulse = sSpellTemplate.LookupEntry<SpellEntry>(8168);
            SpellRadiusEntry const* radius = pulse ? sSpellRadiusStore.LookupEntry(pulse->EffectRadiusIndex[EFFECT_INDEX_0]) : nullptr;
            float const range = radius ? GetSpellRadius(radius) : 0.0f;
            if (range > 0.0f)
            {
                float const ox = m->totemPos[slot][0], oy = m->totemPos[slot][1], oz = m->totemPos[slot][2];
                float const nx = s.bot->GetPositionX(), ny = s.bot->GetPositionY(), nz = s.bot->GetPositionZ();
                if ((nx-ox)*(nx-ox)+(ny-oy)*(ny-oy)+(nz-oz)*(nz-oz) > range*range) return true;
                int oldCoverage = 0, newCoverage = 0;
                if (Group* group = s.bot->GetGroup())
                    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* member = ref->getSource();
                        if (!member || !member->IsAlive() || !member->IsInMap(s.bot) || !group->SameSubGroup(s.bot, member)) continue;
                        float const x = member->GetPositionX(), y = member->GetPositionY(), z = member->GetPositionZ();
                        int const weight = partypos::EncounterPoisoned(s.bot, member) ? 4 : 1;
                        if ((x-ox)*(x-ox)+(y-oy)*(y-oy)+(z-oz)*(z-oz) <= range*range) oldCoverage += weight;
                        if ((x-nx)*(x-nx)+(y-ny)*(y-ny)+(z-nz)*(z-nz) <= range*range) newCoverage += weight;
                    }
                if (newCoverage > oldCoverage && WorldTimer::getMSTimeDiff(m->totemCastAt[slot], now) >= 5000) return true;
            }
        }
        bool const elemental = wantId == SpellId(ai, s.bot, m, "earth elemental totem", false)
            || wantId == SpellId(ai, s.bot, m, "fire elemental totem", false)
            // [2026-11-17] 法力之潮是 5 分钟大 CD：放下后同样"活着就不重放"。
            || wantId == SpellId(ai, s.bot, m, "mana tide totem", false);
        if (elemental && m->totemEntry[slot] == wantId && m->totemExpireAt[slot] > now)
            return false;
        int const refreshMs = int(TP(m, "totem_refresh_ms", 3000.0));
        float const range = wantId == SpellId(ai, s.bot, m, "tremor totem", false)
            ? 30.0f : float(TP(m, "totem_range", 40.0));

        // ① 槽位没有登记过
        if (!m->totemEntry[slot])
            return true;
        // ④ 切了图腾组：想要的法术与记着的不一样（单体↔群体 / 元素↔增强 / 舞 优雅↔风怒）
        if (m->totemEntry[slot] != wantId)
            return true;
        // ② 快到期
        if (m->totemExpireAt[slot] && now + uint32(refreshMs > 0 ? refreshMs : 0) >= m->totemExpireAt[slot])
            return true;
        // ③ 队伍移动：离插下去的位置太远，光环照不到（重插比"等它过期"值）
        if (range > 0.0f
            && s.bot->GetDistance(m->totemPos[slot][0], m->totemPos[slot][1], m->totemPos[slot][2]) > range)
            return true;
        // 机会主义校对：**只有**槽位真的登记了（本核心通常为空）才拿它当真相；
        //   槽位为空时绝不据此重插 —— 那就是 §10.53 的坑。
        if (!s.bot->GetTotemGuid(TotemSlot(slot)).IsEmpty())
        {
            Totem* t = s.bot->GetTotem(TotemSlot(slot));
            if (!t || !t->IsAlive())
                return true;
        }
        return false;
    }

    // 补一个图腾（占 1 个 GCD）。**成功了才记账** —— 记账是唯一真相源。
    bool ShCastTotem(PlayerbotAI* ai, BotMem* m, Snapshot& s, int slot, char const* name, uint32 now)
    {
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        if (!id)
            return false;                       // 没学这个图腾：静默跳过，不占 GCD、不报错
        if (!TryCastSelf(ai, m, s, name))
            return false;
        m->totemCastAt[slot] = now;
        m->totemEntry[slot] = id;
        m->totemExpireAt[slot] = now + uint32(ShTotemDurationMs(id));
        m->totemPos[slot][0] = s.bot->GetPositionX();
        m->totemPos[slot][1] = s.bot->GetPositionY();
        m->totemPos[slot][2] = s.bot->GetPositionZ();
        ++m->shTotemCasts;
        if (slot == TOTEM_SLOT_FIRE && strcmp(name, "fire nova totem") == 0)
            m->shAoeNova = true;                // AOE 起手只放一次
        return true;
    }

    bool ShTickEncounterPoison(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 now)
    {
        if (!partypos::EncounterPoisonTotem(s.bot)) return false;
        uint32 const id = SpellId(ai, s.bot, m, "poison cleansing totem", false);
        if (!id || !ShTotemNeed(ai, m, s, TOTEM_SLOT_WATER, id, now)
            || !Ready(s.bot, id) || s.bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        bool const cast = ShCastTotem(ai, m, s, TOTEM_SLOT_WATER, "poison cleansing totem", now);
        if (cast) sLog.outError("[ENCOUNTER-POISON] bot=%s map=%u inst=%u spell=%u", s.bot->GetName(), s.bot->GetMapId(), s.bot->GetInstanceId(), id);
        return cast;
    }

    // 本小队（同一 sub-group）的近战人数，**含自己**。
    //   站长口径点的是"战/贼/增强/猫德/惩戒"，这里用核心自己的近战判定（PlayerbotAI::IsMelee，
    //   与引擎决定接近距离用的是同一份口径）近似，不另写一张职业表（会跟 IsMeleeSpec 漂移）。
    //   ⚠️ `IsMelee` 不是 static 成员（`IsTank`/`IsHeal` 才是），但实现里只读**参数**那个玩家
    //      （`player->GetPlayerbotAI()`），与 this 无关 ⇒ 借这只 bot 的 ai 当接收者即可；
    //      `inGroup=true` 才能走到"按策略判断"那一支（否则萨满会按职业表被当成远程）。
    int ShMeleeInParty(PlayerbotAI* ai, Player* bot)
    {
        if (!ai || !bot)
            return 0;
        int n = ai->IsMelee(bot, true) ? 1 : 0;
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || member == bot || !sServerFacade.IsAlive(member))
                    continue;
                if (group->SameSubGroup(bot, member) && ai->IsMelee(member, true))
                    ++n;
            }
        }
        return n;
    }

    // 图腾舞开不开：0=关 / 1=开 / -1(默认)=自动（本小队近战 ≥ twist_melee_min）
    bool ShTwistEnabled(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool enhance)
    {
        if (!enhance)
            return false;
        int const cfg = int(TP(m, "totem_twist_enable", -1.0));
        if (cfg == 0)
            return false;
        if (cfg == 1)
            return true;
        return ShMeleeInParty(ai, s.bot) >= int(TP(m, "twist_melee_min", 2.0));
    }

    // 图腾舞：空气槽 风怒 → 立刻换优雅 → twist_period_ms(10s) 后换回风怒。
    //   ⚠️ 每次换插都占一个 GCD（这是图腾舞的固有代价，不是 bug）；默认只在 ≥2 近战时开。
    bool ShTickTwist(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 now)
    {
        int const air = TOTEM_SLOT_AIR;
        uint32 const wfId = SpellId(ai, s.bot, m, "windfury totem", false);
        uint32 const goaId = SpellId(ai, s.bot, m, "grace of air totem", false);
        if (!wfId || !goaId)
            return false;

        int const switchMs = int(TP(m, "twist_switch_ms", 300.0));
        int const periodMs = int(TP(m, "twist_period_ms", 10000.0));

        if (m->twistPhase == 0)
        {
            bool cast = false;
            if (ShTotemNeed(ai, m, s, air, wfId, now))
                cast = ShCastTotem(ai, m, s, air, "windfury totem", now);
            // 风怒已经在（或刚插上）⇒ 进入"等切优雅"相位；**没真施法就返回 false**，
            //   别把这一手当成 Acted 白占一个 GCD。
            if (cast || !ShTotemNeed(ai, m, s, air, wfId, now))
            {
                m->twistPhase = 1;
                m->twistNextAt = now + uint32(switchMs > 0 ? switchMs : 0);
            }
            return cast;
        }
        if (m->twistPhase == 1)
        {
            if (now < m->twistNextAt)
                return false;
            if (!ShCastTotem(ai, m, s, air, "grace of air totem", now))
                return false;
            m->twistPhase = 2;
            m->twistNextAt = now + uint32(periodMs > 0 ? periodMs : 0);
            return true;
        }
        // 相位 2：优雅期到点 ⇒ 换回风怒，回到相位 1（等下一个 GCD 再切优雅）
        if (now < m->twistNextAt)
            return false;
        if (!ShCastTotem(ai, m, s, air, "windfury totem", now))
            return false;
        m->twistPhase = 1;
        m->twistNextAt = now + uint32(switchMs > 0 ? switchMs : 0);
        return true;
    }

    bool ShTickFearProtection(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 now)
    {
        ShUpdateTotemThreat(ai, m, s, now);
        if (!m->shFearFoe) return false;
        uint32 const id = SpellId(ai, s.bot, m, "tremor totem", false);
        bool const refreshForCast = m->shFearCasting && (!m->totemCastAt[TOTEM_SLOT_EARTH]
            || WorldTimer::getMSTimeDiff(m->totemCastAt[TOTEM_SLOT_EARTH], now) >= 1000);
        if ((!refreshForCast && !ShTotemNeed(ai, m, s, TOTEM_SLOT_EARTH, id, now))
            || !Ready(s.bot, id)) return false;
        if (s.bot->IsNonMeleeSpellCasted(false, false, true))
        {
            // Do not cancel a heal for routine maintenance. A hostile fear cast
            // may preempt an offensive cast so the protection lands before fear.
            Spell* cast = s.bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!cast) cast = s.bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            if (!m->shFearCasting || !cast || IsPositiveSpell(cast->m_spellInfo)) return false;
            s.bot->InterruptNonMeleeSpells(false);
        }
        return ShCastTotem(ai, m, s, TOTEM_SLOT_EARTH, "tremor totem", now);
    }

    bool ShTickGroundingProtection(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 now)
    {
        ShUpdateTotemThreat(ai, m, s, now);
        if (!m->shSpellFoe || s.bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        uint32 const id = SpellId(ai, s.bot, m, "grounding totem", false);
        if (!Ready(s.bot, id) || !ShTotemNeed(ai, m, s, TOTEM_SLOT_AIR, id, now)) return false;
        return ShCastTotem(ai, m, s, TOTEM_SLOT_AIR, "grounding totem", now);
    }

    // 一次 tick 最多补**一个**图腾（占一个 GCD）。顺序：大地 → 火焰 → 水 → 空气。
    bool ShTickTotems(PlayerbotAI* ai, BotMem* m, Snapshot& s, ShTotemCtx const& c, uint32 now)
    {
        ShUpdateTotemThreat(ai, m, s, now);
        bool const twist = c.enhance && c.twist && !m->shSpellFoe;
        if (!twist)
        {
            m->twistPhase = 0;
            m->twistNextAt = 0;
        }
        static int const kOrder[] = { TOTEM_SLOT_EARTH, TOTEM_SLOT_FIRE, TOTEM_SLOT_WATER, TOTEM_SLOT_AIR };
        for (int slot : kOrder)
        {
            // 图腾舞开着时空气槽交给 ShTickTwist（它要在 风怒↔优雅 之间来回换）
            if (twist && slot == TOTEM_SLOT_AIR)
                continue;
            char const* name = ShDesiredTotem(ai, m, s, c, slot);
            if (!name)
                continue;
            uint32 const id = SpellId(ai, s.bot, m, name, false);
            if (!ShTotemNeed(ai, m, s, slot, id, now))
                continue;
            if (ShCastTotem(ai, m, s, slot, name, now))
                return true;
            // 放不出（没蓝 / 正被控 / GCD 没转完）⇒ 本 tick 不再试下一槽，
            //   免得把这一手的时间全花在"失败的图腾施放"上
            return false;
        }
        if (twist)
            return ShTickTwist(ai, m, s, now);
        return false;
    }

    // 目标身上某个 debuff（任意 rank）的剩余毫秒；没有 = 0，永久 = 999999。
    int ShTargetDebuffRemain(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        if (!id || !s.target)
            return 0;
        uint32 const first = sSpellMgr.GetFirstSpellInChain(id);
        for (uint32 cur = first ? first : id; cur; cur = sSpellMgr.GetNextSpellInChain(cur))
        {
            if (!s.target->HasAura(cur))
                continue;
            SpellAuraHolder* holder = s.target->GetSpellAuraHolder(cur);
            if (!holder)
                continue;
            int const dur = holder->GetAuraDuration();
            return dur < 0 ? 999999 : dur;
        }
        return 0;
    }

    // 闪电盾的**层数**。站长口径写的是"用 AuraStacks 读自己身上的 lightning shield"，
    //   但本核心的 `AuraStacks()` 走 `Unit::GetAuraCount()` = **stack 数量**，而 TBC 闪电盾的
    //   层数是 **charge**（存在 `Aura::GetAuraCharges()` / m_procCharges）⇒ 只读 stack 永远是 1，
    //   `ls_stacks` 这辈子都不可能满足（实测：ls=1、es=0 整场不发）。所以两个都读，取大的：
    //     ① 先按站长口径取 AuraStacks（stack）；② 再翻这条链上每个 rank 的 aura 取 charge。
    int ShLightningShieldStacks(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        int const stacks = AuraStacks(ai, s.bot, m, "lightning shield", s.bot);
        uint32 const id = SpellId(ai, s.bot, m, "lightning shield", false);
        if (!id)
            return stacks;
        int charges = 0;
        uint32 const first = sSpellMgr.GetFirstSpellInChain(id);
        for (uint32 cur = first ? first : id; cur; cur = sSpellMgr.GetNextSpellInChain(cur))
        {
            if (!s.bot->HasAura(cur))
                continue;
            SpellAuraHolder* holder = s.bot->GetSpellAuraHolder(cur);
            if (!holder)
                continue;
            // charge 记在 **holder** 上（SpellAuraHolder::GetAuraCharges → m_procCharges），
            //   不是记在单个 Aura 上 —— 闪电盾掉一层就是这里 -1。
            charges = std::max(charges, int(holder->GetAuraCharges()));
        }
        return std::max(stacks, charges);
    }

    // 风怒武器 3 秒 ICD：**只做日志**（不做微延迟对齐，进阶先不做）。
    //   本核心不暴露 proc 法术的剩余冷却，只能观测 `Windfury Attack`(25504) 从"就绪"跳到
    //   "冷却中"的边沿 ⇒ wfIcd 是**两次触发之间的观测间隔**（≥3000 说明 ICD 生效）；
    //   观测不到（没附风怒武器 / 核心不给这条法术挂冷却）就是 -1，日志如实反映，不编造。
    void ShNoteWindfury(BotMem* m, Player* bot, uint32 now)
    {
        if (!bot)
            return;
        bool const ready = bot->IsSpellReady(25504);
        if (!ready && m->wfReadyPrev)
        {
            if (m->wfLastProcAt)
                m->wfIcdMs = int(int64(now) - int64(m->wfLastProcAt));
            m->wfLastProcAt = int(now);
            ++m->wfProcs;
        }
        m->wfReadyPrev = ready;
    }

    // [DPSFSM-SH] <bot> spec=<ele|enh> state= totems=<已登记槽数> mana=<%> cl=<0/1> twist=<0/1>
    //   每 10 秒一条（WorldTimer 节流）。增强额外带 wfIcd=（风怒触发间隔观测值，-1 = 观测不到）。
    void ShLogTick(BotMem* m, Snapshot& s, bool elemental, bool twist)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (m->lastShLog && WorldTimer::getMSTimeDiff(m->lastShLog, safeNow) < 10000)
            return;
        m->lastShLog = safeNow;

        int registered = 0;
        for (int i = 0; i < MAX_TOTEM_SLOT; ++i)
            if (m->totemEntry[i] && (!m->totemExpireAt[i] || m->totemExpireAt[i] > safeNow))
                ++registered;

        if (elemental)
            sLog.outError("[DPSFSM-SH] %s spec=ele state=%s totems=%d mana=%.0f cl=%d twist=0",
                s.bot ? s.bot->GetName() : "-", StateName(m->state), registered, s.power,
                m->shClOk ? 1 : 0);
        else
            sLog.outError("[DPSFSM-SH] %s spec=enh state=%s totems=%d mana=%.0f cl=0 twist=%d wfIcd=%d",
                s.bot ? s.bot->GetName() : "-", StateName(m->state), registered, s.power,
                twist ? 1 : 0, m->wfIcdMs);

        // `sh_diag=1`：每 10 秒多一条，专门回答验收的两个问题 ——
        //   ① 图腾到底有没有在补（每槽 entry / 剩余秒，以及**槽位登记**的真相）；
        //   ② 闪电盾层数读不读得到（earth shock 的 ls_stacks 判据靠它）。
        if (TP(m, "sh_diag", 0.0) < 1.0)
            return;
        if (m->lastShDiag && WorldTimer::getMSTimeDiff(m->lastShDiag, safeNow) < 10000)
            return;
        m->lastShDiag = safeNow;
        int slotGuid = 0;
        for (int i = 0; i < MAX_TOTEM_SLOT; ++i)
            if (s.bot && !s.bot->GetTotemGuid(TotemSlot(i)).IsEmpty())
                ++slotGuid;
        sLog.outError("[DPSFSM-SH-DIAG] %s slotguid=%d/%d casts=%u earth=%u/%d fire=%u/%d water=%u/%d air=%u/%d ls=%d es=%u tw=%d/%u",
            s.bot ? s.bot->GetName() : "-", slotGuid, int(MAX_TOTEM_SLOT), m->shTotemCasts,
            m->totemEntry[TOTEM_SLOT_EARTH], int(m->totemExpireAt[TOTEM_SLOT_EARTH] > safeNow
                ? (m->totemExpireAt[TOTEM_SLOT_EARTH] - safeNow) / 1000 : 0),
            m->totemEntry[TOTEM_SLOT_FIRE], int(m->totemExpireAt[TOTEM_SLOT_FIRE] > safeNow
                ? (m->totemExpireAt[TOTEM_SLOT_FIRE] - safeNow) / 1000 : 0),
            m->totemEntry[TOTEM_SLOT_WATER], int(m->totemExpireAt[TOTEM_SLOT_WATER] > safeNow
                ? (m->totemExpireAt[TOTEM_SLOT_WATER] - safeNow) / 1000 : 0),
            m->totemEntry[TOTEM_SLOT_AIR], int(m->totemExpireAt[TOTEM_SLOT_AIR] > safeNow
                ? (m->totemExpireAt[TOTEM_SLOT_AIR] - safeNow) / 1000 : 0),
            m->shLightningShield, m->shEarthShocks, m->twistPhase, m->wfProcs);
        // [2026-11-01 实测] 护盾归属的验收：`lsown=<真补上去的闪电盾>/<占住闸门的 tick>`。
        //   方案 A 生效时它应该"补得少（1~3 次）、闸门占得多"，而 `top=` 里 33736 归零。
        sLog.outError("[DPSFSM-SH-LS] %s lsown=%u/%u lsrecast_ms=%d",
            s.bot ? s.bot->GetName() : "-", m->shLsCasts, m->shLsGated,
            int(TP(m, "ls_recast_ms", 5000.0)));
    }

    // [2026-11-01 站长口径] A. **图腾属于准备阶段**：脱战（准备窗口 / 开打前）就把四槽插满。
    //   战斗里只按 `ShTotemNeed()` 的四条判据补（到期 / 走远 / 换图腾组），不重铺。
    //   与战斗循环**共用同一份记账**（totemCastAt/totemEntry/totemExpireAt/totemPos + ShTotemNeed），
    //   这里只补一个"脱战上下文"：没有群架口径 ⇒ 一律按单体图腾组（inAoe=false）。
    //   三系口径仍然是 `ShDesiredTotem()` 那一张表：
    //     元素 = 石肤 / 愤怒(没有则灼热) / 法力之泉 / 空气之怒；增强 = 大地之力 / 灼热(群=熔岩) /
    //     法力之泉 / 风怒；恢复（治疗侧）走 HealTickTotems，同一份子系统。
    bool ShTickTotemsPrep(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool* pending = nullptr)
    {
        if (m->spec != Spec::Elemental && m->spec != Spec::Enhancement && m->spec != Spec::Restoration)
            return false;
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        ShTotemCtx c;
        c.elemental = (m->spec == Spec::Elemental);
        c.enhance   = (m->spec == Spec::Enhancement);
        c.resto     = (m->spec == Spec::Restoration);
        c.restoMelee = c.resto && ShMeleeInParty(ai, s.bot) >= int(TP(m, "totem_melee_min", 2.0));
        c.restoHealStream = c.resto && TP(m, "totem_water_healing", 0.0) >= 1.0;
        c.preparing = true;
        c.inAoe     = false;
        // Twisting is a combat rotation, not a preparation completion condition.
        c.twist     = false;
        if (pending)
        {
            for (int slot = 0; slot < MAX_TOTEM_SLOT; ++slot)
            {
                char const* name = ShDesiredTotem(ai, m, s, c, slot);
                uint32 const id = name ? SpellId(ai, s.bot, m, name, false) : 0;
                if (id && ShTotemNeed(ai, m, s, slot, id, safeNow))
                    *pending = true;
            }
        }
        if (!ShTickTotems(ai, m, s, c, safeNow))
            return false;
        // [2026-11-01 站长口径] 验收要能**数清**"开打前插了几个"：每成功一次打一条
        //   `[DPSFSM-SH-PREP]`（只在脱战跑 Prep 时出现，量很小）。有了它，
        //   `prep_seconds=4` 与 `=0` 两臂的区别就是"正式计时前有几条 PREP 行"。
        ++m->shPrepCasts;
        int registered = 0;
        for (int i = 0; i < MAX_TOTEM_SLOT; ++i)
            if (m->totemEntry[i] && (!m->totemExpireAt[i] || m->totemExpireAt[i] > safeNow))
                ++registered;
        sLog.outError("[DPSFSM-SH-PREP] %s 脱战补图腾 #%u totems=%d/%d mana=%.0f",
            s.bot ? s.bot->GetName() : "-", m->shPrepCasts, registered, int(MAX_TOTEM_SLOT), s.power);
        // [DPSFSM-SH] 每 10 秒一条：准备阶段也能看到 `totems=<已登记槽数>` 爬满
        ShLogTick(m, s, c.elemental, c.twist);
        return true;
    }

    ai::dpsfsm::TickResult TickShamanFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        bool const elemental = (m->spec == Spec::Elemental);
        bool const enhance   = (m->spec == Spec::Enhancement);
        // [2026-11-01 实测] **护盾归状态机**的归属开关（A/B 用）：
        //   `sh_ls_own=1`（默认）= 方案 A：元素萨只认闪电盾，FSM 最高优先补，并且用
        //   "占住施法闸门"把引擎自己补 `water shield`(33736) 的路堵死；
        //   `sh_ls_own=0` = **改前行为**（只在 Prep 里按 `ls_recast_ms` 补，闸门不管），
        //   对照臂用它跑，一行代码不用回滚。
        bool const lsOwn = elemental && TP(m, "sh_ls_own", 1.0) >= 1.0;
        // 恢复（Restoration）不做 DPS：不接管，交回引擎
        if (!elemental && !enhance)
            return TickResult::Decline;
        if (!s.target)
            return TickResult::Decline;
        // 读条/引导中（闪电箭 2 秒 / 闪电链 1.5 秒）：一个技能都不插，否则把这一发顶掉
        if (s.casting)
            return TickResult::Acted;

        Player* bot = s.bot;
        if (s.target != bot)
            ai::dpsfsm::FaceForCombat(bot, s.target);   // Acted/Hold 时引擎整 tick 不跑，朝向得自己转

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;

        // 换目标 = 换一场战斗：Aoe 起手（火元素新星只放一次）与交战计时从头来
        ObjectGuid const targetGuid = s.target->GetObjectGuid();
        if (targetGuid != m->shTarget)
        {
            m->shTarget = targetGuid;
            m->shEngagedAt = safeNow;
            m->shAoeNova = false;
            m->shEarthShocks = 0;
        }
        if (!m->shEngagedAt)
            m->shEngagedAt = safeNow;

        ShTotemCtx c;
        c.elemental = elemental;
        c.enhance = enhance;
        c.inAoe = (AoeCount10(s, m) >= int(TP(m, "aoe_pack", 3.0)));
        c.twist = ShTwistEnabled(ai, m, s, enhance);
        m->shClOk = elemental && (s.power >= float(TP(m, "cl_mana_min", 60.0)));

        // ------------------------------------------------------------------
        // ① 图腾优先（占一个 GCD）：空槽 / 快到期 / 换组 / 队伍走远
        // ------------------------------------------------------------------
        TickResult result = TickResult::Decline;
        if (ShTickTotems(ai, m, s, c, safeNow))
            result = TickResult::Acted;

        // ------------------------------------------------------------------
        // ② 状态转移（阈值全部走 TP()）
        // ------------------------------------------------------------------
        State st = State::Maintain;
        if (elemental)
        {
            // 闪电盾：earth shock 的层数来源，也是减伤；没了就是 Prep（开局/被驱散后）。
            //   注意顺序：先判"够不着 / 蓝低"，最后才判盾 —— 否则蓝不够放盾时会卡在 Prep 里不出手。
            m->shLightningShield = ShLightningShieldStacks(ai, m, s);
            if (RangedDistance(s) > partypos::RangedRotationRange(s.bot, float(TP(m, "range_cast", 25.0))))
                st = State::Approach;
            else if (s.power < float(TP(m, "recover_power", 10.0)))
                st = State::Recover;
            else if (m->shLightningShield == 0)
                st = State::Prep;
            else if (c.inAoe)
                st = State::Aoe;
            else
            {
                // 元素爆发 = 元素掌握 + 饰品，**早用早 CD**（不是攒到最后）；
                //   `burst_delay`（默认 0 秒）留给坦克拉仇恨；目标 < burst_hp 也进 Burst。
                uint32 const emId = SpellId(ai, bot, m, "elemental mastery", false);
                bool const emReady = emId && Ready(bot, emId);
                double const elapsed = double(WorldTimer::getMSTimeDiff(m->shEngagedAt, safeNow)) / 1000.0;
                bool const burstDoor = emReady && elapsed >= TP(m, "burst_delay", 0.0);
                st = (s.targetHp <= BurstHp(m) || burstDoor) ? State::Burst : State::Maintain;
            }
        }
        else
        {
            if (!bot->CanReachWithMeleeAttack(s.target))
                st = State::Approach;
            else if (s.power < float(TP(m, "recover_power", 20.0)))
                st = State::Recover;
            else if (c.inAoe)
                st = State::Aoe;
            else
                st = State::Maintain;
        }

        LogTransition(ai, m, s, st);

        // ------------------------------------------------------------------
        // ③ 各状态动作（一 tick 一个 GCD，放成就返回 Acted）
        // ------------------------------------------------------------------
        // ------------------------------------------------------------------
        // ③-0 [2026-11-01 实测] **护盾归状态机**（方案 A，`sh_ls_own=1` 默认）
        //
        //   病根（上一轮实测暴露）：状态机返 `Decline` 的那一 tick，引擎照跑它自己的萨满
        //   buff —— 实测插 `water shield`(33736)，把我们的 `lightning shield`(25472) 顶掉；
        //   下一 tick 状态机又补闪电盾 ⇒ **两个盾互顶**，元素萨长时间卡在 Prep、
        //   假人 150 秒 dps 区间垮到 270~1006（同一份二进制、同一份装备）。
        //   `ls_recast_ms`(5s) 只能把互顶的**代价**封顶，堵不住引擎那一手。
        //
        //   为什么改"占住闸门"而不是"给闪电盾加更长的退避"：
        //   引擎那条路只在**状态机没出手**（`Decline` ⇒ `fsmHandled=false`）时才开，
        //   而"没出手"的 tick 恰恰是 GCD 正锁着、谁都放不出的那一拍。所以这里
        //   **放不出也返回 Acted**：`fsmHandled=true` 让引擎这一 tick 的施法闸合上
        //   （`PlayerbotAI::UpdateAIInternal` 的 `m_fsmCastLock = fsmOwnsBot && (inCombat||victim)`），
        //   而 `castThisTick=false` ⇒ `DidCastThisTick` 仍是 false ⇒ **走位/追击照旧归引擎**，
        //   不会被"Hold"那种整 tick 停摆拖住。与治疗派发那次"Decline 也报接管"是同一个思路，
        //   区别是这里还要求"护盾真的没了"，不是把整张专精图都钉死。
        //
        //   只在 `st != Recover` 时接管：低蓝时正在喝水/等蓝，抢这一手会打断回蓝，
        //   而这两个盾都费蓝，互顶本身也不是这一拍的主要矛盾。
        // ------------------------------------------------------------------
        if (lsOwn && m->shLightningShield <= 0 && st != State::Recover)
        {
            if (TryCastSelf(ai, m, s, "lightning shield"))
            {
                m->lsCastAt = safeNow;
                ++m->shLsCasts;
                result = TickResult::Acted;
            }
            else if (GcdLocked(s))
            {
                // 盾没了、GCD 正转（刚放完图腾/输出）：**占住闸门**，引擎这一拍别想补水盾。
                ++m->shLsGated;
                result = TickResult::Acted;
            }
            // 其余情况（没学会 / 没蓝 / GCD 已空却仍放不出）**不占闸门**：
            //   硬钉在这里会变成"整轮 0 施法"的老坑，还不如把这一手还给引擎。
        }
        else if (result == TickResult::Decline && st == State::Prep && !lsOwn)
        {
            // 改前行为（`sh_ls_own=0` 的 A/B 对照臂，逐字保留）：
            //   元素开场：闪电盾（earth shock 靠它叠层，也是减伤）。
            //   ⚠️ 被顶掉时**别紧着补**：本核心的引擎在"状态机 Decline 的 tick"仍会跑它自己的
            //   萨满 buff（实测插 Water Shield 33736），两个盾互顶 ⇒ 45 秒里闪电盾放 7 次、
            //   水盾放 7 次，元素萨 dps 从 900 掉到 450。这里 `ls_recast_ms`(5 秒) 内补过就等一轮，
            //   把互顶的代价封顶；根治见上面 ③-0 的"护盾归状态机"。
            uint32 const lsGap = uint32(std::max(0, int(TP(m, "ls_recast_ms", 5000.0))));
            if (elemental
                && (!m->lsCastAt || WorldTimer::getMSTimeDiff(m->lsCastAt, safeNow) >= lsGap)
                && TryCastSelf(ai, m, s, "lightning shield"))
            {
                m->lsCastAt = safeNow;
                result = TickResult::Acted;
            }
        }

        // ---------------- 元素萨（蓝色驱动） ----------------
        if (result == TickResult::Decline && elemental)
        {
            if (st == State::Maintain || st == State::Burst)
            {
                if (s.moving)
                {
                    // 移动中读条会被打断 ⇒ 只有瞬发烈焰震击能放；其余交回引擎走位
                    if (AuraStacks(ai, bot, m, "flame shock", s.target) == 0
                        && CastFirst(ai, m, s, { "flame shock" }))
                        result = TickResult::Acted;
                }
                else if (st == State::Burst && UseTrinket(ai, m, s))
                {
                    result = TickResult::Acted;      // 爆发窗口：先开饰品
                }
                else if (st == State::Burst && TryCastSelf(ai, m, s, "elemental mastery"))
                {
                    // 元素掌握**绑给下一发闪电链/闪电箭**，不空交（这一手只交掌握，下一手交技能）
                    result = TickResult::Acted;
                }
                else
                {
                    // 震击**不是常规填充**：只有闪电盾叠到 ls_stacks 才把它震出去换伤害
                    //   ⚠️ TBC 闪电盾是 3 层（charge），默认 ls_stacks=7 达不到 ⇒ 这条默认不触发；
                    //     把 ls_stacks 调到 3 就是"每满盾震一次"。层数的读法见 ShLightningShieldStacks()。
                    int const lsStacks = ShLightningShieldStacks(ai, m, s);
                    m->shLightningShield = lsStacks;
                    if (lsStacks >= int(TP(m, "ls_stacks", 7.0))
                        && CastFirst(ai, m, s, { "earth shock" }))
                    {
                        ++m->shEarthShocks;
                        result = TickResult::Acted;
                    }
                    // 蓝够 ⇒ 闪电链优先（1.5 秒读条，DPS 更高）；蓝吃紧 ⇒ 无脑闪电箭
                    else if (m->shClOk
                        && (CastFirst(ai, m, s, { "chain lightning" })
                            || CastFirst(ai, m, s, { "lightning bolt" })))
                        result = TickResult::Acted;
                    else if (!m->shClOk && CastFirst(ai, m, s, { "lightning bolt" }))
                        result = TickResult::Acted;
                }
            }
            else if (st == State::Aoe)
            {
                // 站长口径：fire nova totem → chain lightning → magma totem → lightning bolt
                //   （两个图腾已由图腾子系统按"火焰槽 = 火元素新星一次 → 熔岩"的顺序补完）
                if (!s.moving && CastFirst(ai, m, s, { "chain lightning" }))
                    result = TickResult::Acted;
                else if (!s.moving && m->shClOk && CastFirst(ai, m, s, { "lightning bolt" }))
                    result = TickResult::Acted;
            }
            else if (st == State::Recover)
            {
                // 蓝低：先喝药；还能放就继续闪电箭（空 GCD 比低效填充更亏），最后才交回引擎
                if (UseManaPotion(m, s))
                    result = TickResult::Acted;
                else if (!s.moving && CastFirst(ai, m, s, { "lightning bolt" }))
                    result = TickResult::Acted;
            }
        }

        // ---------------- 增强萨 ----------------
        if (result == TickResult::Decline && enhance
            && (st == State::Maintain || st == State::Aoe || st == State::Burst))
        {
            // ① 空蓝 ⇒ 萨满之怒（这是**回蓝手段**，不是"减伤窗口"；不吃 GCD）
            if (s.power < float(TP(m, "rage_power", 20.0)) && TryCastSelf(ai, m, s, "shamanistic rage"))
                result = TickResult::Acted;
            // ② 风暴打击卡 CD
            else if (CastFirst(ai, m, s, { "stormstrike" }))
                result = TickResult::Acted;
            else
            {
                // ③ 震击（共享 6 秒冷却）
                //   站长口径的字面顺序是"目标有风暴打击 debuff ⇒ 地震，否则烈焰震击维持 DoT"。
                //   但风暴打击 debuff 12 秒 > 风暴打击 10 秒 CD ⇒ 它几乎**永远**是 up，
                //   字面照做烈焰震击会一发都不放 ⇒ 把"维持 DoT"的判断抬到前面：
                //   DoT 缺 / 快到期 ⇒ 烈焰震击；否则按字面走地震（两者不冲突）。
                int const fsRemain = ShTargetDebuffRemain(ai, m, s, "flame shock");
                bool const fsNeed = (fsRemain < int(TP(m, "fs_refresh_ms", 2000.0)));
                bool const ssUp = AuraStacks(ai, bot, m, "stormstrike", s.target) > 0;
                if (fsNeed && CastFirst(ai, m, s, { "flame shock" }))
                    result = TickResult::Acted;
                else if (ssUp && CastFirst(ai, m, s, { "earth shock" }))
                    result = TickResult::Acted;
                else if (!ssUp)
                    // [2026-11-01 站长口径] 登记为有意等（震击共享 6 秒 CD、两条都用不上）：
                    //   这一手放别的会把下一次震击预算打乱，等 CD 比硬放值。
                    result = HoldWait(m, "shock-cd-wait");
            }
        }

        // ------------------------------------------------------------------
        // ③-1 [2026-11-01 实测·第一轮 A/B 的反证] **元素萨"交回引擎"的 tick 也要占住闸门**
        //
        //   第一版只堵"盾没了"的那几拍的闸门（见 ③-0），实测 150 秒里
        //   `25472`(闪电盾) 16 次 / `33736`(水盾) **仍然是 16 次** —— 互顶一次没少。
        //   根因不是"补盾的时机"，而是**引擎那条补水盾的路开在别的 tick 上**：
        //   引擎的判据是"我身上没有 water shield"（跟我们有没有闪电盾无关），而它只在
        //   `Decline` 的 tick 里有施法权。元素萨在战斗里 Declined 的 tick 很多（GCD 刚转、
        //   读条中、震击 CD、走位），于是它每 ~9 秒就把水盾顶上来一次，我们下一 tick 再补闪电盾。
        //   ⇒ 只在"盾没了"才占闸门等于没堵：那时水盾**已经**顶完了。
        //
        //   所以这里把口径补全：**元素萨在"已经开打"时不再 Decline**，一律返回
        //   `Acted` 但**不施法**（`castThisTick=false`）⇒ `fsmHandled=true` ⇒ 引擎这一拍
        //   的施法闸合上（`m_fsmCastLock`），而 `DidCastThisTick=false` 让 `DoNextAction`
        //   照常跑 —— **走位/追击/平砍一个字节不变**（这是它与 `Hold` 的关键区别：
        //   Hold 会把 `holdThisTick` 打开、整 tick 挡死引擎）。
        //   生产环境无感：`m_fsmCastLock` 还要求 `SkipEngine()`（假人/治疗场景登记），
        //   副本里恒假 ⇒ 闸门永远不合，行为与改造前一致。
        //
        //   `sh_ls_own=0` 的对照臂整段跳过，行为**逐字**回到改前。
        // ------------------------------------------------------------------
        if (result == TickResult::Decline && lsOwn && (bot->IsInCombat() || bot->GetVictim()))
        {
            ++m->shLsGated;
            result = TickResult::Acted;
        }

        // ------------------------------------------------------------------
        // ④ 收尾：日志（10 秒一条）+ 风怒 ICD 观测（只记日志）
        // ------------------------------------------------------------------
        if (enhance)
            ShNoteWindfury(m, bot, safeNow);
        ShLogTick(m, s, elemental, c.twist);
        return result;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] 牧师 · 暗影（Shadow）—— mode=5 的第九张职业图
    //   （口径来源：dev/DESIGN_dps_fsm_graphs.md §6.9 + §10.7，站长 2026-11-01 定稿）
    //
    //   **这张图与前面八张有本质区别：暗牧不是优先级表，是 GCD 时间轮。**
    //   legacy 的 `TickPriest`（mode=0/1/2/3/4 的暗牧路径）一个字节都不动：
    //   这里只在 `mode=5` 且 `Spec::Shadow` 时接管（见 `Tick()` 的派发）。
    //
    //   为什么必须按拍排：心爆 6 秒 CD 正好 4 个 GCD（GCD 1.5s），触/痛是十几秒量级，
    //   三者的"到期拍"会周期性相撞。优先级表只能看"这一拍挑一个"，看不见"下一拍撞车"
    //   ⇒ 实测表现就是周期性丢心爆、或者两个 DoT 在同一拍一起到期（一次挤掉两个 GCD）。
    //
    //   时间轮本体（**一拍 = 一个 GCD**）：
    //     · 拍钟：`BotMem::spBeat` / `spBeatAt`（下一拍开始的毫秒时刻）。挂钟过一拍 +1；
    //       引导技（精神鞭笞 3 秒）额外再吃一拍（`spBeatAt += gcd`）。
    //       停过太久（> 4 拍，例如换场景/假人重开）**不补拍**、直接对齐到现在。
    //     · 三个时间点，全部换算成"还有几拍"（见 ShadowWheel）：
    //         swp —— 目标身上**痛**的剩余毫秒：**严格等到到期之后**才续，不提前覆盖；
    //         vt  —— 目标身上**触**的剩余毫秒 **减去一个读条**（实际 1.5s，按急速算）：
    //                提前一个 GCD 起手，让新触正好落在旧触到期的瞬间；
    //         mb  —— 心爆"记账"的剩余（CD 取自模板 categoryRecoveryTime 经 SPELLMOD_COOLDOWN 修正）。
    //     · **两拍前视**：把三个"还有几拍"摊在 [0, 2] 窗口里，若两件事落在**同一拍**
    //       ⇒ 低优先者**延后一拍**，并打 `[DPSFSM-WHEEL] <bot> defer=<swp|vt> reason=collision`。
    //       优先级：**心爆 > 触 > 痛**（心爆是 4 拍一次的锚点；触有读条前置、拖一发就断 1.5 秒；
    //       痛是瞬发，晚一拍只少一跳 —— "宁可少一跳也不撞车"正是站长口径）。
    //     · 拍里没排到东西 ⇒ 填充：先 **灭**（带反伤守卫），再 **精神鞭笞**（引导 3s，占 2 拍）。
    //     · 仇恨到 Throttle/Wait ⇒ **渐隐（fade）**占这一拍：暗牧是仇恨大户，用一个空 GCD
    //       换后面能多打的 GCD，比硬打一下更值（`fade_throttle=1` 可关）。
    //     · 多目标：上限 `multidot_max`(5)、**优先血量最多的**；铺不铺看"每 GCD 收益"
    //       （见 ShadowMultiDot 的判据与它记录的取舍）。
    // ==========================================================================

    // 一拍里"该发生什么"的判定结果（纯数据：不碰世界、不改状态）。
    struct ShadowWheel
    {
        int  gcdMs = 1500;          // 一拍多长（TP: gcd_ms）
        int  vtCastMs = 1500;       // 触的**实际**读条（按当前急速算）
        int  swpRemain = 0;         // 目标身上"痛"的剩余毫秒（0 = 没挂/已到期）
        int  vtRemain = 0;          // 目标身上"触"的剩余毫秒
        int  mbRemain = 0;          // 心爆还差多少毫秒可用（我方记账）
        int  swpBeats = 0;          // 距"痛到期"还有几拍
        int  vtBeats = 0;           // 距"该起手触"还有几拍
        int  mbBeats = 0;           // 距心爆可用还有几拍
        bool swpDue = false;        // 本拍该续痛
        bool vtDue = false;         // 本拍该起手触
        bool mbDue = false;         // 本拍该打心爆
        bool deferSwp = false;      // 前视判定：本拍让给别的动作（撞车）
        bool deferVt = false;
    };

    // 拍钟推进。`spBeatAt` = "下一拍开始的毫秒时刻"。
    //   注：`WorldTimer::getMSTimeDiff` 是 uint32，异常跳变（回绕/时钟源切换）时按"对齐"处理，
    //   绝不让 `spBeat` 一次跳几十拍 —— 那样前视窗口就失去意义了。
    void ShadowAdvanceBeat(BotMem* m, uint32 safeNow, int gcdMs)
    {
        if (!m->spBeatAt || gcdMs <= 0)
        {
            m->spBeatAt = safeNow;
            m->spBeat = 0;
            return;
        }
        int32 const elapsed = int32(WorldTimer::getMSTimeDiff(m->spBeatAt, safeNow));
        if (elapsed < 0 || elapsed > gcdMs * 4)
        {
            m->spBeatAt = safeNow;      // 停过/换场景：对齐，**不补拍**
            return;
        }
        while (int32(WorldTimer::getMSTimeDiff(m->spBeatAt, safeNow)) >= gcdMs)
        {
            m->spBeatAt += uint32(gcdMs);
            ++m->spBeat;
        }
    }

    // 心爆的真实 CD（毫秒）：模板 `CategoryRecoveryTime` 经 `SPELLMOD_COOLDOWN`（强化心爆）修正，
    //   与核心 `Player::AddCooldown` 走的是同一条判据（见 Player.cpp → AddCooldown 的
    //   "blizzlike code for choosing which is recTime > categoryRecTime"）。
    //   `mb_cd_ms` > 0 时直接用它（调参/对照用）；读不到模板才退回 6000。
    int ShadowMindBlastCdMs(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        double const forced = TP(m, "mb_cd_ms", 0.0);
        if (forced > 0.0)
            return int(forced);
        uint32 const id = SpellId(ai, s.bot, m, "mind blast", false);
        SpellEntry const* e = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
        if (!e)
            return 6000;
        int32 cd = 6000;
        if (e->CategoryRecoveryTime)
        {
            cd = int32(e->CategoryRecoveryTime);
            if (s.bot)
                s.bot->ApplySpellMod(id, SPELLMOD_COOLDOWN, cd, false);
        }
        if (cd < 1000 || cd > 60000)
            cd = 6000;
        return int(cd);
    }

    // 把三个时间点摊成"还有几拍"，再做两拍前视（结果只写进 ShadowWheel，不改 BotMem 的决策状态）。
    void ShadowPlanBeat(PlayerbotAI* ai, BotMem* m, Snapshot& s, ShadowWheel& w)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;

        w.gcdMs = int(TP(m, "gcd_ms", 1500.0));
        if (w.gcdMs < 500)
            w.gcdMs = 500;

        w.vtCastMs = CastMsWithMod(ai, m, s, "vampiric touch", w.gcdMs);
        if (w.vtCastMs <= 0)
            w.vtCastMs = w.gcdMs;

        ShadowAdvanceBeat(m, safeNow, w.gcdMs);

        uint32 const swpId = SpellId(ai, s.bot, m, "shadow word: pain", false);
        uint32 const vtId = SpellId(ai, s.bot, m, "vampiric touch", false);
        uint32 const mbId = SpellId(ai, s.bot, m, "mind blast", false);

        // ① 两个 DoT：读**目标身上**的实测剩余（任意 rank，见 TargetAuraRemain）
        w.swpRemain = swpId ? TargetAuraRemain(ai, s.bot, m, "shadow word: pain", s.target) : 0;
        w.vtRemain = vtId ? TargetAuraRemain(ai, s.bot, m, "vampiric touch", s.target) : 0;

        // ② 心爆：我方记账。记账说"该好了"但核心说不行（真实 CD 更长 / 天赋没点）⇒
        //    至少再等一拍，避免每 tick 都白试一次。
        w.mbRemain = 0;
        if (m->spMbReadyAt)
        {
            int32 const d = int32(m->spMbReadyAt) - int32(safeNow);
            w.mbRemain = d > 0 ? d : 0;
        }
        bool const mbReady = mbId && Ready(s.bot, mbId);
        if (mbId && w.mbRemain <= 0 && !mbReady)
        {
            m->spMbReadyAt = safeNow + uint32(w.gcdMs);
            w.mbRemain = w.gcdMs;
        }

        auto beatsTo = [&w](int remainMs) -> int
        {
            if (remainMs <= 0)
                return 0;
            return (remainMs + w.gcdMs - 1) / w.gcdMs;
        };

        // 触的起手拍 = 到期 − 读条 − (dot_lead_gcd − 1) 个 GCD。
        //   `dot_lead_gcd=1`（默认）就是"把读条本身当成唯一的提前量"：正好落在旧触到期的瞬间。
        int const leadGcd = int(TP(m, "dot_lead_gcd", 1.0));
        int const vtLeadMs = w.vtCastMs + (leadGcd > 1 ? (leadGcd - 1) * w.gcdMs : 0);

        w.swpBeats = beatsTo(w.swpRemain);
        w.vtBeats = beatsTo(w.vtRemain - vtLeadMs);
        w.mbBeats = beatsTo(w.mbRemain);

        w.swpDue = (swpId != 0) && (w.swpRemain <= 0);      // 严格等到期之后
        w.vtDue = (vtId != 0) && (w.vtRemain <= vtLeadMs);  // 提前一个读条起手
        w.mbDue = (mbId != 0) && (w.mbRemain <= 0) && mbReady;

        // ③ **两拍前视**：只修 [0, 2] 窗口里的"同一拍撞车"。
        //    优先级 心爆 > 触 > 痛 —— 低优先者延后一拍（下一拍立刻补，只少一跳）。
        int const mbBeat = w.mbDue ? 0 : w.mbBeats;
        int const vtBeat = w.vtDue ? 0 : w.vtBeats;
        int const swpBeat = w.swpDue ? 0 : w.swpBeats;
        bool const mbFirst = TP(m, "mb_first", 1.0) >= 1.0;
        int const look = 2;

        auto sameBeat = [look](int a, int b)
        {
            return a <= look && b <= look && a == b;
        };

        // 心爆的那一拍不能被 DoT 占掉（站长口径："不许卡在心爆的拍上"）
        if (mbFirst && mbId && sameBeat(mbBeat, swpBeat))
            w.deferSwp = true;
        if (mbFirst && mbId && sameBeat(mbBeat, vtBeat))
            w.deferVt = true;
        // 两个 DoT 自己撞车：触先（有读条前置，拖一发就断档），痛让一拍（瞬发，晚一拍只少一跳）
        if (sameBeat(vtBeat, swpBeat))
            w.deferSwp = true;
    }

    // 目标身上"暗牧这一套"DoT 已挂几个（只给 `[DPSFSM-PRIEST]` 的 dots= 用，不参与决策）。
    int ShadowDotCount(PlayerbotAI* ai, Player* bot, BotMem* m, Unit* u)
    {
        if (!u)
            return 0;
        static char const* kDots[] = { "shadow word: pain", "vampiric touch", "devouring plague" };
        int n = 0;
        for (char const* d : kDots)
            if (SpellId(ai, bot, m, d, false) && AuraStacks(ai, bot, m, d, u) > 0)
                ++n;
        return n;
    }

    // 一个 DoT 在目标身上"还能跳几下"：有 aura 用**实测剩余 / 实测跳间隔**，
    //   没 aura 按"满时长 / TP(dot_tick_ms)"（默认 3000ms 一跳，读不到就按这个）。
    int ShadowDotTicksLeft(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name, Unit* u)
    {
        int const fallbackTick = int(TP(m, "dot_tick_ms", 3000.0));
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        int period = fallbackTick ? fallbackTick : 3000;
        if (id && u)
        {
            uint32 const first = sSpellMgr.GetFirstSpellInChain(id);
            for (uint32 cur = first ? first : id; cur; cur = sSpellMgr.GetNextSpellInChain(cur))
            {
                SpellAuraHolder* holder = u->GetSpellAuraHolder(cur);
                if (!holder)
                    continue;
                for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
                {
                    Aura* aura = holder->GetAuraByEffectIndex(SpellEffectIndex(i));
                    if (!aura || !aura->GetModifier() || !aura->GetModifier()->periodictime)
                        continue;
                    period = int(aura->GetModifier()->periodictime);
                    break;
                }
                break;
            }
        }
        int remain = TargetAuraRemain(ai, s.bot, m, name, u);
        if (remain <= 0)
        {
            SpellEntry const* e = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
            int const full = e ? int(GetSpellDuration(e)) : 0;
            remain = full > 0 ? full : 15000;
        }
        if (period <= 0)
            period = 3000;
        return remain / period;
    }

    // [2026-11-01 站长口径] 暗牧·多目标：**按 `Snapshot::NearbyEnemy` 列表执行**（不再是"临时扫一遍
    //   再排序"）：列表已经在快照里按**绝对血量降序**取好（`nearby_max` 上限），这里只取前
    //   `multidot_max`(5) 个。三个跳过条件：
    //     ① 当前目标 ——— 交给 GCD 时间轮（那里有撞车/到期判据），这里只照顾别人；
    //     ② 关键 DoT 已满（`dotFull`）—— 再铺一个 GCD 只会顶掉上一颗；
    //     ③ 仇恨档位不是 Open（`threatOpen`）—— 给一只马上要 OT 的怪铺 DoT = 把仇恨再顶高一截。
    //   铺不铺仍走**每 GCD 收益**判据（站长原话：剩余跳数 × 单跳 ÷ 占用 GCD > 填充技收益）。
    //   ⚠️ 记录这里的取舍（不编数字）：DoT 的单跳伤害能从目标身上的 aura 读到（`Modifier::m_amount`，
    //      含法伤），但**填充技**（心爆/鞭/灭）的"每 GCD 实际伤害"本模块读不到 ——
    //      没有伤害事件接口，只有施法次数（`botCasts`）。拿模板基础值去比含法伤的 DoT 每跳会
    //      系统性低估填充 ⇒ 反而错误地多铺。所以把"填充技一个 GCD"折算成 **DoT 跳数**：
    //      `multidot_fill_ticks`(默认 4)：**剩余跳数 > 它才铺**。这是这条判据唯一的自由参数，
    //      conf 里可调（`shadow:multidot_fill_ticks=N`），不是从真实伤害模型推出来的。
    bool ShadowMultiDot(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        int const cap = int(TP(m, "multidot_max", 5.0));
        float const fillTicks = float(TP(m, "multidot_fill_ticks", 4.0));
        if (cap <= 1 || !s.target || KargathSingleTarget(s.bot))
            return false;
        if (s.pack30 < 2)               // 单目标不谈多目标：那条路归时间轮
            return false;
        if (s.nearby.empty())           // 没有列表（非多目标专精/视野里没敌人）⇒ 不做
            return false;

        int placed = 0;
        for (Snapshot::NearbyEnemy const& e : s.nearby)
        {
            if (placed >= cap)          // 只看血量最高的前 cap 个
                break;
            ++placed;
            if (e.guid == s.target->GetObjectGuid())
                continue;               // 当前目标交给轮
            if (!e.threatOpen)
                continue;               // 仇恨档位不是 Open ⇒ 不给新 DoT
            if (e.dotFull)
                continue;               // 已经满 DoT ⇒ 跳过（重复铺会顶掉，白读一个 GCD）
            Unit* u = s.bot->GetMap() ? s.bot->GetMap()->GetUnit(e.guid) : nullptr;
            if (!u || !u->IsAlive())
                continue;               // 列表是快照，目标可能已经死了/走了
            for (int kind = 0; kind < 2; ++kind)
            {
                char const* name = kind ? "vampiric touch" : "shadow word: pain";
                if (!SpellId(ai, s.bot, m, name, false))
                    continue;           // 没学会（天赋没点）：跳过，不刷"没有可用技能"
                if (TargetAuraRemain(ai, s.bot, m, name, u) > 0)
                    continue;           // 已经挂着 ⇒ 不重铺（重复铺会顶掉，白读一个 GCD）
                int const ticks = ShadowDotTicksLeft(ai, m, s, name, u);
                if (float(ticks) <= fillTicks)
                    continue;           // 跳不满 ⇒ 这个 GCD 不如拿去打填充
                if (TryCast(ai, m, s, name, u))
                    return true;
            }
        }
        return false;
    }

    // 灭的反伤守卫（站长口径）：灭对**没死**的目标会反弹伤害给自己 ⇒
    //   只在"自身血量 > `swd_min_self_hp`(50%)"或"目标血量低于灭的单发伤害（能打死）"时才放。
    //   单发伤害取模板基础值（**不含法伤** ⇒ 保守：宁可晚一点进斩杀，也不把自己反死）。
    bool ShadowDeathOk(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!s.target)
            return false;
        uint32 const id = SpellId(ai, s.bot, m, "shadow word: death", false);
        if (!id)
            return false;
        if (s.selfHp > float(TP(m, "swd_min_self_hp", 50.0)))
            return true;
        SpellEntry const* e = sServerFacade.LookupSpellInfo(id);
        if (!e)
            return false;
        int32 const dmg = e->EffectBasePoints[EFFECT_INDEX_0] + 1;
        if (dmg <= 0)
            return false;
        return int32(s.target->GetHealth()) <= dmg;
    }

    // 一个 GCD 的动作（Maintain / Aoe / Burst 共用的"拍"）。
    ai::dpsfsm::TickResult TickShadowBeat(PlayerbotAI* ai, BotMem* m, Snapshot& s,
        ThreatLevel threat, ShadowWheel& w)
    {
        using ai::dpsfsm::TickResult;

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        bool const mbFirst = TP(m, "mb_first", 1.0) >= 1.0;

        // ⓪ 本拍确实"因撞车而延后"⇒ 打一条 [DPSFSM-WHEEL]（同一拍只报一行，便于脚本验收轮在转）
        if (((w.deferSwp && w.swpDue) || (w.deferVt && w.vtDue)) && m->spWheelBeat != m->spBeat)
        {
            m->spWheelBeat = m->spBeat;
            sLog.outError("[DPSFSM-WHEEL] %s defer=%s reason=collision",
                s.bot->GetName(), w.deferSwp ? "swp" : "vt");
        }

        // Threat relief is planned by TickEmergencySkills before offensive holds.

        // ② 心爆优先（mb_first=1）：这一拍排给心爆，同拍的 DoT 已在前视里让开
        if (mbFirst && w.mbDue && TryCast(ai, m, s, "mind blast", nullptr))
        {
            m->spMbReadyAt = safeNow + uint32(ShadowMindBlastCdMs(ai, m, s));
            m->spBeatAct = "mb";
            return TickResult::Acted;
        }

        // ③ 触：提前一个读条起手，让新触正好落在旧触到期的瞬间
        if (w.vtDue && !w.deferVt && TryCast(ai, m, s, "vampiric touch", nullptr))
        {
            m->spBeatAct = "vt";
            return TickResult::Acted;
        }

        // ④ 痛：严格等到期之后再续（瞬发；被前视判让路时晚一拍，只少一跳）
        if (w.swpDue && !w.deferSwp && TryCast(ai, m, s, "shadow word: pain", nullptr))
        {
            m->spBeatAct = "swp";
            return TickResult::Acted;
        }

        // ⑤ mb_first=0（A/B 用）：DoT 续满之后才排心爆
        if (!mbFirst && w.mbDue && TryCast(ai, m, s, "mind blast", nullptr))
        {
            m->spMbReadyAt = safeNow + uint32(ShadowMindBlastCdMs(ai, m, s));
            m->spBeatAct = "mb";
            return TickResult::Acted;
        }

        // ⑥ 多目标铺 DoT（每 GCD 收益判据；见 ShadowMultiDot 的取舍说明）
        if (ShadowMultiDot(ai, m, s))
        {
            m->spBeatAct = "multi";
            return TickResult::Acted;
        }

        // ⑦ 填充：先灭（带反伤守卫），守卫/CD 不过再精神鞭笞（引导 3 秒 = 占 2 拍）
        if (ShadowDeathOk(ai, m, s) && TryCast(ai, m, s, "shadow word: death", nullptr))
        {
            m->spBeatAct = "swd";
            return TickResult::Acted;
        }
        if (SpellId(ai, s.bot, m, "mind flay", false) && TryCast(ai, m, s, "mind flay", nullptr))
        {
            // 引导 3 秒 = 占 2 拍：把下一拍推后一个 GCD（否则轮会把引导中间当成空拍）
            m->spBeatAt += uint32(w.gcdMs);
            m->spBeatAct = "flay";
            return TickResult::Acted;
        }

        // ⑧ 这一拍什么都没放出去。**只有"GCD 还没转好"才算有意空着**（此时引擎也不该插）；
        //    其它原因（射程/目标非法/技能解析失败/被拒）一律交回引擎 —— Hold 会把引擎**完全挡住**，
        //    实测出现过"victim 正常、dist 17.5、45 秒 0 施法 0 伤害、eng 计数也不涨"的一轮，
        //    根因就是这里把结构性失败当成了"有意空着"。
        m->spBeatAct = "hold";
        if (TP(m, "sp_diag", 0.0) >= 1.0
            && (!m->spDiagAt || WorldTimer::getMSTimeDiff(m->spDiagAt, safeNow) >= 10000))
        {
            m->spDiagAt = safeNow;
            uint32 const swpId = SpellId(ai, s.bot, m, "shadow word: pain", false);
            uint32 const mbId = SpellId(ai, s.bot, m, "mind blast", false);
            SpellCastResult res = SPELL_FAILED_DONT_REPORT;
            bool can = false;
            if (swpId && s.target)
                can = ai->CanCastSpell(swpId, s.target, 0, false, nullptr, false, false, false, &res);
            sLog.outError("[DPSFSM-PRIEST-DIAG] %s tick=%u beat=%d dist=%.1f casting=%d "
                "ids(swp=%u mb=%u vt=%u flay=%u swd=%u) has(swp=%d) ready(mb=%d) cancast(swp)=%d res=%d "
                "tgt=%s tgtAlive=%d",
                s.bot->GetName(), m->tickCount, m->spBeat, s.dist, s.casting ? 1 : 0,
                swpId, mbId,
                SpellId(ai, s.bot, m, "vampiric touch", false),
                SpellId(ai, s.bot, m, "mind flay", false),
                SpellId(ai, s.bot, m, "shadow word: death", false),
                swpId ? (s.bot->HasSpell(swpId) ? 1 : 0) : 0,
                mbId ? (Ready(s.bot, mbId) ? 1 : 0) : 0,
                can ? 1 : 0, int(res),
                s.target ? s.target->GetName() : "-",
                (s.target && s.target->IsAlive()) ? 1 : 0);
        }
        // GCD 没转好 ⇒ 有意空着（Hold）；否则交回引擎（Decline），别把它挡在外面。
        return GcdActive(s.bot, SpellId(ai, s.bot, m, "mind blast", false))
            ? TickResult::Hold : TickResult::Decline;
    }

    bool TryPriestShadowfiend(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (s.power > 40.0f || s.casting || !s.bot->IsInCombat() || ai->SkillIssuedThisTick())
            return false;

        uint32 const id = SpellId(ai, s.bot, m, "shadowfiend", false);
        if (!Ready(s.bot, id)) return false;

        float range = 0.0f;
        if (!ai->GetSpellRange("shadowfiend", &range) || range <= 0.0f) return false;

        Unit* target = nullptr;
        auto consider = [&](Unit* enemy)
        {
            if (!enemy || !enemy->IsAlive() || !enemy->IsInMap(s.bot) || !s.bot->CanAttack(enemy)
                || !partypos::EngagedByParty(s.bot, enemy)
                || PossibleAttackTargetsValue::IsImmuneToDamage(enemy, s.bot)
                || !s.bot->IsWithinLOSInMap(enemy, true))
                return;
            float const distance = s.bot->GetDistance(enemy, true, DIST_CALC_COMBAT_REACH);
            if (distance > range || (target && distance >= s.bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH)))
                return;
            target = enemy;
        };
        consider(s.target);
        if (!target)
        {
            std::vector<Unit*> enemies;
            CountHostilesNear(ai, s.bot, range + 5.0f, &enemies, true);
            for (Unit* enemy : enemies)
                consider(enemy);
        }
        if (!target) return false;

        // The summon script orders the fiend to attack the spell's unit target.
        ai::dpsfsm::FaceForCombat(s.bot, target);
        if (FsmCast(s.bot, __func__, target, id, uint32(TRIGGERED_NONE)) != SPELL_CAST_OK)
            return false;
        ++m->castCount;
        m->lastOk[id] = time(nullptr);
        m->lastCastId = id;
        m->castThisTick = true;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        return true;
    }

    State ShadowEval(PlayerbotAI* ai, BotMem* m, Snapshot& s, ThreatLevel threat)
    {
        if (!s.target)
            return State::Idle;
        // Prep：暗影形态是整张图的前提（不在形态里既没有 15% 暗影加成，技能表也不对）
        // [2026-11-02 站长口径·不许兜底] 缺形态就每 tick 都试（见 TickShadowFsm 的 Prep 处理），
        //   这里**不做任何"放弃/改人形"的降级判断** —— 放不出来只有长鸣日志 + 继续尝试。
        if (SpellId(ai, s.bot, m, "shadowform", false)
            && AuraStacks(ai, s.bot, m, "shadowform", s.bot) == 0)
            return State::Prep;
        if (s.power < float(TP(m, "recover_power", 10.0)))
            return State::Recover;
        if (RangedDistance(s) > partypos::RangedRotationRange(s.bot, float(TP(m, "range_caster", 30.0))))
            return State::Approach;
        if (AoeCount30(s, m) >= AoEPack(m))
            return State::Aoe;
        if (s.targetHp <= BurstHp(m) && threat != ThreatLevel::Wait)
            return State::Burst;
        return State::Maintain;
    }

    // [DPSFSM-PRIEST] 每 10 秒一条（WorldTimer 节流）：
    //   swp/vt/mb = 轮上的三个时间点（毫秒；0 = 已到期/可用），beats = 本拍动作，
    //   dots = 当前目标已挂的 DoT 数，mana/threat 便于切日志。
    void ShadowLogTick(PlayerbotAI* ai, BotMem* m, Snapshot& s, State st,
        ShadowWheel const& w, ThreatLevel threat, uint32 safeNow)
    {
        if (m->lastPriestLog && WorldTimer::getMSTimeDiff(m->lastPriestLog, safeNow) < 10000)
            return;
        m->lastPriestLog = safeNow;
        m->spDots = ShadowDotCount(ai, s.bot, m, s.target);
        sLog.outError("[DPSFSM-PRIEST] %s state=%s swp=%d vt=%d mb=%d beats=%s dots=%d mana=%.0f threat=%s",
            s.bot->GetName(), ai::dpsfsm::StateName(st), w.swpRemain, w.vtRemain, w.mbRemain,
            m->spBeatAct ? m->spBeatAct : "-", m->spDots, s.power, ThreatLevelName(threat));
    }

    ai::dpsfsm::TickResult TickShadowFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;

        // 读条/引导中一律不插技能（与 TickArcaneFsm 同一口径；CastChecked 也会因 GCD 拒绝）
        if (s.casting)
            return TickResult::Acted;

        // [2026-11-01 站长口径] **法术缓存体检已提到通用层**（`SpellId()` 上的 IdsHealthTick）：
        //   这里原来有一份"5 秒一次、检查 7 个暗牧技能"的专用体检（当时只救了暗牧）。
        //   同一个病存在于所有专精，所以搬走了 —— 通用层是轮转（一次一条）+ 负缓存即时修，
        //   对暗牧的效果不减：0 缓存那条 5 秒内就会被重解析，不再需要这份局部表。

        ThreatLevel const threat = EvalThreat(m, s);
        State st = ShadowEval(ai, m, s, threat);
        if (st != State::Prep && TryPriestShadowfiend(ai, m, s))
        {
            m->spBeatAct = "shadowfiend";
            return TickResult::Acted;
        }

        // 轮每 tick 都算一次：即使这一拍什么都不放，日志里的三个时间点也要是当前的。
        ShadowWheel w;
        ShadowPlanBeat(ai, m, s, w);

        TickResult result = TickResult::Decline;

        // [2026-11-02 站长口径·不许兜底] 缺暗影形态：**每 tick 都试**（成功才占这一手）；
        //   放不出来**不放弃、不静默改人形**，而是：
        //     ① 每 10 秒一条 `[DPSFSM-PREP-FAIL] ... fails=<n> reason=... id/ready/can/res/form/mana/auras`；
        //     ② 这一 tick 的 GCD 没被占掉 ⇒ **继续按人形循环输出**（痛/触/心爆/鞭都不依赖形态），
        //        下一 tick 仍会再试 —— 既不卡死整场，也不把问题藏起来。
        if (st == State::Prep)
        {
            if (TryCastSelf(ai, m, s, "shadowform"))
            {
                PrepNoteOk(m, "shadowform");
                m->spBeatAct = "form";
                ShadowLogTick(ai, m, s, State::Prep, w, threat, safeNow);
                return TickResult::Acted;
            }
            uint32 const sfId = SpellId(ai, s.bot, m, "shadowform", false);
            if (PrepFailureTransient(ai, s.bot, sfId))
            {
                // 瞬时未就绪（实测 res=63 NOT_READY）：下一 tick 重试，不当作故障（也不计 fails）
                m->spBeatAct = "form-wait";
            }
            else
            {
                uint32 const fails = ++m->prepFails["shadowform"];
                PrepLogCastFail(ai, m, s, "shadowform", fails, State::Prep);
                m->spBeatAct = "form-fail";
            }
            st = State::Maintain;      // 继续人形循环（不占 GCD、不静默降级）
        }

        switch (st)
        {
            case State::Approach:
                result = TickResult::Decline;      // 走位归引擎
                break;

            case State::Recover:
                // 有蓝职业通用：蓝缺口 > potion_mana_deficit 先喝药水（瞬发、不打断），
                // 剩下的（喝水/魔杖）交回引擎 —— 与冰法/奥法同一口径。
                if (UseManaPotion(m, s))
                {
                    m->spBeatAct = "potion";
                    result = TickResult::Acted;
                }
                else if (CastFirst(ai, m, s, { "shoot" }))
                {
                    m->spBeatAct = "wand";
                    result = TickResult::Acted;
                }
                break;

            case State::Aoe:
                // 群架：先把**血量最多的前 multidot_max 个**铺上 DoT（每 GCD 收益达标才铺），
                //   铺完的拍回到与单体完全相同的轮（心爆/触/痛/灭/鞭）。
                if (ShadowMultiDot(ai, m, s))
                {
                    m->spBeatAct = "multi";
                    result = TickResult::Acted;
                }
                else
                    result = TickShadowBeat(ai, m, s, threat, w);
                break;

            case State::Burst:
                // 斩杀段：饰品 → 灭（守卫此时基本放行：目标血低）→ 轮
                if (UseTrinket(ai, m, s))
                {
                    m->spBeatAct = "trinket";
                    result = TickResult::Acted;
                }
                else if (ShadowDeathOk(ai, m, s) && TryCast(ai, m, s, "shadow word: death", nullptr))
                {
                    m->spBeatAct = "swd";
                    result = TickResult::Acted;
                }
                else
                    result = TickShadowBeat(ai, m, s, threat, w);
                break;

            case State::Idle:
            case State::Maintain:
            default:
                st = (st == State::Idle) ? State::Idle : State::Maintain;
                if (st == State::Idle)
                    result = TickResult::Decline;
                else
                    result = TickShadowBeat(ai, m, s, threat, w);
                break;
        }

        LogTransition(ai, m, s, st);
        ShadowLogTick(ai, m, s, st, w, threat, safeNow);
        return result;
    }

    // =====================================================================================
    // [2026-11-01 站长口径] 德鲁伊接进 mode=5（第十张职业图）：野性（Feral，猫）+ 平衡（Balance）。
    //   恢复（Restoration）**不做 DPS**：派发处把它也选进这张图、`TickDruidFsm` 里第一行就 Decline，
    //   这样 mode=5 的恢复德不会被 legacy `TickDruid` 的平衡循环误接管；
    //   mode=0/1/2/3/4 与 legacy `TickDruid` 一个字节都不动。
    //
    //   一、野性（猫）—— **能量 tick 相位的排程机**，不是优先级表：
    //     状态的核心不是"现在有多少能量"，而是"距离下一跳回能还有多久"（能量 2 秒一跳、20 点，
    //     见核心 `Player::Regenerate(POWER_ENERGY)`；`m_regenTimer` 是 protected，模块侧只能观测）。
    //     循环 = 变身（Power Shift：取消形态 + 立即变回猫，**单 tick 原子**；有激怒 Furor 时给 40 能量）
    //            → 在回能第一秒把技能打出去 → 下一跳回能前完成下一次变身。
    //     判据表（逐条对应站长口径）：
    //       · 撕碎 shred：**一跳不够就不等**（差 2 点要等两跳 ⇒ 直接变身，变身立刻给 40）；
    //         ⚠️ 口径写的是 42 能量，但**本服 TBC DBC 里 Shred = 60**（Mangle 45 / Rip 30 /
    //         Ferocious Bite 35）；代码一律读 `spell_template.ManaCost`（DrPowerCost），
    //         所以"等一跳 / 变身"的实际判据按 60 算（见文件末尾的判定式）。
    //       · 割裂 rip(30)：一跳够就走"等一跳"（比变身省一次蓝）；
    //       · 清晰预兆 clearcasting（免费技能）：**第二秒里不抢**，多等一跳对齐相位再打（不是白赚）；
    //       · 裂伤 mangle：队里有熊形态德鲁伊 ⇒ 熊坦的裂伤 debuff 已经在，自己不补；
    //         读不到就按"没有"处理；`mangle_self=1` 强制自己补、`=0` 强制不补；
    //       · 变身蓝耗：只要"还够一次变身"就继续变；不够就走 Recover 喝法力药水
    //         （原先只看"够不够一次变身"；[2026-11-01 实测] 新增 `powershift_min_mana_pct`
    //          （默认 35）：**变完还剩多少蓝**低于该比例就不再变身、改等一跳 —— 实测每次变身
    //          约 590 蓝，45 秒 10~11 次会把蓝抽干，必然进 Recover 喝药，dps 反而比 mode=3 低 5%）；
    //       · 都不行 ⇒ Hold 等 tick，并且每个 tick 都 `SetFacingToObject`（否则白字全 BAD_FACING）。
    //     星/终结技：割裂 5 星（`rip_refresh` 到期才补）；凶猛撕咬只在目标 ≤ `fb_hp`(25%) 用；
    //       rip 还在、血又不低时攒着（能量 ≥ `fb_dump_energy`(80) 才泄一手，避免回能溢出）。
    //     状态：Idle / Prep(猫形态) / Recover(蓝低且不能变身) / Approach(近战够不着) / Aoe(横扫)
    //           / Maintain(能量轮)。
    //     找背：`GetBehind()`（撕碎需要背面）；正面时不硬放 shred（会 BAD_FACING + 白进退避）。
    //
    //   二、平衡（鸟德）：
    //     形态 moonkin form（Prep 补）；单体 moonfire / insect swarm 按剩余时间续（`refresh_dot`）
    //     → starfire 填充（读条长，急速由核心算）；wrath 只在移动或蓝紧时用。
    //     force of nature 在爆发（目标 ≤ `burst_hp`）开；barkskin 不进循环（保命交给上层）。
    //     AOE：hurricane（引导，pack ≥ `aoe_pack`，走 `TryCastAt` —— 位置技必须有完整校验，
    //       见 TryCastAt 上面"平衡德 40 秒 0 伤害 = 飓风幽灵施法"的实测注释）
    //       + 目标身上 moonfire/insect swarm 铺。
    //     蓝量：`recover_power`(10) 以下喝药；鸟德不缺蓝（月火回蓝天赋），不做复杂回蓝逻辑。
    //
    //   可复用（不重新发明）：`BuildSnapshot`、`CastFirst/TryCast/TryCastSelf/TryCastAt`、
    //   `SpellIdAtRank`、`TargetAuraRemain`、`AuraStacks`、`TickResult{Acted,Hold,Decline}`、
    //   `EvalThreat`、`UseManaPotion`、`UseTrinket`、`TP`。
    // =====================================================================================

    // 自己身上有没有**某个名字**的 aura（按 spell_template 的名字逐条比，rank 无关）。
    //   为什么不用 AuraStacks/AuraRemain：`clearcasting`（清晰预兆的 proc）根本不在法术书里，
    //   `SpellId(..., "clearcasting")` 会解析成 0 ⇒ 那两个入口永远返回 0。
    bool DrHasAuraByName(Player* bot, char const* name)
    {
        if (!bot || !name)
            return false;
        for (auto const& itr : bot->GetSpellAuraHolderMap())
        {
            SpellAuraHolder* holder = itr.second;
            SpellEntry const* proto = holder ? holder->GetSpellProto() : nullptr;
            if (proto && proto->SpellName[0] && stricmp(proto->SpellName[0], name) == 0)
                return true;
        }
        return false;
    }

    // 有没有"激怒"（Furor）天赋：核心 `Aura::HandleAuraModShapeshift` 用的正是这条判据
    //   （被动 dummy aura 的 SpellIconID == 238）。没有这个天赋，变身会把能量清零却不给 40
    //   ⇒ **绝不为回能去变身**（那是负收益）。
    bool DrHasFuror(Player* bot)
    {
        if (!bot)
            return false;
        for (Aura* aura : bot->GetAurasByType(SPELL_AURA_DUMMY))
            if (aura && aura->GetSpellProto() && aura->GetSpellProto()->SpellIconID == 238)
                return true;
        return false;
    }

    // 法术的**真实**资源消耗：`manaCost` 对能量/怒气/法力是同一个字段（`Spell::CalculatePowerCost`），
    //   形态类还有 `ManaCostPercentage`（猫形态就是按基础法力百分比收）⇒ 只读 manaCost 会低估。
    int DrPowerCost(PlayerbotAI* ai, BotMem* m, char const* name, int def)
    {
        Player* bot = ai->GetBot();
        uint32 const id = SpellId(ai, bot, m, name, false);
        SpellEntry const* entry = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
        if (!entry)
            return def;
        int cost = int(entry->manaCost);
        if (entry->powerType == POWER_MANA && entry->ManaCostPercentage)
            cost += int(uint32(entry->ManaCostPercentage) * bot->GetCreateMana() / 100);
        return cost > 0 ? cost : def;
    }

    // 能量跳相位（观测值）。核心没有 m_regenTimer 的公开接口，只能看"能量跳变"：
    //   本 tick 能量比上一 tick 多、且增量是一跳的量（5~50）⇒ 记一次回能跳。
    struct DrEnergyPhase
    {
        int  energy = 0;      // 当前能量
        int  remainMs = 0;    // 距**下一跳**回能的毫秒（0 = 相位未知/现在就够）
        int  periodMs = 2000; // 观测到的跳间隔
        bool known = false;   // 相位是否可信（长时间没观测到跳就置 false，别拿旧相位骗自己）
    };

    void DrObserveEnergy(BotMem* m, Snapshot& s, uint32 safeNow, DrEnergyPhase& out)
    {
        int const e = s.energy;
        if (m->drEnergyPrev >= 0 && e > m->drEnergyPrev)
        {
            int const delta = e - m->drEnergyPrev;
            // [2026-11-01 实测修] 只把"**一跳**的量"当回能跳：5~25（默认 20）。
            //   ① 猛虎之怒(+60)/药水这类大增量不算；
            //   ② **激怒变身给的 +40 也不算**（第一版把 40 当成了一跳，相位直接错位，
            //      实测观测到 2999ms/3420ms 的"假周期"）。
            //   ③ 变身前后 500ms 内的增量一律不认（消形态→回形态期间读数会跳）。
            bool const afterShift = m->drShiftAt
                && WorldTimer::getMSTimeDiff(m->drShiftAt, safeNow) < 500;
            if (delta >= 5 && delta <= 25 && !afterShift)
            {
                // [2026-11-01 实测修] **跳间隔不学观测值**：核心 `Player::Update` 是
                //   `m_regenTimer += diff; if (>= REGEN_TIME_FULL) RegenerateAll(...)` ⇒
                //   回能周期**恒为 2000ms**（Rate.Energy 只改每跳的量，不改间隔）。
                //   第一版用"两次观测的间隔"去学周期，结果把"变身清零 → 下一次真跳"的
                //   半截间隔（1554/2999ms）当成了周期 ⇒ 相位越算越偏。固定 2000。
                //   另外：距上次记跳不足 1200ms 的增量不认（那是同一跳被看见两次 / 零散回能），
                //   否则每 tick 都把 drTickAt 刷成"刚刚"，remain 永远是 2000。
                bool const fresh = !m->drTickAt
                    || WorldTimer::getMSTimeDiff(m->drTickAt, safeNow) >= 1200;
                if (fresh)
                    m->drTickAt = safeNow;
            }
        }
        m->drEnergyPrev = e;

        out.energy = e;
        out.periodMs = m->drTickPeriod > 0 ? m->drTickPeriod : 2000;
        out.known = false;
        out.remainMs = 0;
        if (!m->drTickAt)
            return;
        uint32 const since = WorldTimer::getMSTimeDiff(m->drTickAt, safeNow);
        // 3 个周期都没看到跳（能量满了 / 长时间没出手）⇒ 相位不可信，按"现在"处理
        if (since > uint32(out.periodMs) * 3)
            return;
        int const phase = int(since) % out.periodMs;
        out.remainMs = out.periodMs - phase;
        if (out.remainMs <= 0 || out.remainMs > out.periodMs)
            out.remainMs = out.periodMs;
        out.known = true;
    }

    // 队里有熊形态德鲁伊（熊坦）⇒ 熊坦的裂伤 debuff 与猫的裂伤是同一个减益效果，自己不补。
    //   `mangle_self=1` 强制自己补；`=0` 强制不补；不配（-1）= 自动。
    bool DrMangleSelf(PlayerbotAI* ai, BotMem* m)
    {
        double const forced = TP(m, "mangle_self", -1.0);
        if (forced >= 0.0)
            return forced >= 0.5;
        Player* bot = ai->GetBot();
        Group* group = bot->GetGroup();
        if (!group)
            return true;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !sServerFacade.IsAlive(member))
                continue;
            if (member->getClass() != CLASS_DRUID)
                continue;
            uint8 const form = member->GetShapeshiftForm();
            if (form == FORM_BEAR || form == FORM_DIREBEAR)
                return false;
        }
        return true;
    }

    // 变身（Power Shift）：单 tick 原子动作 —— 取消形态 + 立即变回猫，**不拆成两个 tick**。
    //   与 DpsPolicy.inc 的 PKind::PowerShift 同一条实现（那边实测过："先取消、下个 tick 再变"
    //   等于 2 个 GCD，9 次变形 603 dps vs 0 次 723 dps）。代价只有法力 + 形态 1 秒冷却。
    bool DrPowerShift(PlayerbotAI* ai, BotMem* m, Snapshot& s, DrEnergyPhase const& p)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        uint32 const catId = SpellId(ai, s.bot, m, "cat form", false);
        if (!catId || !s.bot->HasSpell(catId))
            return false;

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        // 形态有 1 秒冷却：刚变过就别再空放（假人里每 tick 都试会白吃施法失败退避）
        if (m->drShiftAt && WorldTimer::getMSTimeDiff(m->drShiftAt, safeNow) < 1000)
            return false;

        // [2026-11-01 实测结论] 猫形态的"原地重放"会被核心拒绝：**res=64 = SPELL_FAILED_NOT_SHAPESHIFT**
        //   （已在该形态里，`CheckCast` 只认"不在这个形态"时才允许施放）⇒ 必须先摘形态再放。
        //   但**两件事必须同时成立**才允许摘：
        //     ① `Ready()`：技能自身冷却 / 变形类 1 秒恢复已过；
        //     ② `!GcdActive()`：核心 `Spell::CheckCast` 的 strict GCD 判据（`HasGCD(entry)`，
        //        按 StartRecoveryCategory 查，和 `Ready()` 的全局 GCD 不是同一张表）。
        //   第一版只查 ① ⇒ 摘掉形态后 CastSpell 返回 **res=63 = SPELL_FAILED_NOT_READY**，
        //   形态没了、能量也没拿到，下一 tick 只能再花 590 蓝补形态（实测每轮 Cat Form 10 次、
        //   powershifts=0、DPS 掉到 554）。两道闸一起过了，摘→放 才是原子的。
        bool const ready = Ready(s.bot, catId) && !GcdActive(s.bot, catId);
        if (!ready)
        {
            // `dr_diag=1` 才打（2 秒一条）：取证"为什么没变身"——是 GCD/冷却挡的
            if (TP(m, "dr_diag", 0.0) >= 1.0
                && (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt, safeNow) >= 2000))
            {
                m->drDiagAt = safeNow;
                sLog.outError("[DPSFSM-DRUID-DIAG] %s powershift blocked ready=0 energy=%d tick=%dms mana=%.0f",
                    s.bot->GetName(), p.energy, p.remainMs, s.power);
            }
            return false;
        }

        s.bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
        SpellCastResult const res = FsmCast(s.bot, __func__, s.bot, catId, uint32(TRIGGERED_NONE));
        if (res != SPELL_CAST_OK)
        {
            // `dr_diag=1`：取证"摘了形态却变不回来"的结果码（不该再出现，出现就是回归）
            if (TP(m, "dr_diag", 0.0) >= 1.0
                && (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt, safeNow) >= 2000))
            {
                m->drDiagAt = safeNow;
                sLog.outError("[DPSFSM-DRUID-DIAG] %s powershift cast-fail res=%d energy=%d mana=%.0f form=%u",
                    s.bot->GetName(), int(res), p.energy, s.power, uint32(s.bot->GetShapeshiftForm()));
            }
            return false;
        }

        time_t const now = time(nullptr);
        m->drShiftAt = safeNow;
        ++m->drShifts;
        ++m->castCount;
        m->castThisTick = true;
        m->lastOk[catId] = now;
        m->lastCastId = catId;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), catId);
        sLog.outError("[DPSFSM-DRUID] %s powershift #%u energy=%d tick=%dms combo=%u mana=%.0f",
            s.bot->GetName(), m->drShifts, p.energy, p.remainMs, uint32(s.combo), s.power);
        return true;
    }

    // [DPSFSM-DRUID] 每 10 秒一条：
    //   猫：`spec=feral state= energy=<n> tick=<距下一跳ms> combo=<n> powershifts=<n> mana=<%>`
    //   鸟：`spec=balance state= dots=<n> mana=<%>`
    bool DrPowerShiftForPolicy(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        DrEnergyPhase phase;
        DrObserveEnergy(m, s, WorldTimer::getMSTime(), phase);
        return DrPowerShift(ai, m, s, phase);
    }

    void DrLogTick(PlayerbotAI* ai, BotMem* m, Snapshot& s, State st, DrEnergyPhase const& p)
    {
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;
        if (m->drLastLog && WorldTimer::getMSTimeDiff(m->drLastLog, safeNow) < 10000)
            return;
        m->drLastLog = safeNow;

        if (m->spec == Spec::Feral)
        {
            // [2026-11-01 实测] `shiftGate=` = `powershift_min_mana_pct` 这道门的本 tick 判定
            //   （1 = 变完还剩够用的蓝、允许变身；0 = 蓝量门把变身挡住了，改走"等一跳"）。
            sLog.outError("[DPSFSM-DRUID] %s spec=feral state=%s energy=%d tick=%d combo=%u powershifts=%u mana=%.0f shiftGate=%d potion=%d innerv=%d",
                s.bot->GetName(), StateName(st), s.energy, p.remainMs, uint32(s.combo), m->drShifts, s.power,
                m->drShiftGate, m->drPotions ? 1 : 0, m->drInnervates ? 1 : 0);
        }
        else
        {
            int dots = 0;
            if (s.target)
            {
                if (TargetAuraRemain(ai, s.bot, m, "moonfire", s.target) > 0)     ++dots;
                if (TargetAuraRemain(ai, s.bot, m, "insect swarm", s.target) > 0) ++dots;
            }
            sLog.outError("[DPSFSM-DRUID] %s spec=balance state=%s dots=%d mana=%.0f",
                s.bot->GetName(), StateName(st), dots, s.power);
        }
    }

    // [2026-11-01 站长口径] B. 猫德**主动回蓝**（两条都做，顺序：药水 → 激活 → 等自然回能）。
    //   为什么需要：原实现只有"付不起变身费就等自然回能"——长局（150 秒）里蓝被变身抽干之后
    //   只能干等，撕碎/变身都停。这里在进入能量轮之前先试两个主动手段：
    //     · 法力药水：`mana < mana_potion_pct`(默认 40%) 且药水 CD 可用 ⇒ 喝
    //       （复用 `UseManaPotion()` 的扫包/施放逻辑，只把判据换成这个新键的百分比）；
    //     · 激活给自己：`mana < innervate_pct`(默认 30%) 且学会了 `innervate` ⇒ `TryCastSelf()`
    //       （⚠ 站长确认猫德有激活：不要因为"那是恢复系天赋"跳过，按 `SpellId()` 能否解析为准；
    //        解析不到就静默跳过；已经在激活 buff 里就不重复放，否则每 tick 空吃 GCD）。
    //   两个都做不了 ⇒ 返回 false，落回原来的"等自然回能"行为（一点没变）。
    bool DrManaRecover(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool& potion, bool& innerv)
    {
        potion = false;
        innerv = false;
        Player* bot = s.bot;
        uint32 const maxMana = bot->GetMaxPower(POWER_MANA);
        if (!maxMana)
            return false;

        double const potionPct = TP(m, "mana_potion_pct", 40.0);
        if (potionPct > 0.0 && s.power < float(potionPct) && UseManaPotion(m, s, potionPct))
        {
            potion = true;
            ++m->drPotions;
            return true;
        }

        double const innervPct = TP(m, "innervate_pct", 30.0);
        if (innervPct > 0.0 && s.power < float(innervPct))
        {
            uint32 const id = SpellId(ai, bot, m, "innervate", false);
            if (!id || !bot->HasSpell(id))
                return false;                          // 没学会 / 解析不到：静默跳过
            if (DrHasAuraByName(bot, "innervate"))
                return false;                          // 已经在自己身上：不重复放（白吃 GCD）
            // [2026-11-01 实测] **激活不能在猫形态里放**：本服 `spell_template` 里
            //   29166 Innervate 的 `Attributes` 含 `SPELL_ATTR_NOT_SHAPESHIFT`(0x10000) ⇒
            //   核心 `GetErrorAtShapeshiftedCast()` 对猫形态直接返回
            //   `SPELL_FAILED_NOT_SHAPESHIFT(64)`（实测 TryCastSelf 一次都没成功，日志 innerv=0）。
            //   所以走与变身同一条"摘→放"原子路径：先摘形态、再放激活；
            //   下一 tick 由 Prep（猫形态）把形态补回来 —— 变身费约 590 蓝，激活回的是上千蓝。
            if (bot->GetShapeshiftForm() != FORM_NONE)
            {
                if (!Ready(bot, id) || GcdActive(bot, id))
                    return false;                      // 形态 1 秒冷却 / GCD 没转完：这一手先不放
                bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
            }
            if (TryCastSelf(ai, m, s, "innervate"))
            {
                innerv = true;
                ++m->drInnervates;
                return true;
            }
        }
        return false;
    }

    ai::dpsfsm::TickResult TickFeralFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        if (!s.target)
            return TickResult::Decline;

        Player* bot = s.bot;
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const safeNow = nowMs ? nowMs : 1;

        // [2026-11-01 实测修] **坐着（喝水/休息）时必须先站起来**。
        //   假人连跑时上一轮结束后 bot 会坐下回蓝，而 SimScenario 只重置血/蓝/能量、不管站姿；
        //   核心 `Spell::CheckCast` 第一条就会判 SPELL_FAILED_NOT_STANDING(65) ⇒ 整轮 45 秒
        //   0 施法 0 伤害（实测 balance 每批第 2 轮必现；诊断行里 `res=65` 就是它）。
        //   站起来不是施法、不占 GCD，所以放在最前面、无条件做。
        if (!bot->IsStandState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);

        // 先转向：Acted/Hold 时引擎整 tick 不跑（与惩戒骑同一口径）。
        //   猫的每一手都要判朝向，不转就是 BAD_FACING 白字全丢。
        if (s.target && s.target != bot)
            ai::dpsfsm::FaceForCombat(bot, s.target);

        // 换目标 = 换一场战斗：只重置交战计时；累计 powershifts 保留（那是验收"真的变了"的数）
        if (s.target->GetObjectGuid() != m->drTarget)
        {
            m->drTarget = s.target->GetObjectGuid();
            m->drEngagedAt = safeNow;
        }
        if (!m->drEngagedAt)
            m->drEngagedAt = safeNow;

        DrEnergyPhase p;
        DrObserveEnergy(m, s, safeNow, p);

        // [2026-11-01 实测修] **激怒（Furor）检测必须在"已经在猫形态"时也做一次**：
        //   第一版只在 Prep 里查，而假人第二/第三轮开局 bot 往往还保持着上一轮的猫形态
        //   （SimScenario 只重置血/蓝/能量，不消形态）⇒ 永远进不到 Prep ⇒ `drFuror` 一直是 false
        //   ⇒ **整轮一次变身都没有**（实测 20 秒 powershifts=0，日志里 furor=0）。
        //   天赋是静态事实，查一次就够（`drFurorChecked`，跨轮保留）。
        if (!m->drFurorChecked)
        {
            m->drFuror = DrHasFuror(bot);
            m->drFurorChecked = true;
        }

        // ---- Prep：猫形态 ----
        if (bot->GetShapeshiftForm() != FORM_CAT)
        {
            if (TP(m, "dr_diag", 0.0) >= 1.0
                && (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt, safeNow) >= 2000))
            {
                m->drDiagAt = safeNow;
                sLog.outError("[DPSFSM-DRUID-DIAG] %s form-loss form=%u aura=%d lastCast=%u energy=%d mana=%.0f auras=%u",
                    bot->GetName(), uint32(bot->GetShapeshiftForm()),
                    DrHasAuraByName(bot, "cat form") ? 1 : 0, m->lastCastId, s.energy, s.power,
                    uint32(bot->GetSpellAuraHolderMap().size()));
            }
            if (DrHasAuraByName(bot, "cat form"))
            {
                // 光环在、形态字段却没同步（核心形态切换的中间态）⇒ 别每 tick 重放
                //   （legacy 实测 40 秒刷了 140 次 Cat Form）
                if (TP(m, "dr_diag", 0.0) >= 1.0
                    && (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt, safeNow) >= 2000))
                {
                    m->drDiagAt = safeNow;
                    sLog.outError("[DPSFSM-DRUID-DIAG] %s prep desync form=%u aura=1 energy=%d mana=%.0f auras=%u",
                        bot->GetName(), uint32(bot->GetShapeshiftForm()), s.energy, s.power,
                        uint32(bot->GetSpellAuraHolderMap().size()));
                }
                LogTransition(ai, m, s, State::Prep);
                DrLogTick(ai, m, s, State::Prep, p);
                return TickResult::Decline;
            }
            bool const ok = TryCastSelf(ai, m, s, "cat form");
            if (!ok && TP(m, "dr_diag", 0.0) >= 1.0
                && (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt, safeNow) >= 2000))
            {
                m->drDiagAt = safeNow;
                sLog.outError("[DPSFSM-DRUID-DIAG] %s prep cast-fail form=%u aura=0 energy=%d mana=%.0f gdc=%d",
                    bot->GetName(), uint32(bot->GetShapeshiftForm()), s.energy, s.power,
                    Ready(bot, SpellId(ai, bot, m, "cat form", false)) ? 0 : 1);
            }
            LogTransition(ai, m, s, State::Prep);
            DrLogTick(ai, m, s, State::Prep, p);
            return ok ? TickResult::Acted : TickResult::Decline;
        }

        // 第一次确定 furor / 观测到的跳间隔：只打一条诊断（验收要知道"为什么不变身"）
        if (m->drFurorChecked && m->drTickAt && m->drFurorLoggedPeriod != m->drTickPeriod)
        {
            m->drFurorLoggedPeriod = m->drTickPeriod;
            sLog.outError("[DPSFSM-DRUID] %s furor=%d tickPeriod=%dms energy=%d tick=%dms mana=%.0f",
                bot->GetName(), m->drFuror ? 1 : 0, m->drTickPeriod, p.energy, p.remainMs, s.power);
        }

        // [2026-11-01 站长口径] B. **猫德主动回蓝**（药水 → 激活 → 等自然回能）：
        //   放在能量轮之前 —— 蓝见底时先补蓝（这也是"变身流"能持续 150 秒的前提），
        //   两个手段都用不了才落回原来的"等一跳 / 等自然回能"。占一个 GCD，本 tick 返回 Acted。
        {
            bool potion = false;
            bool innerv = false;
            if (DrManaRecover(ai, m, s, potion, innerv))
            {
                sLog.outError("[DPSFSM-DRUID] %s mana-recover potion=%d innerv=%d mana=%.0f "
                    "potions=%u innervates=%u",
                    bot->GetName(), potion ? 1 : 0, innerv ? 1 : 0, s.power,
                    m->drPotions, m->drInnervates);
                LogTransition(ai, m, s, State::Recover);
                DrLogTick(ai, m, s, State::Recover, p);
                return TickResult::Acted;
            }
        }

        // ---- 资源/距离 ----
        int const regen       = int(TP(m, "energy_tick", 20.0));
        int const shredCost   = DrPowerCost(ai, m, "shred", 42);
        int const ripCost     = DrPowerCost(ai, m, "rip", 30);
        int const fbCost      = DrPowerCost(ai, m, "ferocious bite", 35);
        int const mangleCost  = DrPowerCost(ai, m, "mangle (cat)", 40);
        int const swipeCost   = DrPowerCost(ai, m, "swipe (cat)", 45);
        int const shiftCost   = DrPowerCost(ai, m, "cat form", 400);
        // [2026-11-01 实测] **变身换能量的蓝量门**（`powershift_min_mana_pct`，默认 35）：
        //   实测 45 秒 10~11 次变身、每次约 590 蓝 ⇒ 蓝量必然见底、进 Recover 喝药，
        //   dps 反而比 mode=3 低 5%。这里估算"变完还剩多少蓝"，低于该比例就**不再变身**
        //   （改走"等一跳"分支），让蓝量不至于被变身抽干。
        //   判据与核心同一条口径：花费取 `DrPowerCost()`（`spell_template.ManaCost` +
        //   `ManaCostPercentage × GetCreateMana()`，也就是 `Spell::CalculatePowerCost` 的算法）。
        uint32 const maxMana = bot->GetMaxPower(POWER_MANA);
        int const curMana = int(bot->GetPower(POWER_MANA));
        int const manaAfter = curMana - shiftCost;
        // [2026-11-01 长局实测修正] 默认 **0**（=不限蓝，付不起就等自然回能）：gate=0 在 150 秒长局里
        //   775.2 dps，比 gate=35（636.4）高 21.8%、比 gate=50（641.5）高 20.8%。机理：变身 18~22 次
        //   ⇒ 撕碎 22→31 发、白字 114→129；蓝见底（6~12%）但没停手（casts 76 vs 54）。参数保留供 A/B。
        int const shiftGatePct = int(TP(m, "powershift_min_mana_pct", 0.0));
        float const manaAfterPct = (maxMana && manaAfter > 0)
            ? 100.0f * float(manaAfter) / float(maxMana) : 0.0f;
        bool const manaShiftOk = maxMana && manaAfter >= 0
            && manaAfterPct >= float(shiftGatePct);
        m->drShiftGate = manaShiftOk ? 1 : 0;      // 日志 shiftGate=（A/B 用）

        bool const reach = bot->CanReachWithMeleeAttack(s.target);

        State st = State::Maintain;
        if (!reach)
            st = State::Approach;
        else if (m->drFuror && !manaShiftOk && s.energy < shredCost)
            st = State::Recover;          // 蓝低到连一次变身都不够，且能量打不出下一手
        else if (AoeCount10(s, m) >= AoEPack(m))
            st = State::Aoe;

        TickResult result = TickResult::Decline;
        char const* want = nullptr;
        int wantCost = 0;
        bool needBehind = false;
        bool waitingForRip = false;

        if (st == State::Approach)
        {
            CloseToMelee(ai, m, s);       // 引擎的 reach melee 是零长度路径（见 CloseToMelee 注释）
            result = TickResult::Decline;
        }
        else if (st == State::Recover)
        {
            // [2026-11-01 站长口径] 登记为有意等资源（蓝低到不能变身、能量又打不出下一手）：
            //   猫每 tick 都 `SetFacingToObject`，Hold 期间朝向不会冻住。
            result = HoldWait(m, "shift-mana-wait");
            if (UseManaPotion(m, s))
                result = TickResult::Acted;
        }
        else if (st == State::Aoe)
        {
            want = "swipe (cat)";
            wantCost = swipeCost;
        }
        else
        {
            int const refresh = int(TP(m, "rip_refresh", 1500.0));
            bool const ripUp = TargetAuraRemain(ai, bot, m, "rip", s.target) > refresh;
            if (s.combo >= 5)
            {
                if (!ripUp)
                {
                    want = "rip";
                    wantCost = ripCost;
                }
                else if (s.targetHp <= float(TP(m, "fb_hp", 25.0)))
                {
                    want = "ferocious bite";
                    wantCost = fbCost;
                }
                else if (s.energy >= int(TP(m, "fb_dump_energy", 80.0)))
                {
                    // 5 星 + rip 还在 + 血不低：默认攒着等 rip 到期；只有能量快溢出才泄一手
                    want = "ferocious bite";
                    wantCost = fbCost;
                }
                else
                    waitingForRip = true;
            }
            else
            {
                uint32 const mangleId = SpellId(ai, bot, m, "mangle (cat)", false);
                int const mangleRefresh = int(TP(m, "mangle_refresh", 3000.0));
                bool const mangleNeed = mangleId && DrMangleSelf(ai, m)
                    && TargetAuraRemain(ai, bot, m, "mangle (cat)", s.target) < mangleRefresh;
                if (mangleNeed)
                {
                    want = "mangle (cat)";
                    wantCost = mangleCost;
                }
                else
                {
                    want = "shred";
                    wantCost = shredCost;
                    needBehind = true;
                }
            }
        }

        if (st == State::Aoe || st == State::Maintain)
        {
            bool const cc = DrHasAuraByName(bot, "clearcasting");
            int const period = p.periodMs > 0 ? p.periodMs : 2000;
            bool const firstSecond = !p.known || p.remainMs > period / 2;
            bool const afford = want && (s.energy >= wantCost || cc);

            if (want && needBehind && !bot->IsFacingTargetsBack(s.target))
            {
                GetBehind(ai, m, s);   // 只走位，不占 GCD；正面硬放 shred 会 BAD_FACING
                result = HoldWait(m, "get-behind");
            }
            else if (afford)
            {
                if (cc && !firstSecond)
                {
                    // [2026-11-01 站长口径] 清晰预兆这一发免费技**不在第二秒抢**：
                    //   多等一跳把它对齐到回能相位（否则后面每一手的 GCD 都会与跳相位错开）。
                    result = HoldWait(m, "cc-phase-wait");
                }
                else if (TryCast(ai, m, s, want, nullptr))
                    result = TickResult::Acted;
                else
                    // [2026-11-01 站长口径] **施法失败不登记**：这是"没放出去"而不是"有意等"，
                    //   交给 Tick() 的通用兜底降级成 Decline，让引擎能走位/喝水（否则一发
                    //   反复被拒的技能会把整轮锁成 0 施法）。
                    result = TickResult::Hold;
            }
            else if (waitingForRip)
            {
                // 5 星但 rip 还没到期、血也不低：攒星攒能量，等 rip 掉了再补（硬放 bite 会白扔星）
                result = HoldWait(m, "rip-wait");
            }
            else if (want)
            {
                // [2026-11-01 站长口径] "等一跳还是变身"的判定（实测按本服 DBC 的能量消耗）：
                //   · 一跳就够（energy + 20 >= cost）⇒ **等一跳**（比变身省一次蓝；
                //     裂伤 rip(30) 的"能量接近 30 可以多等一跳"就是这一条）；
                //   · 一跳不够 ⇒ 只有"变身能让自己更快凑够这一手"才变：
                //     变身净增 = max(0, 激怒 40 − 当前能量)，且 当前 + 净增 + 20 >= cost；
                //   · 变身也凑不够 ⇒ 老实等（绝不空放变身，那只会白花法力）。
                //   ⚠️ 本服 TBC 的 Shred 是 **60 能量**（spell_template.ManaCost，不是口径里的 42），
                //      Mangle 45、Rip 30、Ferocious Bite 35；所以"差 2 点等两跳"的典型场景
                //      在本服不会出现，规则按上面的通用式落地（见回报里的说明）。
                bool const oneTickEnough = (s.energy + regen >= wantCost);
                int const furorEnergy = int(TP(m, "furor_energy", 40.0));
                int const gain = furorEnergy > s.energy ? furorEnergy - s.energy : 0;
                bool const shiftHelps = gain > 0 && (s.energy + gain + regen >= wantCost);

                if (oneTickEnough)
                    result = HoldWait(m, "energy-tick-wait");   // 下一跳就够：等
                else if (m->drFuror && manaShiftOk && shiftHelps
                    && DrPowerShift(ai, m, s, p))
                    result = TickResult::Acted;
                else
                    // [2026-11-01 站长口径] 登记为有意等资源：没有激怒 / 蓝被 `powershift_min_mana_pct`
                    //   的门挡住 / 变了也不够 —— 一律等自然回能（绝不空放变身，那只会白花法力）。
                    result = HoldWait(m, "energy-wait");

                // `dr_diag=1`：取证"等一跳还是变身"这一判据（2 秒一条，默认关）
                if (TP(m, "dr_diag", 0.0) >= 1.0
                    && (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt, safeNow) >= 2000))
                {
                    m->drDiagAt = safeNow;
                    sLog.outError("[DPSFSM-DRUID-DIAG] %s wheel want=%s cost=%d energy=%d tick=%dms "
                        "oneTick=%d furor=%d gain=%d shiftHelps=%d manaOk=%d manaAfter=%.0f%% shiftGate=%d shifts=%u behind=%d",
                        bot->GetName(), want ? want : "-", wantCost, s.energy, p.remainMs,
                        oneTickEnough ? 1 : 0, m->drFuror ? 1 : 0, gain, shiftHelps ? 1 : 0,
                        manaShiftOk ? 1 : 0, double(manaAfterPct), m->drShiftGate, m->drShifts,
                        (s.target && bot->IsFacingTargetsBack(s.target)) ? 1 : 0);
                }
            }
            else
                result = TickResult::Hold;
        }

        LogTransition(ai, m, s, st);
        DrLogTick(ai, m, s, st, p);
        return result;
    }

    ai::dpsfsm::TickResult TickBalanceFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;

        if (!s.target)
            return TickResult::Decline;

        Player* bot = s.bot;
        DrEnergyPhase p;   // 鸟德不用能量相位，只为共用 DrLogTick 的接口
        p.energy = s.energy;

        // [2026-11-01 实测修] 同野性：坐着的时候核心一律判 SPELL_FAILED_NOT_STANDING(65)。
        //   假人连跑的第 2 轮整轮 0 施法就是这个（诊断行 `res=65`），先站起来再说。
        if (!bot->IsStandState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);

        // [2026-11-01 实测修] **换目标 = 换一场战斗：上一轮残留的读条/引导必须清掉**。
        //   假人连跑时同一只 bot 会被复用，上一轮收尾时若正处在引导（飓风 10 秒）里，
        //   旧 Spell 对象可能还挂在 `CURRENT_CHANNELED_SPELL` 上 ⇒ 本函数会一直早退。
        //   只在"换了目标"时动手（正常战斗里换目标也应当放弃旧目标上的读条）。
        if (s.target->GetObjectGuid() != m->drTarget)
        {
            m->drTarget = s.target->GetObjectGuid();
            m->drEngagedAt = WorldTimer::getMSTime();
            if (s.casting)
                bot->InterruptNonMeleeSpells(false);
        }

        if (s.casting)
        {
            // 新目标刚清过读条还残留（或者这一轮确实在读条）：本 tick 不插技能。
            // `dr_diag=1` 时留痕，便于区分"正常读条"和"卡死的读条"。
            if (TP(m, "dr_diag", 0.0) >= 1.0
                && (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt,
                    WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1) >= 2000))
            {
                m->drDiagAt = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                Spell* gen = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                Spell* chn = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                sLog.outError("[DPSFSM-DRUID-DIAG] %s balance casting=1 generic=%u channel=%u mana=%.0f casts=%u",
                    bot->GetName(), gen && gen->m_spellInfo ? gen->m_spellInfo->Id : 0,
                    chn && chn->m_spellInfo ? chn->m_spellInfo->Id : 0, s.power, m->castCount);
            }
            return TickResult::Acted;
        }

        // ---- Prep：枭兽形态（没这个天赋的 bot 就在法师形态打，循环照旧） ----
        if (SpellId(ai, bot, m, "moonkin form", false) && bot->GetShapeshiftForm() != FORM_MOONKIN)
        {
            // [2026-11-02 站长口径·**不许兜底**] 原"连续 3 次放不出 ⇒ 改按人形循环"已撤销：
            //   放不出来就**每 tick 继续试**，并每 10 秒打一条 `[DPSFSM-PREP-FAIL]`（带 fails/
            //   id/ready/can/res/form/mana/auras 的根因判据）。这一 tick 不占 GCD ⇒ 继续按人形
            //   循环输出（月火/虫群/星火都不依赖形态），下一 tick 仍会再试 —— 不静默降级、不藏问题。
            bool const ok = TryCastSelf(ai, m, s, "moonkin form");
            if (ok)
            {
                m->drFormFails = 0;
                PrepNoteOk(m, "moonkin form");
                LogTransition(ai, m, s, State::Prep);
                DrLogTick(ai, m, s, State::Prep, p);
                return TickResult::Acted;
            }
            if (PrepFailureTransient(ai, bot, SpellId(ai, bot, m, "moonkin form", false)))
            {
                // 瞬时未就绪（实测与暗牧同一个 res=63）：下一 tick 重试，不当作故障
                m->drFormFails = 0;
            }
            else
            {
                ++m->drFormFails;
                PrepLogCastFail(ai, m, s, "moonkin form", m->drFormFails, State::Prep);
            }
            LogTransition(ai, m, s, State::Prep);
            DrLogTick(ai, m, s, State::Prep, p);
            // 不 return：落到下面的正常循环（人形照打）
        }

        ThreatLevel const threat = EvalThreat(m, s);
        int const refresh = int(TP(m, "refresh_dot", 1500.0));
        bool const reach = RangedDistance(s) <= partypos::RangedRotationRange(s.bot, 30.0f);
        bool const burstWindow = (s.targetHp <= float(TP(m, "burst_hp", 20.0)));

        State st = State::Maintain;
        if (!reach)
            st = State::Approach;
        else if (s.power < float(TP(m, "recover_power", 10.0)))
            st = State::Recover;
        else if (AoeCount30(s, m) >= AoEPack(m))
            st = State::Aoe;
        else if (burstWindow && threat != ThreatLevel::Wait)
            st = State::Burst;

        TickResult result = TickResult::Decline;
        switch (st)
        {
            case State::Approach:
                result = TickResult::Decline;   // 走位归引擎
                break;

            case State::Recover:
                if (UseManaPotion(m, s))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "shoot" }))
                    result = TickResult::Acted;
                else
                    result = TickResult::Hold;
                break;

            case State::Aoe:
                // 先铺两个瞬发 DoT（目标身上），再引导飓风 —— 位置技必须走 TryCastAt 的完整校验
                if (TargetAuraRemain(ai, bot, m, "moonfire", s.target) < refresh
                    && TryCast(ai, m, s, "moonfire", nullptr))
                    result = TickResult::Acted;
                else if (TargetAuraRemain(ai, bot, m, "insect swarm", s.target) < refresh
                    && TryCast(ai, m, s, "insect swarm", nullptr))
                    result = TickResult::Acted;
                else if (TryCastAt(ai, m, s, "hurricane",
                    s.target->GetPositionX(), s.target->GetPositionY(), s.target->GetPositionZ()))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "starfire" }))
                    result = TickResult::Acted;
                else
                    result = TickResult::Hold;
                break;

            case State::Burst:
                if (UseTrinket(ai, m, s))
                {
                    result = TickResult::Acted;
                    break;
                }
                if (CastFirst(ai, m, s, { "force of nature" }))
                {
                    result = TickResult::Acted;
                    break;
                }
                // 落回单体循环（不 break 出 switch 的写法：与上面两段同构）
                if (TargetAuraRemain(ai, bot, m, "moonfire", s.target) < refresh
                    && TryCast(ai, m, s, "moonfire", nullptr))
                    result = TickResult::Acted;
                else if (TargetAuraRemain(ai, bot, m, "insect swarm", s.target) < refresh
                    && TryCast(ai, m, s, "insect swarm", nullptr))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "starfire" }))
                    result = TickResult::Acted;
                else
                    result = TickResult::Hold;
                break;

            case State::Maintain:
            case State::Idle:
            default:
                // 月火 → 虫群 → 填充：starfire 读条长；移动中 / 蓝紧时改 wrath（读条短）
                if (TargetAuraRemain(ai, bot, m, "moonfire", s.target) < refresh
                    && TryCast(ai, m, s, "moonfire", nullptr))
                    result = TickResult::Acted;
                else if (TargetAuraRemain(ai, bot, m, "insect swarm", s.target) < refresh
                    && TryCast(ai, m, s, "insect swarm", nullptr))
                    result = TickResult::Acted;
                else if (s.moving && CastFirst(ai, m, s, { "wrath" }))
                    result = TickResult::Acted;
                else if (s.power < float(TP(m, "wrath_mana", 30.0))
                    && CastFirst(ai, m, s, { "wrath" }))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "starfire" }))
                    result = TickResult::Acted;
                else if (CastFirst(ai, m, s, { "wrath" }))
                    result = TickResult::Acted;
                else
                    result = TickResult::Hold;
                break;
        }

        LogTransition(ai, m, s, st);
        DrLogTick(ai, m, s, st, p);

        // [2026-11-01 实测取证] `dr_diag=1`：当这一 tick **什么都没放出去**时，把"为什么"留痕。
        //   背景：假人连跑时出现过整轮 45 秒 casts=0/dps=0（victim、距离、蓝量、存活全部正常），
        //   而 `TryCast` 内部不暴露结果码 ⇒ 这里用 `CanCastSpell` 再问一次，只为日志、不改行为。
        if (result != TickResult::Acted && TP(m, "dr_diag", 0.0) >= 1.0)
        {
            uint32 const nowMsD = WorldTimer::getMSTime();
            uint32 const safeNowD = nowMsD ? nowMsD : 1;
            if (!m->drDiagAt || WorldTimer::getMSTimeDiff(m->drDiagAt, safeNowD) >= 2000)
            {
                m->drDiagAt = safeNowD;
                uint32 const sf = SpellId(ai, bot, m, "starfire", false);
                uint32 const mf = SpellId(ai, bot, m, "moonfire", false);
                SpellCastResult cr = SPELL_FAILED_DONT_REPORT;
                bool const can = ai->CanCastSpell(sf, s.target, 0, true, nullptr, false, false, false, &cr);
                sLog.outError("[DPSFSM-DRUID-DIAG] %s balance no-cast state=%s sf=%u has=%d ready=%d gcd=%d "
                    "can=%d res=%d mf=%u mfReady=%d mana=%.0f casting=%d dist=%.1f",
                    bot->GetName(), StateName(st), sf, (sf && bot->HasSpell(sf)) ? 1 : 0,
                    (sf && Ready(bot, sf)) ? 1 : 0, (sf && GcdActive(bot, sf)) ? 1 : 0,
                    can ? 1 : 0, int(cr), mf, (mf && Ready(bot, mf)) ? 1 : 0,
                    s.power, s.casting ? 1 : 0, s.dist);
            }
        }
        return result;
    }
    ai::dpsfsm::TickResult TickDruidFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;
        if (m->spec == Spec::Feral)
            return TickFeralFsm(ai, m, s);
        if (m->spec == Spec::Balance)
            return TickBalanceFsm(ai, m, s);
        return TickResult::Decline;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **HealCore —— 四治疗共用的一套治疗状态机**
    // --------------------------------------------------------------------------
    //   状态：Idle → Prep(自身 buff) → Dispel(分配的驱散，最高优先) → Emergency → Tank
    //         → Raid(团队) → Recover(蓝 < recover_mana 只放最省的)
    //   治疗职业（神圣牧/戒律牧/神圣骑/恢复萨/恢复德）**只差一张配置表**：`HealCfgFor()`。
    //   [2026-11-05 站长口径] 五张表都已填齐：戒律牧是**独立**的 `kHealPriestDisc`
    //   （不是映射成神牧那张），战斗中由本状态机接管、真实产生治疗。
    //
    //   三条站长口径在这里落地：
    //   ① **预读**：用目标最近 `heal_rate_window_ms`(3000) 的**受伤速率**外推
    //      `预计落地血量 = hp - rate × 读条`；落地时会低于阈值 ⇒ **现在起手**。
    //      读不到速率（窗口没满/一直没掉血）⇒ 退化成"掉血才加"（逐 tick 比阈值）。
    //   ② **治疗术降级（rank）**：按缺口选"能覆盖缺口的**最小**等级"往上试
    //      （缺口 = 目标血量 - 目标血量目标值；`rank_safety` < 1 表示理论值先打折再比，
    //      默认 1.0 = 不打折）。用 `SpellIdAtRank` + 每等级的**实际**治疗量
    //      （`EffectBasePoints × 系数 + 治疗强度`，见 HealTheory()）。
    //   ③ **救急**：目标 < `emergency_hp`(35%) ⇒ 先交大 CD（守护之魂/痛苦压制，若学会），不省蓝。
    //
    //   ⚠️ 本服给战士坦克套盾**不会断怒气**（核心自定义行为，DESIGN_dps_fsm_graphs.md §12），
    //      所以 `power word: shield` 在坦克身上可以正常用，不需要回避。
    // ==========================================================================
    struct HealCfg
    {
        // ---- 通用项（神圣牧按下表原样填，行为一个字节不变）----
        char const* tag = "-";            // 专精名（日志用）
        char const* renew = nullptr;      // 常驻 HoT
        char const* bigHeal = nullptr;    // 大治疗（按 rank 降级/升级的那一个）
        char const* flashHeal = nullptr;  // 救急
        char const* shield = nullptr;     // 盾（可空）
        char const* groupHeal = nullptr;  // 群体治疗（小队集中掉血）
        char const* groupHeal2 = nullptr; // 第二个群体治疗（可空）
        char const* linkHeal = nullptr;   // 自己与队友同时告急（可空）
        char const* dispelMagic = nullptr; // 驱散魔法（可空）
        char const* cureDisease = nullptr; // 驱散疾病（可空）
        char const* emergencyA = nullptr; // 大 CD（守护之魂 / 痛苦压制，可空）
        char const* emergencyB = nullptr;
        // [2026-11-05][DISC] **愈合祷言的专用槽**：它是"持续中等承伤"的预铺牌（下次受伤才治疗），
        //   语义与 `emergencyB`（<emergency_hp 才出手的救急槽）不同 ⇒ 不塞进救急槽抢即时治疗。
        //   只有 `kHealPriestDisc` 填它，消费者在 `TickHealDiscLead`（K5）。
        char const* pom = nullptr;
        char const* selfBuffA = nullptr;  // 自身 buff（心灵之火）
        char const* selfBuffB = nullptr;  // 团队 buff（真言术：韧）
        // ---- [2026-11-01 站长口径] 另外三个治疗带来的差异项 ----
        //   这组字段的默认值 = "神圣牧没有这些能力"，所以神牧那一行照旧不用填。
        char const* curePoison = nullptr;      // 驱散中毒（奶萨 cure poison / 奶骑 cleanse / 奶德 abolish poison）
        char const* filler = nullptr;          // 常规填充（省蓝小治疗）：**缺口小**的时候用它
        int  fillerRank = 0;                   // filler 用第几级（0 = 最高级；奶骑闪现取 6 级）
        double fillerDeficitPct = 20.0;        // 缺口 < 最大血量的这个百分比 ⇒ 用 filler 而不是 bigHeal
        char const* instantHeal = nullptr;     // 唯一瞬发直接治疗（奶骑 holy shock）
        char const* tankHot = nullptr;         // 坦克常驻 HoT/护盾（奶萨 earth shield / 奶德 lifebloom）
        int  tankHotStack = 1;                 // 坦克 HoT 想要的层数（奶德三花 = 3）
        char const* selfHot = nullptr;         // 自己身上的常驻（奶萨 water shield）
        char const* graceAura = nullptr;       // 必须维持的自身增益（奶骑 light's grace）
        int  graceRefreshRank = 0;             // 用第几级 bigHeal 刷它（奶骑 4 级圣光术）
        char const* chainHeal = nullptr;       // 治疗链（奶萨；队伍里受伤人数 ≥ chain_heal_count 就它）
        char const* hotFill = nullptr;         // HoT 填充（奶德 低等级 regrowth，与满级 HoT 共存）
        int  hotFillRank = 0;
        char const* finisher = nullptr;        // 兑现 HoT 的瞬抬（奶德 swiftmend）
        char const* bigCdInstant = nullptr;    // 大救急的前置瞬发（奶德 nature's swiftness）
        char const* bigCdHeal = nullptr;       // 大救急的治疗本体（奶德 healing touch）
        char const* groupChannel = nullptr;    // 引导式团疗（奶德 tranquility）
        char const* selfDraw = nullptr;        // 回蓝（奶德 innervate，给自己）
        char const* form = nullptr;            // 形态维护（奶德 tree of life）
        uint8 formId = 0;                      // 形态编号（FORM_TREE）
        bool hotModel = false;                 // true ⇒ **HoT 模型**：判据换"剩余时间 + 受伤速率"，不用预读
        // [2026-11-05][DISC] **戒律牧专属生存层开关**（TickHealDiscLead）。
        //   只有 kHealPriestDisc 置 true；其余四张表保持 false ⇒ 共享骨架的判据/顺序一个字节不变。
        //   用途：自救（把自己纳入病人）、预计致死优先于 buff/驱散、PS/盾的**高承伤预判**、
        //   愈合祷言的**中等承伤**专用消费、联结治疗前置、祷言不要求自己受伤、强效优先于 renew。
        bool disc = false;
        bool totems = false;                   // 维护图腾（复用萨满 DPS 侧的 ShTotemNeed 子系统）
        bool hwStack = false;                  // 治疗之道叠层（奶萨：低等级治疗波快速叠满 3 层）
        // [2026-11-17 站长口径] 奶骑专属：给**坦克**挂的减伤祝福（牺牲祝福）。
        //   空 = 不做（其它四个治疗职业保持原行为）。
        char const* sacrifice = nullptr;
    };

    // [2026-11-01 站长口径] 神圣牧配置表（**原样不动**，C++20 指代初始化只是为了加字段不再动它）。
    static HealCfg const kHealPriestHoly =
    {
        .tag = "holy priest",
        .renew = "renew",                    // 坦克：renew 常驻
        .bigHeal = "greater heal",           // 坦克：低级维持 → 预判尖刺用高级（rank 由缺口选）
        .flashHeal = "flash heal",           // 濒死
        .shield = "power word: shield",      // 濒死（本服不断怒气，可正常用）
        .groupHeal = "prayer of healing",    // 小队集中掉血
        .groupHeal2 = "circle of healing",   // 若学会（41 点天赋，没点就解析成 0，自动跳过）
        .linkHeal = "binding heal",          // 自己与队友同时告急
        .dispelMagic = "dispel magic",
        .cureDisease = "cure disease",
        .emergencyA = "guardian spirit",     // 大 CD（天赋，没学会就算了）
        .emergencyB = "pain suppression",    // 戒律系顺带学会也能用（神圣牧一般不点，解析 0 即跳过）
        .selfBuffA = "inner fire",
        .selfBuffB = "power word: fortitude",
    };

    // [2026-11-05 站长口径] **戒律牧（Discipline Priest）：独立完整治疗表**
    //   站长口径原文：戒律牧**不再**"没有配置表 ⇒ TickHealFsm 第一行 Return Decline"，
    //   由本状态机**真正接管**；且**不映射到 kHealPriestHoly**（神牧那张是按
    //   守护之魂/治疗之环/联结治疗组织的，戒律牧没有这些牌）。
    //   技能全部取**本服 TBC 真实名字**，依据是 `DisciplinePriestStrategy`（`#ifdef MANGOSBOT_ONE`）
    //   已注册的 trigger/action（不是从常识臆造）：
    //     protect party member → pain suppression；critical → power word: shield + flash heal；
    //     low → power word: shield + greater heal；medium → greater heal；
    //     almost full → renew；binding heal；Aoe → prayer of mending + prayer of healing。
    //   ⚠ 与神牧的差异全在**表**里，`TickHealFsm`/`HealOneTarget`/`HealTryDispel`/`HealPrep`
    //     的判据一行都没动（其它四张表行为不变）。
    //   ⚠ 不填的字段（骨架不支持，别当已支持）：
    //     · `filler`：本服戒律牧没有"省蓝小治疗"这张牌（`flash heal` 是最差 HPM，
    //       低等级 `heal` 在戒律牧策略里没有注册）⇒ 小缺口仍走 `greater heal` 的 rank 降级
    //       （`HealOneTarget` 的默认路径，反而最省蓝）。
    //     · `power infusion`：现有字段里没有"给队友的爆发增益"槽位；`emergencyB` 是
    //       <`emergency_hp` 才出手的**救急治疗**槽，把 3 分钟 CD 的 PI 塞进去等于在最贵的
    //       时刻交一张不治疗的牌 ⇒ 记录为限制，不硬塞。
    //     · `tankHot`：`HealEarthShieldLeft()` 只认大地之盾的固定 id（974/32593/32594），
    //       牧师恒读到 0 ⇒ 会每 5 秒重挂一次，故保持 nullptr。
    static HealCfg const kHealPriestDisc =
    {
        .tag = "discipline priest",
        .renew = "renew",                    // almost full / 主坦常驻 HoT
        .bigHeal = "greater heal",           // 主治疗（rank 由缺口选：小缺口低级、尖刺高级）
        .flashHeal = "flash heal",           // 救急直接治疗
        .shield = "power word: shield",      // 戒律牧招牌（本服坦克套盾不断怒气）
        .groupHeal = "prayer of healing",    // 小队集中掉血
        .linkHeal = "binding heal",          // 自己与队友同时告急
        .dispelMagic = "dispel magic",
        .cureDisease = "cure disease",
        .emergencyA = "pain suppression",    // 戒律系招牌大 CD（对应神牧的 guardian spirit）
        // [2026-11-05][DISC] 愈合祷言从 `emergencyB` 挪到专用槽 `pom`：塞在救急槽里会在
        //   <emergency_hp 的那一刻先放一张"下次受伤才治疗"的牌，抢走盾/快速治疗的即时救命手。
        //   现在它在 TickHealDiscLead 的 K5：持续中等承伤、有弹跳机会时才铺。
        .pom = "prayer of mending",
        .selfBuffA = "inner fire",
        .selfBuffB = "power word: fortitude",
        .disc = true,                        // [2026-11-05][DISC] 打开戒律牧专属生存层
    };

    // [2026-11-01 站长口径] **神圣骑（Holy Paladin）：光之优雅为轴的预读单刷**
    //   · 光之优雅（圣光术 2.5s→2.0s）必须不断档 ⇒ 缺口小时用**低等级圣光术（4 级）**去刷它
    //     （判据在 HealOneTarget 里：缺口小 ⇒ 本来要走 filler，此时若 graceAura 将掉就改放 4 级圣光术，
    //      这一发既补了缺口又续了 buff，绝不为了续 buff 在满血坦克身上空刷）；
    //   · 常规填充 = 6 级闪现（蓝耗极低）；大缺口 = 预读高级圣光术（rank 由缺口选）；
    //   · 救急/移动 = 神圣震击（唯一瞬发直接治疗）；驱散 = 清洁（魔法/毒/疾病一个法术全包）；
    //   · **几乎没有群疗** ⇒ groupHeal/groupHeal2 都留空，Raid 状态只做"闪现/震击"级别的有限支援。
    static HealCfg const kHealPaladinHoly =
    {
        .tag = "holy paladin",
        .bigHeal = "holy light",             // 大缺口：预读高级圣光术
        .flashHeal = "holy shock",           // 救急/移动：唯一瞬发
        .dispelMagic = "cleanse",            // 清洁：魔法
        .cureDisease = "cleanse",            // 清洁：疾病
        .selfBuffA = "blessing of wisdom",
        .selfBuffB = "devotion aura",
        .curePoison = "cleanse",             // 清洁：中毒
        .filler = "flash of light",          // 常规填充 6 级闪现
        .fillerRank = 6,
        .fillerDeficitPct = 18.0,
        .instantHeal = "holy shock",
        .graceAura = "light's grace",
        .graceRefreshRank = 4,               // 缺口小时用 4 级圣光术刷新光之优雅
        // [2026-11-17 站长口径] 有人 OT / 换坦时，把坦克承受的伤害分一部分给自己。
        .sacrifice = "blessing of sacrifice",
    };

    // [2026-11-01 站长口径] **恢复萨（Restoration Shaman）：治疗链为核心**
    //   · 主技能 chain heal：队伍里受伤人数 ≥ `chain_heal_count`(2) 时用它（简化版的"串最多目标"）；
    //     链子不好用时：次级治疗波（1.5s）抢缺口 → 治疗波（2.5s）集中刷坦克；
    //   · 治疗之道：低等级治疗波快速叠满 3 层（`hw_stack_enabled`，默认 1）；
    //   · 水盾**必须常驻自己**（主要回蓝）／大地之盾给主坦；
    //   · 图腾复用 DPS 侧子系统（ShTotemNeed / ShCastTotem / ShTickTotems），**不重新记账**；
    //   · 驱散：cure poison / cure disease。
    static HealCfg const kHealShamanResto =
    {
        .tag = "resto shaman",
        .bigHeal = "healing wave",           // 集中刷坦克（2.5s）
        .flashHeal = "lesser healing wave",  // 1.5s 抢缺口
        .cureDisease = "cure disease",
        .curePoison = "cure poison",
        .filler = "lesser healing wave",
        .fillerDeficitPct = 30.0,
        .tankHot = "earth shield",           // 大地之盾给主坦
        .tankHotStack = 1,
        .selfHot = "water shield",           // 水盾常驻自己
        .chainHeal = "chain heal",
        .totems = true,
        .hwStack = true,
    };

    // [2026-11-01 站长口径] **恢复德（Restoration Druid）：HoT 模型，不用预读**
    //   · 三层生命绽放（lifebloom）是**绝对轴心**：`tankHotStack = 3`，只在"层数不足 / 剩余不足"时补，
    //     补花之间留 4.5~5.5 秒自由 GCD（每 1 秒跳一次、持续 7 秒）；
    //   · 优先级：三层花不断档 > 回春 > 愈合的 HoT；GCD 冲突时先保花；
    //   · 树形态不能放治疗之触 ⇒ 中等伤害用**低等级 regrowth** 填充（低等级 HoT 不覆盖满级 HoT）；
    //   · 救急只有两张牌：swiftmend（兑现在跳的 HoT）／自然迅捷 + 治疗之触（临时切出树形态）；
    //   · 宁静 = 可预见的持续团队伤害窗口；激活**给自己**（约 15% 蓝就开）；
    //   · ⚠ 本库没有德鲁伊"野性成长"（TBC 不存在），这里也不写。
    static HealCfg const kHealDruidResto =
    {
        .tag = "resto druid",
        .renew = "rejuvenation",             // 优先级第 2
        .bigHeal = "healing touch",          // 只在大救急（自然迅捷）里用
        .flashHeal = "swiftmend",            // 救急：兑现目标身上在跳的 HoT
        .curePoison = "abolish poison",
        .tankHot = "lifebloom",              // 坦克三花
        .tankHotStack = 3,
        .hotFill = "regrowth",               // 树形态下的中等伤害填充
        .hotFillRank = 6,                    // 低等级 HoT 与满级 HoT 共存
        .finisher = "swiftmend",
        .bigCdInstant = "nature's swiftness",
        .bigCdHeal = "healing touch",
        .groupChannel = "tranquility",
        .selfDraw = "innervate",
        .form = "tree of life",              // ⚠ DB 名是 "Tree of Life"（不是 "... Form"），见 spell_template
        .formId = FORM_TREE,
        .hotModel = true,
    };

    // 专精 → 配置表。**判职业**：`Spec::Holy` 同时是"圣骑士·神圣"和"牧师·神圣"，
    //   `Spec::Restoration` 同时是"萨满·恢复"和"德鲁伊·恢复" —— 只看 spec 会把两张不同的
    //   技能表塞错人（解析全 0 ⇒ 整场空转）。
    //   [2026-11-05 站长口径] **戒律牧有自己的表**（`kHealPriestDisc`），由 FSM 接管；
    //   原先"戒律牧照旧不给表 ⇒ Decline"的口径**作废**（那会把戒律牧整场交回 legacy）。
    static HealCfg const* HealCfgFor(uint32 cls, Spec spec)
    {
        if (cls == CLASS_PRIEST && spec == Spec::Holy)
            return &kHealPriestHoly;
        if (cls == CLASS_PRIEST && spec == Spec::Discipline)
            return &kHealPriestDisc;
        if (cls == CLASS_PALADIN && spec == Spec::Holy)
            return &kHealPaladinHoly;
        if (cls == CLASS_SHAMAN && spec == Spec::Restoration)
            return &kHealShamanResto;
        if (cls == CLASS_DRUID && spec == Spec::Restoration)
            return &kHealDruidResto;
        return nullptr;
    }

    // [2026-11-01 站长口径] **光之优雅（圣骑）的剩余时间**。
    //   坑：这个 buff 是天赋（31833/31835/31836，duration = -1 的被动光环）**proc 出来**的
    //   31834，而 `spell_chain` 里没有 31834 那几行 ⇒ `TargetAuraRemain("light's grace")`
    //   只能看到天赋被动光环（永久 = 999999），永远判成"不用刷"。
    //   这里按固定 id 直接读 buff 的剩余；永久光环（天赋被动）一律跳过。
    static int HealGraceLeft(Player* bot)
    {
        if (!bot)
            return 0;
        static uint32 const kIds[] = { 31834, 31835, 31836, 31833 };
        int best = 0;
        for (uint32 id : kIds)
        {
            SpellAuraHolder* h = bot->GetSpellAuraHolder(id);
            if (!h)
                continue;
            int const d = h->GetAuraDuration();
            if (d < 0)                 // 天赋被动光环（永久）不是"光之优雅"本体
                continue;
            if (d > best)
                best = d;
        }
        return best;
    }

    // [2026-11-01 站长口径] **治疗之道（奶萨）的层数**。
    //   坑：天赋 29206/29205/29202（Rank 1/2/3）只有 `ADD_TARGET_TRIGGER`，真正挂在**目标**身上的
    //   那个 buff 是 **29203**，而 29203 的 `SpellFamilyName = 0` ⇒ 它和天赋不在同一条法术链上
    //   ⇒ `AuraStacks("healing way", 坦克)` 恒 0，"叠满 3 层"永远判不成立（实测 45 秒里
    //   1 级治疗波被连放 18~21 次，HPS 只有 70~151）。这里按固定 id 读层数。
    static int HealHealingWayStacks(Unit* u)
    {
        if (!u)
            return 0;
        return int(u->GetAuraCount(29203));
    }

    // [2026-11-01 站长口径] **大地之盾（奶萨）在不在主坦身上**：按固定 id 读，不靠法术链。
    //   理由与治疗之道/光之优雅同一类：`TargetAuraRemain("earth shield", 坦克)` 依赖
    //   `SpellId()` 解析出的那条链，一旦链上少了某一级（本服 `spell_chain` 里 earth shield
    //   没有行，只能靠技能书兜底），就会报"没有盾" ⇒ **每个 GCD 都在重挂盾**
    //   （实测有一轮 45 秒挂了 23 次大地之盾：主坦 70%、有效治疗 30、FSM 只记账 1 次）。
    //   三个 rank 全探一遍，取最大剩余。
    static int HealEarthShieldLeft(Unit* u)
    {
        if (!u)
            return 0;
        static uint32 const kIds[] = { 974, 32593, 32594 };
        int best = 0;
        for (uint32 id : kIds)
        {
            SpellAuraHolder* h = u->GetSpellAuraHolder(id);
            if (!h)
                continue;
            int const d = h->GetAuraDuration();
            int const remain = d < 0 ? 999999 : d;
            if (remain > best)
                best = remain;
        }
        return best;
    }

    // 一个"病人"的现场读数（HealCollectTargets 填）
    struct HealTgt
    {
        Unit* u = nullptr;
        float hpPct = 0.0f;
        uint32 hp = 0;
        uint32 maxHp = 0;
        float rate = 0.0f;      // 最近窗口的受伤速率（HP 点/秒；0 = 读不到 ⇒ 退化"掉血才加"）
        bool tank = false;      // 是不是"分配的主坦"
    };

    static uint32 HealSafeNow()
    {
        uint32 const ms = WorldTimer::getMSTime();
        return ms ? ms : 1;
    }

    // 受伤速率：窗口内累计真实承伤事件，不用净血量差，因此采样间掉血后被治疗也不会被抹掉。
    //   窗口走满 `windowMs` 结算一次，得到 HP 点/秒；窗口没满沿用上次结算值。
    static float HealSampleRate(BotMem* m, Unit* u, uint32 now, uint32 windowMs)
    {
        if (!u || u->GetTypeId() != TYPEID_PLAYER)
            return 0.0f;
        uint32 const guid = u->GetGUIDLow();
        HealWatch& w = m->healWatch[guid];
        uint64 const damageTaken = static_cast<Player*>(u)->damageTakenTotal;
        if (!w.prevAt)
        {
            w.prevAt = now;
            w.winStart = now;
            w.prevDamageTaken = damageTaken;
            return 0.0f;
        }
        if (damageTaken >= w.prevDamageTaken)
            w.dmgAcc += damageTaken - w.prevDamageTaken;
        else
        {
            // Counter reset after relog/reinitialization: restart this window without a false negative delta.
            w.dmgAcc = 0;
            w.rate = 0.0f;
            w.winStart = now;
        }
        w.prevDamageTaken = damageTaken;
        w.prevAt = now;
        uint32 const span = WorldTimer::getMSTimeDiff(w.winStart, now);
        if (windowMs && span >= windowMs)
        {
            // [2026-11-08] 用**单调承伤计数**的增量算速率；治疗不回退计数器，
            //   所以"样本之间被打掉、又被奶回满"不会把速率抹成 0。纯策略在
            //   DpsFsmPolicy.h → RateFromDamageDelta()，离线测试直接跑同一份实现。
            w.rate = ai::dpsfsm::policy::RateFromDamageDelta(w.dmgAcc, span);
            w.dmgAcc = 0;
            w.winStart = now;
        }
        return w.rate;
    }

    // 一个法术对**这个目标**的理论治疗量：EffectBasePoints × 系数 + 治疗强度。
    //   系数口径与核心 `Spell::EffectHeal` 一致：`CalculateSimpleValue()`（= BasePoints + BaseDice）
    //   加 `EffectRealPointsPerLevel × 施法者等级`，再走 `SpellHealingBonusDone`（含治疗强度/天赋）。
    //   ⚠️ 这只是**理论值**：暴击、过疗、减益（降低受到治疗）都不在里面 ——
    //      `[DPSFSM-HEAL]` 的 eff 才是落地后的估算有效量。
    static int32 HealTheory(Player* bot, Unit* tgt, uint32 spellId)
    {
        SpellEntry const* entry = spellId ? sServerFacade.LookupSpellInfo(spellId) : nullptr;
        if (!entry || !bot || !tgt)
            return 0;
        int32 total = 0;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            // 直接治疗（神圣牧的强效/快速/治疗祷言）
            if (entry->Effect[i] == SPELL_EFFECT_HEAL || entry->Effect[i] == SPELL_EFFECT_HEAL_MECHANICAL)
            {
                int32 base = entry->CalculateSimpleValue(SpellEffectIndex(i));
                base += int32(entry->EffectRealPointsPerLevel[i] * float(bot->GetLevel()));
                if (base <= 0)
                    continue;
                total += int32(bot->SpellHealingBonusDone(tgt, entry, SpellEffectIndex(i), base, HEAL));
                continue;
            }
            // HoT（神圣牧的恢复）：理论量 = 每跳 × 跳数（duration / amplitude）。
            //   ⚠️ 它**不是**落地瞬间的治疗量，而是整条 HoT 的累计值 —— 所以 `over`（溢出）
            //      对 HoT 只是粗略估计（HoF 会被后续治疗顶掉一部分），日志里按技能名可分辨。
            if (entry->Effect[i] == SPELL_EFFECT_APPLY_AURA
                && entry->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL)
            {
                int32 base = entry->CalculateSimpleValue(SpellEffectIndex(i));
                base += int32(entry->EffectRealPointsPerLevel[i] * float(bot->GetLevel()));
                if (base <= 0)
                    continue;
                int32 const perTick = int32(bot->SpellHealingBonusDone(tgt, entry, SpellEffectIndex(i), base, HEAL));
                int32 const amplitude = int32(entry->EffectAmplitude[i]);
                int32 const duration = int32(::GetSpellDuration(entry));
                int32 ticks = 1;
                if (amplitude > 0 && duration > 0)
                    ticks = duration / amplitude;
                if (ticks < 1)
                    ticks = 1;
                total += perTick * ticks;
            }
        }
        return total;
    }

    // 按缺口挑 rank：**能覆盖缺口的最小等级**往上试。
    //   `safety` < 1 = 理论值先打折再比（更保守，宁可高一档）。
    //   没有一档覆盖得住（缺口比满级还大）⇒ 直接用最高 rank。
    static uint32 HealPickRank(PlayerbotAI* ai, BotMem* m, Unit* tgt, char const* name,
                               int32 deficit, double safety, int32* outTheory, bool affordableOnly = false)
    {
        uint32 const top = SpellId(ai, ai->GetBot(), m, name, false);
        if (!top)
            return 0;
        if (deficit <= 0)
            return 0;

        SpellChainNode const* node = sSpellMgr.GetSpellChainNode(top);
        uint32 const topRank = node ? uint32(node->rank) : 1u;
        if (topRank <= 1)
        {
            if (outTheory)
                *outTheory = HealTheory(ai->GetBot(), tgt, top);
            return top;
        }

        double const safetyMul = (safety > 0.05 && safety <= 1.0) ? safety : 1.0;
        uint32 bestId = affordableOnly ? 0 : top;
        int32 bestTheory = 0;
        for (uint32 rank = 1; rank <= topRank; ++rank)
        {
            uint32 const id = SpellIdAtRank(ai, m, name, rank, false);
            if (!id)
                continue;
            if (affordableOnly)
            {
                SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
                if (!spell || Spell::CalculatePowerCost(spell, ai->GetBot()) > ai->GetBot()->GetPower(POWER_MANA))
                    continue;
            }
            int32 const theory = HealTheory(ai->GetBot(), tgt, id);
            if (theory <= 0)
                continue;
            if (double(theory) * safetyMul >= double(deficit))
            {
                if (outTheory)
                    *outTheory = theory;
                return id;          // 最小能覆盖的那一档
            }
            bestId = id;
            bestTheory = theory;    // 一直没覆盖住 ⇒ 记住最高档
        }
        if (outTheory)
            *outTheory = bestTheory;
        return bestId;
    }

    // 按**具体 id** 施法（rank 选出来的是 id，不是名字）。
    //   ⚠️ 为什么不复用 `CastChecked()`：那个入口只收名字、一律顶到最高 rank，
    //      而"治疗术降级"要的正是**低级**强效治疗术。失败退避/朝向/记录口径与 CastChecked 一致。
    static bool HealCastId(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 id, char const* name, Unit* target)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        if (!id || !Ready(s.bot, id))
            return false;
        time_t const now = time(nullptr);
        auto it = m->failUntil.find(id);
        if (it != m->failUntil.end() && now < it->second)
            return false;

        Unit* tgt = target ? target : s.bot;
        // Direct party-heal casts bypass CastSpellBody's movement handling.
        // Clear a stale Follow/Chase generator before starting a hard cast;
        // otherwise it can resume movement and cancel the heal immediately.
        SpellEntry const* healEntry = sServerFacade.LookupSpellInfo(id);
        if (healEntry && GetSpellCastTime(healEntry, s.bot) > 0)
        {
            MovementGeneratorType const movement = s.bot->GetMotionMaster()->GetCurrentMovementGeneratorType();
            if (movement == FOLLOW_MOTION_TYPE || movement == CHASE_MOTION_TYPE)
                ai->StopMoving();
            else if (s.bot->IsMoving())
                return false; // Point/jump movement may be emergency avoidance: never cancel it to heal.
        }
        if (tgt != s.bot)
            ai::dpsfsm::FaceForCombat(s.bot, tgt);   // 核心的 CastSpellBody 会因"背对"先转向再放弃这一手

        SpellCastResult res = SPELL_FAILED_DONT_REPORT;
        bool canCast = ai->CanCastSpell(id, tgt, 0, false, nullptr, false, false, false, &res);
        if (s.bot->getClass() == CLASS_PRIEST && s.bot->IsInCombat() && s.power <= 60.0f
            && healEntry && (canCast || res == SPELL_FAILED_NO_POWER))
        {
            uint32 constexpr innerFocus = 14751;
            uint32 const cost = Spell::CalculatePowerCost(healEntry, s.bot);
            if (cost && (cost >= 300 || res == SPELL_FAILED_NO_POWER)
                && !s.bot->HasAura(innerFocus) && Ready(s.bot, innerFocus)
                && FsmCast(s.bot, __func__, s.bot, innerFocus, uint32(TRIGGERED_NONE)) == SPELL_CAST_OK)
            {
                ++m->castCount;
                m->lastOk[innerFocus] = now;
                PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), innerFocus);
                canCast = ai->CanCastSpell(id, tgt, 0, false, nullptr, false, false, false, &res);
                if (!canCast)
                {
                    m->lastCastId = innerFocus;
                    m->castThisTick = true;
                }
            }
        }
        if (!canCast)
        {
            bool const selfFix = (res == SPELL_FAILED_TARGET_FRIENDLY)
                || (res == SPELL_FAILED_TARGET_ENEMY && tgt != s.bot);
            if (selfFix)
            {
                SpellCastResult const r2 = FsmCast(s.bot, __func__, s.bot, id, uint32(TRIGGERED_NONE));
                if (r2 == SPELL_CAST_OK)
                {
                    ++m->castCount;
                    m->lastOk[id] = now;
                    m->lastCastId = id;
                    m->castThisTick = true;
                    PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
                    return true;
                }
                res = r2;
            }
            bool const waiting = (res == SPELL_FAILED_NO_POWER || res == SPELL_FAILED_OUT_OF_RANGE
                || res == SPELL_FAILED_LINE_OF_SIGHT || res == SPELL_FAILED_NOT_READY);
            m->failUntil[id] = now + (waiting ? 1 : 2);
            (void)name;
            return false;
        }

        if (tgt != s.bot)
        {
            ai::dpsfsm::FaceForCombat(s.bot, tgt);
            SpellCastResult const r2 = FsmCast(s.bot, __func__, tgt, id, uint32(TRIGGERED_NONE));
            if (r2 != SPELL_CAST_OK)
            {
                m->failUntil[id] = now;      // 不退避，下一 tick 立刻重试
                return false;
            }
            PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        }
        else if (!ai->CastSpell(id, tgt))
            return false;

        ++m->castCount;
        m->lastOk[id] = now;
        m->lastCastId = id;
        m->castThisTick = true;
        return true;
    }

    // ==========================================================================
    // [2026-11-08 站长口径] **开场预读（opening pre-heal）**
    // --------------------------------------------------------------------------
    // 现象：治疗在坦克开怪时没有准备，等 T 掉血才开始读条；第一波伤害已经落地，
    //   之后一直追不上。根因是 `HealOneTarget()` 的 `needNow` 只认 HP 缺口/受伤速率，
    //   满血坦克永远不预读。
    //
    // 触发信号（不读 HP 缺口、不等 3 秒 rate 窗口）：
    //   · 坦克的 `PullStrategy::IsPullPendingToStart()` / `HasPullStarted()` + `GetTarget()`；
    //   · 或者坦克实际已接战（有 victim / 在战斗）。
    // 只对**直疗**表起手（奶德 hotModel 不走这里，三花由 TickHealHot 预铺）。
    // 取消只针对这一种 opening 预读：落地前 `Spell::GetCastedTime()`（核心返回剩余
    //   `m_timer`）进入窗口，且目标从施法开始到现在**一次伤害都没吃过**（单调
    //   `Player::damageTakenTotal` 增量，治疗不会回退它）⇒ 取消省蓝。
    //   急救/普通治疗永不经过这里，取消逻辑不会伤到它们。
    // ==========================================================================

    // 找到"正在拉怪/接战"的坦克。优先场景分配的主坦，其次队伍里第一个坦克；
    // 真实玩家坦克没有 PlayerbotAI 时退化为"第一个已接战的队友"。
    static Player* HealOpeningTank(PlayerbotAI* ai, Player* bot)
    {
        if (!ai || !bot || !bot->IsInWorld() || !bot->GetMap())
            return nullptr;

        uint32 assigned = 0;
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            auto it = s_healTank.find(bot->GetGUIDLow());
            if (it != s_healTank.end())
                assigned = it->second;
        }

        Group* group = bot->GetGroup();
        if (!group)
            return nullptr;

        Player* firstTank = nullptr;
        Player* firstEngaged = nullptr;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(bot))
                continue;
            if (assigned && member->GetGUIDLow() == assigned)
                return member;
            if (!firstTank && ai->IsTank(member))
                firstTank = member;
            if (!firstEngaged && (member->IsInCombat() || member->GetVictim()))
                firstEngaged = member;
        }
        return firstTank ? firstTank : firstEngaged;
    }

    // 解析当前 opening：patient / enemy / phase（1=pending 2=started 3=engaged）。
    // 返回 true = 这一 tick 允许（或继续）预读。
    static bool PartyInCombat(Player* bot, bool includeVictim);

    static bool HealOpeningResolve(PlayerbotAI* ai, Player* bot, BotMem* m, uint32 now,
        Player*& patient, Unit*& enemy, uint8& phase)
    {
        patient = nullptr;
        enemy = nullptr;
        phase = 0;
        if (!ai || !bot || !m || !bot->IsInWorld() || !bot->GetMap())
            return false;

        Player* tank = HealOpeningTank(ai, bot);
        Unit* victim = tank ? tank->GetVictim() : nullptr;
        if (victim && (!victim->IsAlive() || !victim->IsInWorld() || !victim->IsInMap(tank)))
            victim = nullptr;

        Unit* pullTarget = nullptr;
        bool pending = false;
        bool started = false;
        if (tank)
        {
            if (PlayerbotAI* tai = tank->GetPlayerbotAI())
            {
                if (ai::PullStrategy* pull = ai::PullStrategy::Get(tai))
                {
                    Unit* t = pull->GetTarget();
                    if (t && t->IsAlive() && t->IsInWorld() && t->IsInMap(tank))
                    {
                        pullTarget = t;
                        pending = pull->IsPullPendingToStart();
                        started = pull->HasPullStarted() && !pending;
                    }
                }
            }
        }

        // Reserving a pull target is not incoming damage. The healer must finish
        // preparation acknowledgments instead of starting a full-health heal
        // while the tank is still waiting for that same preparation barrier.
        if (tank && !tank->IsInCombat() && !started)
            return false;

        // 实际接战优先于 pull target（坦克可能已经换手/被加怪）。
        if (tank && (tank->IsInCombat() || victim))
        {
            patient = tank;
            enemy = victim ? victim : pullTarget;
            phase = 3;
        }
        else if (pullTarget)
        {
            patient = tank;
            enemy = pullTarget;
            phase = started ? 2 : (pending ? 1 : 3);
        }

        if (!patient || !enemy || !enemy->IsAlive() || !enemy->IsInWorld() || !enemy->IsInMap(bot))
        {
            // 立即取消"主坦"标记，避免 stale guid 让普通队友被当成坦克；
            //   enemy/phase 留 3 秒用于跨 tick 的短暂抖动（目标切换）再清。
            m->healOpeningPatient = ObjectGuid();
            if (m->healOpeningLastSeen && WorldTimer::getMSTimeDiff(m->healOpeningLastSeen, now) >= 3000)
            {
                m->healOpeningPatient = ObjectGuid();
                m->healOpeningEnemy = ObjectGuid();
                m->healOpeningAt = 0;
                m->healOpeningLastSeen = 0;
                m->healOpeningPhase = 0;
                m->healOpeningUsedPhase = 0;
                m->healOpeningLogged = false;
            }
            return false;
        }

        float const maxHp = float(patient->GetMaxHealth() ? patient->GetMaxHealth() : 1);
        float const hpPct = 100.0f * float(patient->GetHealth()) / maxHp;

        // 目标/阶段变化：换目标 ⇒ 整段 opening 重来；阶段推进（pending→started→engaged）
        //   允许每个阶段各预读一次；阶段回退（新一轮 pull）⇒ 重置已用阶段。
        bool const encounterOngoing = tank && (tank->IsInCombat() || PartyInCombat(bot, false));
        if (m->healOpeningEnemy != enemy->GetObjectGuid())
        {
            m->healOpeningEnemy = enemy->GetObjectGuid();
            if (!encounterOngoing) m->healOpeningUsedPhase = 0;
            m->healOpeningAt = now;
            m->healOpeningPhase = 0;
            m->healOpeningLogged = false;
        }
        if (m->healOpeningPhase != phase)
        {
            if (!encounterOngoing && phase < m->healOpeningPhase)
                m->healOpeningUsedPhase = 0;
            m->healOpeningPhase = phase;
            m->healOpeningAt = now;
        }
        if (!m->healOpeningAt)
            m->healOpeningAt = now;
        m->healOpeningPatient = patient->GetObjectGuid();
        m->healOpeningLastSeen = now;

        // 窗口：pending 走太久（坦克还在路上）就不起手；每个阶段从阶段开始重新计时。
        uint32 const windowMs = uint32(TP(m, "opening_window_ms", 8000.0));
        if (windowMs && WorldTimer::getMSTimeDiff(m->healOpeningAt, now) > windowMs)
            return false;

        float const healRange = float(TP(m, "heal_range", 35.0));
        bool const inRange = bot->IsWithinDistInMap(patient, healRange)
            && bot->IsWithinLOSInMap(patient, true);
        bool const tankFull = hpPct >= float(TP(m, "opening_full_hp", 95.0));

        ai::dpsfsm::policy::OpeningInput in;
        in.hasPullTarget = true;
        in.pullPending = (phase == 1);
        in.pullStarted = (phase == 2);
        in.tankEngaged = (phase == 3);
        in.tankFull = tankFull;
        in.usedThisPhase = (m->healOpeningUsedPhase != 0);
        in.casting = false;                 // caller checks the real cast/GCD state
        in.gcd = false;
        in.inHealRange = inRange;
        in.patientMoving = patient->IsMoving();
        return ai::dpsfsm::policy::OpeningPrecastAllowed(in);
    }

    static bool HealOpeningActive(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        if (!ai || !m || !bot)
            return false;
        // 已经放出去的那一发还挂在 pending 上 ⇒ 即使目标已经被打/被奶，也要继续
        // 服务到落地（取消/结算），不能因为 usedPhase 已记而提前失活。
        if (m->healPending.active && m->healPending.opening)
            return true;
        Player* patient = nullptr;
        Unit* enemy = nullptr;
        uint8 phase = 0;
        return HealOpeningResolve(ai, bot, m, HealSafeNow(), patient, enemy, phase);
    }

    static bool HealOpeningIncoming(Unit* patient, Unit* pullEnemy, uint32 remainingMs)
    {
        if (!patient)
            return false;
        auto imminent = [&](Unit* enemy)
        {
            if (!enemy || !enemy->IsAlive() || !enemy->IsInWorld()
                || enemy->GetMap() != patient->GetMap())
                return false;
            if (enemy->GetVictim() == patient && enemy->CanReachWithMeleeAttack(patient)
                && enemy->getAttackTimer(BASE_ATTACK) <= remainingMs + 150)
                return true;
            Spell* cast = enemy->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            return cast && cast->m_spellInfo && !IsPositiveSpell(cast->m_spellInfo)
                && cast->m_targets.getUnitTarget() == patient
                && cast->getState() == SPELL_STATE_CASTING
                && cast->GetCastedTime() <= remainingMs + 150;
        };
        if (imminent(pullEnemy))
            return true;
        for (Unit* enemy : patient->getAttackers())
            if (imminent(enemy))
                return true;
        return false;
    }

    // 仅 opening 预读：落地前按剩余读条 + 单调承伤计数决定取消。返回 true = 已取消。
    static bool HealOpeningCancel(PlayerbotAI* ai, BotMem* m, Player* bot, uint32 now)
    {
        HealPending& p = m->healPending;
        if (!p.active || !p.opening)
            return false;
        Spell* cur = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cur || !cur->m_spellInfo || cur->m_spellInfo->Id != p.spellId)
            return false;
        if (cur->getState() != SPELL_STATE_CASTING)
            return false;

        Unit* tgt = bot->GetMap() ? bot->GetMap()->GetUnit(p.tgt) : nullptr;
        if (!tgt || !tgt->IsAlive() || cur->m_targets.getUnitTarget() != tgt)
            return false;

        if (cur->GetCastTime() <= 0
            || cur->GetCastedTime() > uint32(cur->GetCastTime() / 2))
            return false;

        uint64 damageSinceStart = 0;
        if (tgt->GetTypeId() == TYPEID_PLAYER)
        {
            uint64 const total = static_cast<Player*>(tgt)->damageTakenTotal;
            damageSinceStart = total >= p.preDamageTaken ? total - p.preDamageTaken : total;
        }

        uint32 const maxHp = tgt->GetMaxHealth() ? tgt->GetMaxHealth() : 1;
        ai::dpsfsm::policy::OpeningCancelInput in;
        in.opening = true;
        in.emergency = false;               // 只有 opening 预读进到这里
        in.remainingMs = cur->GetCastedTime();   // 核心 Spell::GetCastedTime() = 剩余 m_timer
        in.cancelWindowMs = uint32(TP(m, "opening_cancel_ms", 400.0));
        in.targetHpPct = 100.0f * float(tgt->GetHealth()) / float(maxHp);
        in.cancelHpPct = float(TP(m, "opening_cancel_hp", 98.0));
        in.damageSinceStart = damageSinceStart;
        Unit* pullEnemy = bot->GetMap() ? bot->GetMap()->GetUnit(m->healOpeningEnemy) : nullptr;
        in.imminentDamage = HealOpeningIncoming(tgt, pullEnemy, in.remainingMs);
        if (!ai::dpsfsm::policy::ShouldCancelOpeningCast(in))
            return false;

        bot->InterruptSpell(CURRENT_GENERIC_SPELL);
        p.active = false;
        p.opening = false;
        // Keep this pull consumed; ordinary deficit-based healing remains available.
        m->healOpeningCancelAt = now;
        sLog.outError("[DPSFSM-HEAL-OPEN] %s cancel tgt=%s spell=%u remaining=%ums hp=%.0f%% dmg=0 (节蓝)",
            bot->GetName(), tgt->GetName(), p.spellId, in.remainingMs, in.targetHpPct);
        return true;
    }

    // 直疗的满血开场预读：按最高 rank 的 bigHeal 起手，记 opening pending。
    static bool HealOpeningPrecast(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg, uint32 now)
    {
        // [2026-11-23 站长口径] **取消开场预读**。
        //   旧口径（2026-11-08）是"坦克还满血就先起一发直疗"，实战后果：
        //     ① 开怪瞬间治疗先落一口过量治疗 ⇒ 小怪战没有 Boss 那套治疗仇恨预算
        //        （`BossHealingThreat::Allows()` 只对 Boss 生效）⇒ 治疗直接 OT 远程怪；
        //     ② 满血治疗被 `HealthTriggers.cpp → HealTargetFullHealthTrigger` 豁免，
        //        站长实测"满血都没有打断"。
        //   现在回到"有真实缺口才读条"：预读语义（受伤速率外推）由 `HealOneTarget()`
        //   原有链路保留，只有"满血起手"这一条被撤掉。函数保留空转是为了让
        //   `HealOpeningResolve()/HealOpeningCancel()` 的记账继续编译、便于回滚。
        (void)ai; (void)m; (void)s; (void)cfg; (void)now;
        return false;

        if (!cfg->hotModel || !cfg->bigHeal)
            return false;
        if (s.casting || s.bot->HasGCD(nullptr) || m->healPending.active)
            return false;

        Player* patient = nullptr;
        Unit* enemy = nullptr;
        uint8 phase = 0;
        if (!HealOpeningResolve(ai, s.bot, m, now, patient, enemy, phase))
            return false;
        if (!patient || !enemy)
            return false;

        uint32 const id = SpellId(ai, s.bot, m, cfg->bigHeal, false);
        if (!id)
            return false;
        int const castMs = CastMsWithMod(ai, m, s, cfg->bigHeal, 2500);
        if (patient->GetHealthPercent() >= 99.0f
            && !HealOpeningIncoming(patient, enemy, uint32(castMs > 0 ? castMs : 0)))
            return false;
        int32 const theory = HealTheory(s.bot, patient, id);
        if (!HealCastId(ai, m, s, id, cfg->bigHeal, patient))
            return false;

        HealPending& p = m->healPending;
        p.active = true;
        p.opening = true;
        p.tgt = patient->GetObjectGuid();
        p.spellId = id;
        snprintf(p.name, sizeof(p.name), "%s", cfg->bigHeal);
        p.theory = theory;
        p.startAt = now;
        p.castEndAt = now + uint32(castMs > 0 ? castMs : 0);
        p.preHp = patient->GetHealth();
        p.hp0Pct = 100.0f * float(patient->GetHealth()) / float(patient->GetMaxHealth() ? patient->GetMaxHealth() : 1);
        p.preDamageTaken = patient->GetTypeId() == TYPEID_PLAYER
            ? static_cast<Player*>(patient)->damageTakenTotal : 0;

        m->healOpeningUsedPhase = phase;
        m->healTargetGuid = patient->GetGUIDLow();
        m->state = State::Tank;
        if (!m->healOpeningLogged)
        {
            m->healOpeningLogged = true;
            sLog.outError("[DPSFSM-HEAL-OPEN] %s start tgt=%s enemy=%s spell=%s cast=%dms phase=%u hp=%.0f%%",
                s.bot->GetName(), patient->GetName(), enemy->GetName(), cfg->bigHeal,
                castMs, uint32(phase), p.hp0Pct);
        }
        return true;
    }

    // 采集"病人"：场景分配的（假人实测）优先；没有分配就扫队伍成员（副本里的正常路径）。
    //   去重 + 只要活着的、在同一个地图上、够得着的。
    static void HealCollectTargets(PlayerbotAI* ai, BotMem* m, Snapshot& s, std::vector<HealTgt>& out,
                                   bool includeSelf = true)
    {
        Player* bot = s.bot;
        float const range = ai::dpsfsm::HealingTargetRange(bot);

        std::set<ObjectGuid> ids;
        uint32 tankGuid = 0;
        {
            std::lock_guard<std::mutex> lock(s_disabledMutex);
            auto it = s_healTargets.find(bot->GetGUIDLow());
            if (it != s_healTargets.end())
                ids = it->second;
            auto tj = s_healTank.find(bot->GetGUIDLow());
            if (tj != s_healTank.end())
                tankGuid = tj->second;
        }

        std::vector<Unit*> units;
        auto addPartyPet = [&](Player* owner)
        {
            if (Pet* pet = owner->GetPet())
                if (pet->getPetType() != MINI_PET && pet->IsInWorld() && pet->IsInMap(bot)
                    && pet->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_HEALING_PCT) > -100)
                    units.push_back(pet);
        };
        if (!ids.empty())
        {
            for (ObjectGuid const& g : ids)
            {
                Player* p = sObjectMgr.GetPlayer(g);
                if (p && p->IsInWorld() && p != bot)
                {
                    units.push_back(p);
                    addPartyPet(p);
                }
            }
        }
        else if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (member && member != bot && member->IsInWorld())
                {
                    units.push_back(member);
                    addPartyPet(member);
                }
            }
        }

        if (ids.empty())
        {
            for (ObjectGuid guid : ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest npcs")->Get())
            {
                Unit* escort = ai->GetUnit(guid);
                if (ai::IsPartyEscort(bot, escort)
                    && escort->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_HEALING_PCT) > -100)
                    units.push_back(escort);
            }
        }

        // [2026-11-05][DISC] **治疗者自己也是病人**：共享骨架有两处明确排除自己
        //   （场景名单 `p != bot`、队伍名单 `member != bot`），于是治疗者自己被精英贴脸
        //   打到 20% 也不会进 triage —— 联结治疗/治疗祷言/自救全部失效。
        // [2026-11-08 站长口径] 这条**对所有治疗生效**（不再只给戒律牧）：治疗包含自己。
        //   调用点一律传 `includeSelf=true`；按**指针去重**，其余过滤（活着 / 同 Map /
        //   heal_range / LOS）一律沿用下面的既有判据。
        //   ⚠️ 自己的掉血速率同样来自核心累计承伤（`damageTakenTotal`）⇒ 治疗自己不会把
        //      "刚才被打掉多少"抹掉（旧口径用净血量差，自己奶一口就把速率打成 0）。
        if (includeSelf && bot->IsAlive() && bot->IsInWorld())
        {
            addPartyPet(bot);
            bool seen = false;
            for (Unit* u : units)
                if (u == bot) { seen = true; break; }
            if (!seen)
                units.push_back(bot);
        }

        // 速率窗口要在**每个 tick** 都喂（哪怕这一 tick 不出手），否则"最近 3 秒掉血速率"
        //   永远是启动时那一段的读数，预读会彻底失效。
        for (Unit* u : units)
        {
            if (!u->IsAlive())
                continue;
            if (bot->GetMap() != u->GetMap())
                continue;
            HealTgt h;
            h.u = u;
            h.hp = u->GetHealth();
            h.maxHp = u->GetMaxHealth() ? u->GetMaxHealth() : 1;
            h.hpPct = 100.0f * float(h.hp) / float(h.maxHp);
            h.rate = HealSampleRate(m, u, HealSafeNow(), uint32(TP(m, "heal_rate_window_ms", 3000.0)));
            {
                Player* mp = u->IsPlayer() ? static_cast<Player*>(u) : nullptr;
                h.tank = mp && ((tankGuid && mp->GetGUIDLow() == tankGuid)
                    || (!tankGuid && PlayerbotAI::IsTank(mp))
                    // [2026-11-08] opening 预读的坦克即使没被场景分配，也要按"主坦"
                    //   进表：奶德的三花预铺只对 h.tank 生效。
                    || (m->healOpeningPatient && u->GetObjectGuid() == m->healOpeningPatient));
            }
            bool const inRange = bot->IsWithinDistInMap(u, range);
            bool const inLos = inRange && bot->IsWithinLOSInMap(u, true);
            if (!inRange || !inLos)
            {
                // A patient dropped here is invisible to every later step: no heal,
                // no dispel, no repositioning. Log it so "no heal" has a cause.
                if (std::getenv("BOT_KARA_AUDIT") && h.hpPct < 95.0f)
                {
                    uint32 const nowMs = WorldTimer::getMSTime();
                    if (!m->healExcludeAt || WorldTimer::getMSTimeDiff(m->healExcludeAt, nowMs) >= 1000)
                    {
                        m->healExcludeAt = nowMs ? nowMs : 1;
                        sLog.outError("[DPSFSM-HEAL-EXCLUDE] healer=%s tgt=%s reason=%s dist=%.1f range=%.0f hp=%.0f%%",
                            bot->GetName(), u->GetName(), inRange ? "los" : "range",
                            bot->GetDistance(u), range, h.hpPct);
                    }
                }
                continue;
            }
            out.push_back(h);
        }
    }

    // 落地结算：[DPSFSM-HEAL] 每次治疗落点一条（节流 1 秒）。
    //   ⚠️ **这是估算值**：`eff` 按 `min(理论治疗量, maxHp - 落地前hp)` 算 —— 即"这一发
    //      理论上最多能填多少空血"。它把暴击、降低受到治疗之类的修正全部忽略，
    //      真实有效量以 `botHealingDone`（核心 `Unit::DealHeal` 的 gain）为准。
    //      `preHp` 取施法完成前最后一次采样，所以"落地前hp"本身也有一个 tick 的粒度误差。
    static void HealFlushPending(PlayerbotAI* ai, BotMem* m, Snapshot& s, uint32 now)
    {
        if (!m->healPending.active)
            return;
        if (s.casting)
        {
            // 读条中：持续刷新"落地前血量"（最后一次采样最接近落地瞬间）
            if (Unit* u = s.bot->GetMap() ? s.bot->GetMap()->GetUnit(m->healPending.tgt) : nullptr)
                m->healPending.preHp = u->GetHealth();
            return;
        }
        if (now < m->healPending.castEndAt)
            return;

        HealPending& p = m->healPending;
        Unit* u = s.bot->GetMap() ? s.bot->GetMap()->GetUnit(p.tgt) : nullptr;
        if (u)
        {
            uint32 const maxHp = u->GetMaxHealth() ? u->GetMaxHealth() : 1;
            uint32 const hp1 = u->GetHealth();
            int32 eff = p.theory;
            int32 const room = int32(maxHp) - int32(p.preHp);
            if (eff > room)
                eff = room;
            if (eff < 0)
                eff = 0;
            int32 over = p.theory - eff;
            if (over < 0)
                over = 0;

            m->healCasts += 1;
            m->healEff += uint32(eff);
            m->healTheory += uint32(p.theory > 0 ? p.theory : 0);
            m->healOver += uint32(over);
            m->hpsWinCasts += 1;
            m->hpsWinEff += uint32(eff);
            m->hpsWinTheory += uint32(p.theory > 0 ? p.theory : 0);
            m->hpsWinOver += uint32(over);

            if (!m->lastHealLog || WorldTimer::getMSTimeDiff(m->lastHealLog, now) >= 1000)
            {
                m->lastHealLog = now;
                sLog.outError("[DPSFSM-HEAL] %s cast=%s tgt=%s hp0=%.0f%% hp1=%.0f%% heal=%d eff=%d over=%d",
                    s.bot->GetName(), p.name[0] ? p.name : "-", u->GetName(),
                    double(p.hp0Pct), double(100.0f * float(hp1) / float(maxHp)),
                    int(p.theory), int(eff), int(over));
            }
        }
        (void)ai;
        p.active = false;
        p.opening = false;
    }

    // Ten-second core landing totals include direct heals, HoTs and attributed totems.
    // Keep theory estimates separate so they cannot be mistaken for actual overheal.
    static void HealLogHps(BotMem* m, Snapshot& s, uint32 now)
    {
        if (!m->hpsWinStart)
        {
            m->hpsWinStart = now;
            m->hpsCoreRawStart = s.bot->botHealingRaw;
            m->hpsCoreEffectiveStart = s.bot->botHealingDone;
            return;
        }
        if (WorldTimer::getMSTimeDiff(m->hpsWinStart, now) < 10000)
            return;

        double const sec = double(WorldTimer::getMSTimeDiff(m->hpsWinStart, now)) / 1000.0;
        uint64 const raw = s.bot->botHealingRaw >= m->hpsCoreRawStart ? s.bot->botHealingRaw - m->hpsCoreRawStart : 0;
        uint64 const effective = s.bot->botHealingDone >= m->hpsCoreEffectiveStart ? s.bot->botHealingDone - m->hpsCoreEffectiveStart : 0;
        double const hps = sec > 0.01 ? double(effective) / sec : 0.0;
        double const overPct = raw > effective ? 100.0 * double(raw - effective) / double(raw) : 0.0;
        sLog.outError("[DPSFSM-HPS] %s hps=%.0f overheal=%.0f%% hpm=%.0f casts=%u eff=%llu heal=%llu estimate_eff=%u estimate_heal=%u mana=%u/%u",
            s.bot->GetName(), hps, overPct, hps * 60.0, m->hpsWinCasts,
            (unsigned long long)effective, (unsigned long long)raw, m->hpsWinEff, m->hpsWinTheory,
            s.bot->GetPower(POWER_MANA), s.bot->GetMaxPower(POWER_MANA));

        m->hpsWinStart = now;
        m->hpsCoreRawStart = s.bot->botHealingRaw;
        m->hpsCoreEffectiveStart = s.bot->botHealingDone;
        m->hpsWinEff = m->hpsWinTheory = m->hpsWinOver = m->hpsWinCasts = 0;
    }

    // 有没有"该我驱散"的负面效果：分配给谁就驱散谁（神圣牧 = 团队 + 驱散）。
    //   `heal_role` 3 = 只做驱散；0/1/2 都允许驱散（站长口径：神圣牧 = 团队 + 驱散，驱散优先级最高）。
    static bool HealTryDispel(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg,
                              std::vector<HealTgt> const& list)
    {
        if (!cfg->dispelMagic && !cfg->cureDisease && !cfg->curePoison)
            return false;
        for (HealTgt const& h : list)
        {
            if (!h.u)
                continue;
            if (cfg->dispelMagic && ai->HasAuraToDispel(h.u, DISPEL_MAGIC))
            {
                if (CastChecked(ai, m, s, cfg->dispelMagic, h.u))
                {
                    m->state = State::Dispel;
                    return true;
                }
            }
            if (cfg->cureDisease && ai->HasAuraToDispel(h.u, DISPEL_DISEASE))
            {
                if (CastChecked(ai, m, s, cfg->cureDisease, h.u))
                {
                    m->state = State::Dispel;
                    return true;
                }
            }
            // [2026-11-01 站长口径] 恢复萨要驱中毒（cure poison）；神圣骑的 cleanse 三类全包、奶德 abolish poison。
            if (cfg->curePoison && ai->HasAuraToDispel(h.u, DISPEL_POISON))
            {
                if (CastChecked(ai, m, s, cfg->curePoison, h.u))
                {
                    m->state = State::Dispel;
                    return true;
                }
            }
        }
        return false;
    }

    // 单目标治疗：预读 + rank 降级 + 记 pending。返回 true = 本 tick 出了手。
    //   `targetPct` = 这个目标的治疗阈值（主坦比团队更保守）；`hpGoalPct` = 治到多少算够。
    static bool HealWithoutHealthThreshold(PlayerbotAI* ai, Player* bot)
    {
        if (!PartyInCombat(bot, false))
            return false;

        auto const& attackers = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("attackers")->Get();
        return std::none_of(attackers.begin(), attackers.end(), [&](ObjectGuid guid)
        {
            Creature* enemy = ai->GetCreature(guid);
            return enemy && enemy->IsInCombat() && ai::bosshealing::IsBoss(enemy);
        });
    }

    static bool HealOneTarget(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg,
                              HealTgt const& h, double targetPct, double hpGoalPct, bool lowMana,
                              State st)
    {
        if (!h.u || !h.maxHp)
            return false;

        uint32 const now = HealSafeNow();
        double const maxHp = double(h.maxHp);
        double const hpNow = double(h.hp);
        double const rate = double(h.rate);       // HP 点/秒（0 = 读不到速率）

        // [2026-11-05][DISC] **低蓝恢复不能被"1 级治疗"无限喂饱**：共享骨架在 lowMana 时
        //   每个 tick 都能放出一发 1 级强效（永远够蓝）⇒ `⑤ HealPrep/UseManaPotion` 永远轮不到，
        //   蓝就停在 10~19% 不动。戒律牧在没有"预计致死"的病人时把这一手让给回蓝
        //   （法力药水，见 TickHealFsm ⑤；喝水/魔杖归引擎）；濒死线以下照旧出手。
        if (cfg->disc && lowMana)
        {
            double const ttd = (rate > 0.5) ? hpNow / rate : 1.0e9;
            if (h.hpPct >= float(TP(m, "disc_mana_guard_hp", 50.0))
                && ttd >= TP(m, "disc_mana_guard_ttd", 8.0))
                return false;
        }

        // 先按"大治疗"的实际读条做预读（读条时长受急速/天赋影响，用 CastMsWithMod 同一口径）。
        int const castMs = CastMsWithMod(ai, m, s, cfg->bigHeal, 2500);
        double const lead = double(castMs) / 1000.0;
        double const predicted = hpNow - rate * lead;     // 预计落地时的血量
        double const predictedPct = 100.0 * predicted / maxHp;

        // 窗口里读不到速率（rate == 0）⇒ 退化"掉血才加"：直接看当前血量。
        bool const needNow = (rate > 0.5) ? (predictedPct < targetPct) : (h.hpPct < targetPct);
        if (!needNow)
            return false;

        // 缺口 = "治到 hpGoal" 还差多少（预读落地血量算）；至少 1 点，避免 0 缺口仍出手。
        double const goalHp = maxHp * hpGoalPct / 100.0;
        double deficitD = goalHp - predicted;
        if (deficitD < 1.0)
            deficitD = 1.0;

        // 蓝 < recover_mana ⇒ 只放最省的：rank 1、不用盾、不用群体治疗
        int32 theory = 0;
        uint32 id = 0;
        char const* spellName = cfg->bigHeal;

        // [2026-11-01 站长口径] **缺口小 ⇒ 先用 filler（省蓝的小治疗）**，缺口大才用 bigHeal。
        //   神牧没有 filler ⇒ 直接走原来的 rank 降级分支（行为一个字节不变）。
        //   奶骑：filler = 6 级闪现；奶萨：filler = 次级治疗波（1.5s 抢缺口）。
        bool const smallGap = cfg->filler
            && deficitD < maxHp * TP(m, "filler_deficit_pct", cfg->fillerDeficitPct) / 100.0;
        if (st == State::Emergency && h.tank && ai::akilzon::ActiveBoss(s.bot))
        {
            id = HealPickRank(ai, m, h.u, cfg->bigHeal, int32(deficitD),
                TP(m, "rank_safety", 1.0), &theory, true);
        }
        else if (lowMana)
        {
            id = SpellIdAtRank(ai, m, cfg->bigHeal, 1, false);
        }
        else if (smallGap)
        {
            // `fillerRank > 0` ⇒ 固定用那一级（奶骑：站长口径点名的"6/7 级闪现"，不改）；
            // `fillerRank == 0` ⇒ 按**缺口降级**挑最小能用的一档（奶萨的"次级治疗波抢缺口"：
            //   实测固定满级次级治疗波在 85%~90% 的坦克身上溢出 44~47%，换小缺口能省一半蓝）。
            if (cfg->fillerRank > 0)
                id = SpellIdAtRank(ai, m, cfg->filler, uint32(cfg->fillerRank), false);
            else
                id = HealPickRank(ai, m, h.u, cfg->filler, int32(deficitD),
                    TP(m, "rank_safety", 1.0), &theory);
            spellName = cfg->filler;
            // [2026-11-01 站长口径] **奶骑：光之优雅不能断档**。
            //   缺口小时的这一发本来就走 filler（闪现），若此刻光之优雅将掉/已掉，就把这一发换成
            //   `graceRefreshRank` 级圣光术 —— 同样是"补这个小缺口"，但顺带把 2.5s→2.0s 的增益续上。
            //   满血坦克上绝不为了续 buff 空刷（needNow 已经在上面把门守住了）。
            if (cfg->graceAura && cfg->graceRefreshRank > 0)
            {
                int const graceLeft = HealGraceLeft(s.bot);
                if (graceLeft < int(TP(m, "grace_refresh_ms", 2000.0)))
                {
                    uint32 const lid = SpellIdAtRank(ai, m, cfg->bigHeal, uint32(cfg->graceRefreshRank), false);
                    if (lid)
                    {
                        id = lid;
                        spellName = cfg->bigHeal;
                    }
                }
            }
        }
        else
        {
            id = HealPickRank(ai, m, h.u, cfg->bigHeal,
                int32(deficitD), TP(m, "rank_safety", 1.0), &theory);
        }
        if (!id)
            return false;
        if (!theory)
            theory = HealTheory(s.bot, h.u, id);

        // 记 pending（落地后再结算）：hp0 是施法开始时的血量百分比。
        int const actualCastMs = CastMsWithMod(ai, m, s, spellName, castMs);
        if (HealCastId(ai, m, s, id, spellName, h.u))
        {
            HealPending& p = m->healPending;
            p.active = true;
            p.tgt = h.u->GetObjectGuid();
            p.spellId = id;
            snprintf(p.name, sizeof(p.name), "%s", spellName);
            p.theory = theory;
            p.startAt = now;
            p.castEndAt = now + uint32(actualCastMs > 0 ? actualCastMs : 0);
            p.preHp = h.hp;
            p.hp0Pct = h.hpPct;
            m->healTargetGuid = h.u->GetGUIDLow();
            m->state = st;
            return true;
        }
        return false;
    }

    // 按**名字**放一发并记账（不需要选 rank 的那些：盾 / 快速治疗 / 群体治疗 / HoT）。
    static bool HealCastNamed(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name,
                              HealTgt const& h, State st)
    {
        if (!name || !h.u)
            return false;
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        if (!id)
            return false;
        int32 const theory = HealTheory(s.bot, h.u, id);
        int const castMs = CastMsWithMod(ai, m, s, name, 1500);
        if (!HealCastId(ai, m, s, id, name, h.u))
            return false;
        uint32 const now = HealSafeNow();
        HealPending& p = m->healPending;
        p.active = true;
        p.tgt = h.u->GetObjectGuid();
        p.spellId = id;
        snprintf(p.name, sizeof(p.name), "%s", name);
        p.theory = theory;
        p.startAt = now;
        p.castEndAt = now + uint32(castMs > 0 ? castMs : 0);
        p.preHp = h.hp;
        p.hp0Pct = h.hpPct;
        m->healTargetGuid = h.u->GetGUIDLow();
        m->state = st;
        return true;
    }

    // ==========================================================================
    // [2026-11-05 站长口径][DISC] **戒律牧专属生存层（K 层）**
    // --------------------------------------------------------------------------
    //   背景（只读审查的证据，见 flash_disc_heal_optimal_report.md）：
    //   共享 HealCore 的顺序是"驱散 → <emergency_hp(35) 救急 → 主坦 renew→强效 → 团队"，
    //   对戒律牧（没有守护之魂/治疗之环，只有痛苦压制/盾/联结治疗/祷言/愈合祷言）漏在：
    //     ① `HealCollectTargets` 明确排除自己 ⇒ 牧师自己濒死时没人管，联结治疗/祷言也缺人；
    //     ② 只有 <35% 才交痛苦压制/盾 ⇒ 高承伤窗口（40~70% 正在被打穿）来不及；
    //     ③ 愈合祷言被塞在 `emergencyB` ⇒ 在濒死那一刻先放"下次受伤才治疗"，抢即时治疗；
    //     ④ 祷言要求 `s.selfHp < groupHp + 5` ⇒ 牧师满血时永远不群疗；且排在主坦之后；
    //     ⑤ 主坦 renew 排在强效之前 ⇒ 正在掉血的坦克先续 HoT 再补血；
    //     ⑥ 低蓝时 1 级强效永远放得出去 ⇒ 回蓝（药水/喝水）永远轮不到。
    //   本层**只对 `cfg->disc == true` 生效**（其余四张治疗表一次都不进），
    //   顺序：K1 预计致死（压制→盾→快速）→ K2 高承伤预判（压制/盾）→ K3 联结治疗
    //         → K4 治疗祷言 → K5 愈合祷言 → （回主流程）非濒死时才驱散 → 主坦强效优先于 renew。
    //   ⚠️ 所有阈值都是 `TP()` 键（默认值写在调用处），可热加载 A/B，不声称是"万能最优数值"；
    //     能表达的都走现有字段/消费者，只有"愈合祷言槽"是新增的最小扩展（`HealCfg::pom`）。
    // ==========================================================================
    static void DiscNote(Player* bot, BotMem* m, char const* act, HealTgt const* h, double ttd,
                         char const* why)
    {
        if (!bot || !m)
            return;
        uint32 const now = HealSafeNow();
        if (m->discLogAt && WorldTimer::getMSTimeDiff(m->discLogAt, now) < 3000)
            return;
        m->discLogAt = now;
        sLog.outError("[DPSFSM-DISC] %s act=%s tgt=%s hp=%.0f%% rate=%.0f ttd=%.1f why=%s",
            bot->GetName(), act, (h && h->u) ? h->u->GetName() : "-",
            h ? double(h->hpPct) : 0.0, h ? double(h->rate) : 0.0, ttd, why);
    }

    static int DiscHurtCount(std::vector<HealTgt> const& list, double hpBelow)
    {
        int n = 0;
        for (HealTgt const& h : list)
            if (h.u && double(h.hpPct) < hpBelow)
                ++n;
        return n;
    }

    // 虚弱灵魂（6788）：有它 ⇒ 盾必被核心按 TARGET_AURASTATE 拒。先读出来只是少一次
    //   `CanCastSpell` 往返；读取口径失败也不影响正确性 —— 盾被拒会立刻落到快速治疗。
    static bool DiscShieldBlocked(Unit* u)
    {
        if (!u)
            return true;
        return u->GetSpellAuraHolder(6788) != nullptr;
    }

    // 粗口径 TTD（秒）：hp / 最近窗口受伤速率。读不到速率（0）⇒ 视为不会马上死。
    //   ⚠️ 速率窗口是 heal_rate_window_ms(3000)，只反映"刚刚"的伤害，不是完整的伤害模型。
    static double DiscTtdSec(HealTgt const& h)
    {
        if (h.rate <= 0.5f)
            return 1.0e9;
        return double(h.hp) / double(h.rate);
    }

    // 最危险的目标：在 `hpPct < protectHp` 里按 **TTD 最短**（不是血量百分比最低）挑。
    static HealTgt const* DiscMostLethal(std::vector<HealTgt> const& list, double protectHp)
    {
        HealTgt const* best = nullptr;
        double bestTtd = 0.0;
        for (HealTgt const& h : list)
        {
            if (!h.u || double(h.hpPct) >= protectHp)
                continue;
            double const ttd = DiscTtdSec(h);
            if (!best || ttd < bestTtd || (ttd == bestTtd && h.hpPct < best->hpPct))
            {
                best = &h;
                bestTtd = ttd;
            }
        }
        return best;
    }

    // 预读判据与 `HealOneTarget` 同一口径：按**大治疗的实际读条**外推落地血量。
    static double DiscPredictedPct(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg,
                                   HealTgt const& h)
    {
        if (!cfg || !cfg->bigHeal)
            return double(h.hpPct);
        int const castMs = CastMsWithMod(ai, m, s, cfg->bigHeal, 2500);
        double const lead = double(castMs) / 1000.0;
        double const maxHp = double(h.maxHp ? h.maxHp : 1);
        return 100.0 * (double(h.hp) - double(h.rate) * lead) / maxHp;
    }

    static ai::dpsfsm::TickResult TickHealDiscLead(PlayerbotAI* ai, BotMem* m, Snapshot& s,
                                                   HealCfg const* cfg, std::vector<HealTgt> const& list,
                                                   uint32 now)
    {
        using ai::dpsfsm::TickResult;
        if (!cfg || !cfg->disc || !s.bot)
            return TickResult::Decline;
        (void)now;

        double const emergencyHp = TP(m, "emergency_hp", 35.0);
        double const tankPct = TP(m, "heal_tank_target", 85.0);
        double const lethalTtd = TP(m, "disc_lethal_ttd", 3.0);
        double const psTtd = TP(m, "disc_ps_ttd", 6.0);
        double const psHp = TP(m, "disc_ps_hp", 55.0);
        double const shieldHp = TP(m, "disc_shield_hp", 70.0);
        double const groupHp = TP(m, "group_heal_hp", 85.0);
        double const bindingSelfHp = TP(m, "disc_binding_self_hp", 70.0);
        double const bindingAllyHp = TP(m, "disc_binding_ally_hp", 70.0);
        double const pomHp = TP(m, "disc_pom_hp", 85.0);
        bool const lowMana = s.power < TP(m, "recover_mana", 20.0);

        HealTgt const* const lethal = DiscMostLethal(list, tankPct);
        double const lethalTtdNow = lethal ? DiscTtdSec(*lethal) : 1.0e9;

        // ---- K1 预计致死：压制 → 盾 → 快速治疗（不是"只等 <35%"）----
        //   判据 = 已低于救急线，或按当前受伤速率 TTD < `disc_lethal_ttd`(3s)。
        //   ⚠️ 这里**不做角色排除**（旧骨架的 `role != 1` 会把"只奶坦克"的戒律牧的
        //      痛苦压制整场关掉；压制恰恰是坦克高压期最该交的牌）。
        if (lethal && (double(lethal->hpPct) < emergencyHp || lethalTtdNow < lethalTtd))
        {
            HealTgt const& t = *lethal;
            char const* const why = double(t.hpPct) < emergencyHp ? "hp<emergency" : "ttd<lethal";
            // 1) 痛苦压制：高承伤 / 濒死都交，不只 <35%
            if (cfg->emergencyA
                && (double(t.hpPct) < emergencyHp || lethalTtdNow < psTtd)
                && TargetAuraRemain(ai, s.bot, m, cfg->emergencyA, t.u) <= 0)
            {
                if (CastChecked(ai, m, s, cfg->emergencyA, t.u))
                {
                    m->state = State::Emergency;
                    DiscNote(s.bot, m, "k1-ps", &t, lethalTtdNow, why);
                    return TickResult::Acted;
                }
            }
            // 2) 盾：没有虚弱灵魂就先挂（**低蓝不否决救命盾**）；
            //    失败（虚弱灵魂/射程/视线）立刻落到下面的快速治疗，绝不 Hold
            if (cfg->shield && !DiscShieldBlocked(t.u)
                && TargetAuraRemain(ai, s.bot, m, cfg->shield, t.u) <= 0)
            {
                if (HealCastNamed(ai, m, s, cfg->shield, t, State::Emergency))
                {
                    DiscNote(s.bot, m, "k1-shield", &t, lethalTtdNow, "absorb-before-flash");
                    return TickResult::Acted;
                }
            }
            // 3) 快速治疗（1.5s，比强效先落地）
            if (cfg->flashHeal && HealCastNamed(ai, m, s, cfg->flashHeal, t, State::Emergency))
            {
                DiscNote(s.bot, m, "k1-flash", &t, lethalTtdNow, why);
                return TickResult::Acted;
            }
        }

        // ---- K2 高承伤预判：坦克/队员"预计要被打穿"之前先交压制/盾 ----
        //   判据 = 受伤速率 > 0 且 **预读落地血量**（hp - rate × 大治疗读条）< `disc_shield_hp`(70)。
        //   坦克优先；压制只在"坦克 + 预计 < `disc_ps_hp`(55) + TTD < ps_ttd(6s)"时交（2 分钟 CD）。
        HealTgt const* risky = nullptr;
        double riskyPredicted = 1.0e9;
        for (HealTgt const& h : list)
        {
            if (!h.u || h.rate <= 0.5f || double(h.hpPct) >= tankPct)
                continue;
            double const predicted = DiscPredictedPct(ai, m, s, cfg, h);
            if (predicted >= shieldHp)
                continue;
            bool const better = !risky
                || (h.tank && !risky->tank)
                || (bool(h.tank) == bool(risky->tank) && predicted < riskyPredicted);
            if (better)
            {
                risky = &h;
                riskyPredicted = predicted;
            }
        }
        if (risky)
        {
            HealTgt const& t = *risky;
            double const ttd = DiscTtdSec(t);
            if (t.tank && riskyPredicted < psHp && ttd < psTtd && cfg->emergencyA
                && TargetAuraRemain(ai, s.bot, m, cfg->emergencyA, t.u) <= 0)
            {
                if (CastChecked(ai, m, s, cfg->emergencyA, t.u))
                {
                    m->state = State::Tank;
                    DiscNote(s.bot, m, "k2-ps", &t, ttd, "tank-predicted<ps_hp");
                    return TickResult::Acted;
                }
            }
            // 选择性盾：低蓝时不铺"非致死"的盾（省蓝），但 K1 的救命盾不受此限
            if (cfg->shield && (!lowMana || riskyPredicted < emergencyHp)
                && !DiscShieldBlocked(t.u)
                && TargetAuraRemain(ai, s.bot, m, cfg->shield, t.u) <= 0)
            {
                if (HealCastNamed(ai, m, s, cfg->shield, t, t.tank ? State::Tank : State::Raid))
                {
                    DiscNote(s.bot, m, "k2-shield", &t, ttd, "predicted<shield_hp");
                    return TickResult::Acted;
                }
            }
        }

        // ---- K3 联结治疗：**治疗者 + 队友同时受伤**（自己已在 list 里，靠 includeSelf）----
        //   放在主坦维护/群疗之前：一个 GCD 治两个，比"先给坦克续 renew"值；
        //   但仍在 K1 之下（真正濒死的那一下不该被这张 1.5s 双目标牌拖走）。
        if (cfg->linkHeal)
        {
            HealTgt const* self = nullptr;
            HealTgt const* ally = nullptr;
            for (HealTgt const& h : list)
            {
                if (!h.u)
                    continue;
                if (h.u == s.bot)
                {
                    self = &h;
                    continue;
                }
                if (!ally || h.hpPct < ally->hpPct)
                    ally = &h;
            }
            if (self && ally
                && double(self->hpPct) < bindingSelfHp
                && double(ally->hpPct) < bindingAllyHp
                && DiscTtdSec(*self) >= lethalTtd && DiscTtdSec(*ally) >= lethalTtd)
            {
                if (HealCastNamed(ai, m, s, cfg->linkHeal, *ally, State::Raid))
                {
                    DiscNote(s.bot, m, "k3-binding", ally, DiscTtdSec(*ally), "self+ally hurt");
                    return TickResult::Acted;
                }
            }
        }

        // ---- K4 治疗祷言：按**实际受伤人数**（含自己，但**不要求**牧师自己受伤）----
        //   共享块要 `s.selfHp < groupHp + 5` 且排在主坦之后 ⇒ 牧师满血 / 主坦一直在掉血时
        //   永远放不出。这里提前到主坦维护之前，但"主坦正在被打穿"时让位（不饿死坦克）。
        if (cfg->groupHeal && !lowMana)
        {
            int const need = int(TP(m, "group_heal_count", 3.0));
            int const hurt = DiscHurtCount(list, groupHp);
            bool tankDying = false;
            for (HealTgt const& h : list)
            {
                if (!h.u || !h.tank || h.rate <= 0.5f)
                    continue;
                if (DiscPredictedPct(ai, m, s, cfg, h) < tankPct)
                {
                    tankDying = true;
                    break;
                }
            }
            if (hurt >= need && !tankDying)
            {
                HealTgt const* lowestHurt = nullptr;
                for (HealTgt const& h : list)
                {
                    if (!h.u || double(h.hpPct) >= groupHp)
                        continue;
                    if (!lowestHurt || h.hpPct < lowestHurt->hpPct)
                        lowestHurt = &h;
                }
                if (lowestHurt
                    && HealCastNamed(ai, m, s, cfg->groupHeal, *lowestHurt, State::Raid))
                {
                    DiscNote(s.bot, m, "k4-poh", lowestHurt, DiscTtdSec(*lowestHurt), "hurt>=need");
                    return TickResult::Acted;
                }
            }
        }

        // ---- K5 愈合祷言：**持续中等承伤**（不是濒死救急）----
        //   判据 = 正在掉血（rate>0.5）、血量在 (emergency_hp, `disc_pom_hp`(85))、目标身上没有
        //   愈合祷言、队伍里至少 2 个受伤目标（有弹跳机会）。它排在所有即时救急之后 ⇒
        //   绝不会在濒死那一刻抢盾/快速治疗。坦优先。
        if (cfg->pom && !lowMana && DiscHurtCount(list, pomHp) >= 2)
        {
            HealTgt const* pomTgt = nullptr;
            for (HealTgt const& h : list)
            {
                if (!h.u || h.rate <= 0.5f)
                    continue;
                if (double(h.hpPct) < emergencyHp || double(h.hpPct) >= pomHp)
                    continue;
                if (TargetAuraRemain(ai, s.bot, m, cfg->pom, h.u) > 0)
                    continue;
                if (!pomTgt || (h.tank && !pomTgt->tank))
                    pomTgt = &h;
            }
            if (pomTgt && HealCastNamed(ai, m, s, cfg->pom, *pomTgt, State::Raid))
            {
                DiscNote(s.bot, m, "k5-pom", pomTgt, DiscTtdSec(*pomTgt), "sustained-damage");
                return TickResult::Acted;
            }
        }

        return TickResult::Decline;
    }

    // Prep：没人需要治疗时补自身/团队 buff（低优先，绝不抢治疗的 GCD）。
#ifndef MANGOSBOT_ONE
    // [2026-11-17 站长口径] **骑士祝福按职责重新分配**：给每个人一个对他真有用的祝福。
    //   坦克 → 庇护（学会就优先）/ 王者；治疗 → 智慧；近战 → 力量；远程法系 → 智慧。
    //   每人只补"缺的那一个"；一次 tick 只发一个（占一个 GCD）。
    static char const* PalBlessingFor(PlayerbotAI* ai, Player* bot, BotMem* m, Player* member)
    {
        auto firstKnown = [&](std::initializer_list<char const*> names) -> char const*
        {
            for (char const* name : names)
                if (SpellId(ai, bot, m, name, false))
                    return name;
            return nullptr;
        };
        if (PlayerbotAI::IsTank(member))
            return firstKnown({ "blessing of sanctuary", "blessing of kings" });
        if (PlayerbotAI::IsHeal(member))
            return firstKnown({ "blessing of wisdom", "blessing of kings" });
        if (ai->IsMelee(member))
            return firstKnown({ "blessing of might", "blessing of kings" });
        return firstKnown({ "blessing of wisdom", "blessing of kings" });
    }

#endif
    static bool PalAssignBlessing(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        Player* bot = s.bot;
        if (!bot || bot->getClass() != CLASS_PALADIN || !bot->IsInWorld())
            return false;
        if (TP(m, "pal_blessings", 1.0) < 1.0)
            return false;
#ifdef MANGOSBOT_ONE
        for (auto const& cast : ai::PlanPaladinBlessings(ai))
            for (char const* name : { cast.greaterSpell, cast.spell })
                if (name && ai->CanCastSpell(name, cast.target, 0) && TryCast(ai, m, s, name, cast.target))
                    return true;
#else
        Group* group = bot->GetGroup();
        if (!group)
            return false;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot))
                continue;
            if (bot->GetDistance(member) > 30.0f)
                continue;
            char const* want = PalBlessingFor(ai, bot, m, member);
            if (!want)
                continue;
            std::string const greater = std::string("greater ") + want;
            if (ai->HasAura(want, member) || ai->HasAura(greater, member))
                continue;
            // Greater blessings affect a class across the raid. Preserve separate
            // blessings when members of that class have different roles.
            bool classAgrees = true;
            for (GroupReference* otherRef = group->GetFirstMember(); otherRef; otherRef = otherRef->next())
            {
                Player* other = otherRef->getSource();
                if (!other || other == member || !other->IsAlive() || !other->IsInMap(bot)
                    || other->getClass() != member->getClass())
                    continue;
                char const* otherBlessing = PalBlessingFor(ai, bot, m, other);
                if (!otherBlessing || strcmp(want, otherBlessing) != 0)
                {
                    classAgrees = false;
                    break;
                }
            }
            uint32 const greaterId = SpellId(ai, bot, m, greater.c_str(), false);
            if (classAgrees && greaterId && ai->CanCastSpell(greaterId, member, 0)
                && TryCast(ai, m, s, greater.c_str(), member))
                return true;
            uint32 const id = SpellId(ai, bot, m, want, false);
            if (!id || !Ready(bot, id))
                continue;
            if (TryCast(ai, m, s, want, member))
                return true;
        }
#endif
        return false;
    }

    static bool HealPrep(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg)
    {
        if (s.bot->getClass() == CLASS_PALADIN && PalAssignBlessing(ai, m, s))
        {
            m->state = State::Prep;
            return true;
        }
        // [2026-11-01 站长口径] 形态维护（奶德：树形态是常态；自然迅捷+治疗之触后会临时切出去，
        //   治疗之触落地后的第一个 Prep 就把形态补回来）。非德鲁伊 cfg->form 为空 ⇒ 跳过。
        if (cfg->form && cfg->formId && s.bot->GetShapeshiftForm() != cfg->formId)
        {
            if (TryCastSelf(ai, m, s, cfg->form))
            {
                m->state = State::Prep;
                return true;
            }
        }
        // 水盾（奶萨）：主要回蓝，**必须常驻自己身上**
        if (cfg->selfHot && AuraStacks(ai, s.bot, m, cfg->selfHot, s.bot) == 0)
        {
            if (TryCastSelf(ai, m, s, cfg->selfHot))
            {
                m->state = State::Prep;
                return true;
            }
        }
        if (cfg->selfBuffA
#ifdef MANGOSBOT_ONE
            && s.bot->getClass() != CLASS_PALADIN
#endif
            && AuraStacks(ai, s.bot, m, cfg->selfBuffA, s.bot) == 0)
        {
            if (TryCastSelf(ai, m, s, cfg->selfBuffA))
            {
                m->state = State::Prep;
                return true;
            }
        }
        if (cfg->selfBuffB && AuraStacks(ai, s.bot, m, cfg->selfBuffB, s.bot) == 0)
        {
            if (TryCastSelf(ai, m, s, cfg->selfBuffB))
            {
                m->state = State::Prep;
                return true;
            }
        }
        // [2026-11-17 站长口径] **奶骑给坦克上牺牲祝福**：有人 OT / 换坦时，坦克挨的伤害
        //   会有一部分转到圣骑士身上，避免主坦在仇恨没坐稳的那几秒被瞬秒。
        //   只挂坦克（不铺全队）；坦克不在战斗、没这个法术、自己蓝太低就跳过。
        if (cfg->sacrifice && s.bot->IsInCombat())
        {
            Player* sacrificeTank = HealOpeningTank(ai, s.bot);
            uint32 const sacrificeId = SpellId(ai, s.bot, m, cfg->sacrifice, false);
            if (sacrificeTank && sacrificeTank != s.bot && sacrificeTank->IsInCombat()
                && sacrificeTank->IsInMap(s.bot) && s.bot->GetDistance(sacrificeTank) <= 30.0f
                && sacrificeId && Ready(s.bot, sacrificeId)
                && !ai->HasAura(cfg->sacrifice, sacrificeTank)
                && s.power >= float(TP(m, "pal_sacrifice_mana", 20.0)))
            {
                if (CastFirst(ai, m, s, { cfg->sacrifice }, sacrificeTank))
                {
                    m->state = State::Prep;
                    return true;
                }
            }
        }
        return false;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **恢复萨的图腾维护**（一次 tick 最多补一个，占一个 GCD）
    //   口径来源：站长 2026-11-01 的"图腾必须自己记账"——复用 DPS 侧已经做通的
    //   `ShTotemNeed()` / `ShCastTotem()` / `ShTickTotems()`（`GetTotemGuid(slot)` 不可靠，
    //   见 KNOWN_ISSUES §10.53），这里**只做"按小队类型选哪一组"**这一件事。
    //   · 空气：近战居多 → 风之优雅；法系居多 → 空气之怒（没学就优雅）；
    //   · 大地：近战居多 → 大地之力；法系 → 石甲；
    //   · 火焰：愤怒图腾（没有就灼热）；水：法力之泉（`totem_water_healing=1` 才用治疗之泉）。
    // ==========================================================================
    static bool HealTickTotems(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!m || !s.bot)
            return false;
        // OOC totems belong to the common imminent-combat window; otherwise this
        // healer-only path would bypass the preparation window and spend GCDs early.
        if (!s.bot->IsInCombat() && !s.bot->GetVictim())
            return false;
        // 近战人数 ≥ `totem_melee_min`(2) 就按"近战小队"配图腾，否则按"法系小队"。
        ShTotemCtx c;
        c.resto = true;
        c.restoMelee = ShMeleeInParty(ai, s.bot) >= int(TP(m, "totem_melee_min", 2.0));
        c.restoHealStream = TP(m, "totem_water_healing", 0.0) >= 1.0;
        return ShTickTotems(ai, m, s, c, HealSafeNow());
    }

    // [2026-11-01 站长口径] `[DPSFSM-HOT]`：奶德专用，每 10 秒一条。
    //   字段固定（脚本可直接切）：lb=三花层数、lbLeft=花的剩余毫秒、rej=回春剩余、
    //   reg=愈合 HoT 剩余、rolls=本场补花次数。**坦克**是这三个 HoT 的载体，取分配的主坦
    //   （没有主坦就取血量最低的病人），只写日志、不参与决策。
    static void HealLogHot(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg,
                           std::vector<HealTgt> const& list, uint32 now)
    {
        if (!m->hotLastLog)
        {
            m->hotLastLog = now;
            return;
        }
        if (WorldTimer::getMSTimeDiff(m->hotLastLog, now) < 10000)
            return;
        m->hotLastLog = now;

        Unit* tank = nullptr;
        for (HealTgt const& h : list)
        {
            if (h.tank)
            {
                tank = h.u;
                break;
            }
        }
        if (!tank && !list.empty())
            tank = list.front().u;

        int lb = 0, lbLeft = 0, rej = 0, reg = 0;
        if (tank)
        {
            lb = AuraStacks(ai, s.bot, m, cfg->tankHot, tank);
            lbLeft = TargetAuraRemain(ai, s.bot, m, cfg->tankHot, tank);
            rej = TargetAuraRemain(ai, s.bot, m, cfg->renew, tank);
            reg = TargetAuraRemain(ai, s.bot, m, cfg->hotFill, tank);
        }
        sLog.outError("[DPSFSM-HOT] %s lb=%d lbLeft=%d rej=%d reg=%d rolls=%u",
            s.bot->GetName(), lb, lbLeft, rej, reg, m->hotRolls);
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **奶德：HoT 模型（不用预读）**
    //
    //   为什么不能复用 HealCore 的"掉血才加 + 预读读条"：奶德的吞吐建立在**伤害到来之前 HoT
    //   已经在跳**上；等血线掉了才起手，它既没有瞬发爆发也没有坦克定向大治疗，只会一直被动。
    //   所以判据换成 **"剩余时间 + 受伤速率"**：
    //     · 坦克的三层生命绽放**不看血量**：层数不足 / 剩余 < `lifebloom_refresh_ms` 就补
    //       （每 1 秒跳一次、持续 7 秒 ⇒ 三层挂满后每次补花之间剩 4.5~5.5 秒自由 GCD）；
    //     · 其它队友：`预计落地血量 = hp - rate × hot_lead_sec`；低于阈值就先铺 HoT（预铺），
    //       而不是等它掉下来；
    //     · 优先级：三层花不断档 > 回春 > 愈合的 HoT；GCD 冲突时**先保花**。
    //   救急只有两张牌：swiftmend（兑现目标身上在跳的 HoT，留给血线还在往下走的目标）、
    //   自然迅捷 + 治疗之触（**必须切出树形态**，放完由 Prep 切回来）。
    //   宁静 = 可预见的持续团队伤害窗口；激活给自己、约 15% 蓝就开（不要等见底）。
    // ==========================================================================
    static double HealIncomingHot(Unit* target, double seconds)
    {
        if (!target || seconds <= 0.0) return 0.0;
        double heal = 0.0;
        for (Aura* aura : target->GetAurasByType(SPELL_AURA_PERIODIC_HEAL))
        {
            Unit* caster = aura->GetCaster();
            Modifier const* mod = aura->GetModifier();
            if (!caster || !mod->periodictime || mod->m_amount <= 0) continue;
            double const left = aura->GetAuraDuration() < 0 ? seconds
                : std::min(seconds, double(aura->GetAuraDuration()) / 1000.0);
            uint32 const amount = target->SpellHealingBonusTaken(caster, aura->GetSpellProto(),
                aura->GetEffIndex(), uint32(mod->m_amount), DOT, aura->GetStackAmount());
            heal += double(amount) * left * 1000.0 / double(mod->periodictime);
        }
        return heal;
    }

    static ai::dpsfsm::TickResult TickHealHot(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg,
                                              std::vector<HealTgt> const& list, uint32 now)
    {
        using ai::dpsfsm::TickResult;
        Player* bot = s.bot;

        double const lowManaPct = TP(m, "recover_mana", 20.0);
        bool const lowMana = s.power < lowManaPct;
        double const emergencyHp = TP(m, "emergency_hp", 35.0);
        double const nsHp = TP(m, "hot_ns_hp", 20.0);
        bool const noHealthThreshold = HealWithoutHealthThreshold(ai, bot);
        double const tankPct = noHealthThreshold ? 100.0 : TP(m, "heal_tank_target", 85.0);
        double const raidPct = noHealthThreshold ? 100.0 : TP(m, "heal_target", 80.0);
        int const role = int(TP(m, "heal_role", 0.0) + 0.5);

        // 最危险的目标（救急用）
        HealTgt const* lowest = nullptr;
        for (HealTgt const& h : list)
            if (!lowest || h.hpPct < lowest->hpPct)
                lowest = &h;

        // ---- ① 激活（给自己，约 15% 就开；放在最前面：它是回蓝，不占治疗节奏）----
        if (cfg->selfDraw && role != 3 && s.power < TP(m, "innervate_mana", 15.0)
            && TargetAuraRemain(ai, bot, m, cfg->selfDraw, bot) <= 0)
        {
            if (TryCastSelf(ai, m, s, cfg->selfDraw))
            {
                m->state = State::Recover;
                return TickResult::Acted;
            }
        }

        bool const emergency = (lowest && lowest->hpPct < emergencyHp);

        // ---- ② 第一层：坦克"三花"不断档（最高优先，只关心花的计时器）----
        //   ⚠ 唯一的例外：**有人在救急线以下时把这一手让给救急**（救急是瞬发牌，晚一个 GCD
        //     可能就是一条命）。站长口径的"GCD 冲突时先保花"说的是 花 vs 回春/愈合，不是 花 vs 救急。
        if (!emergency && role != 2)
        {
            for (HealTgt const& h : list)
            {
                if (!h.tank)
                    continue;
                int const want = cfg->tankHotStack > 0 ? cfg->tankHotStack : 3;
                int const stacks = AuraStacks(ai, bot, m, cfg->tankHot, h.u);
                int const left = TargetAuraRemain(ai, bot, m, cfg->tankHot, h.u);
                int const refreshMs = int(TP(m, "lifebloom_refresh_ms", 2500.0));
                // [DPSFSM-HOTDIAG] `hot_diag=1` 时的取证（默认关）：技能 id / 层数 / 三种读法
                if (TP(m, "hot_diag", 0.0) >= 1.0)
                {
                    static uint32 s_hdAt = 0;
                    uint32 const hnow = HealSafeNow();
                    if (!s_hdAt || WorldTimer::getMSTimeDiff(s_hdAt, hnow) >= 3000)
                    {
                        s_hdAt = hnow;
                        uint32 const lid = SpellId(ai, bot, m, cfg->tankHot, false);
                        sLog.outError("[DPSFSM-HOTDIAG] %s tgt=%s id=%u stacks=%d left=%d has=%d cnt=%d "
                            "casterAura=%u form=%u manaLow=%d",
                            bot->GetName(), h.u->GetName(), lid, stacks, left,
                            h.u->HasAura(33763) ? 1 : 0, int(h.u->GetAuraCount(33763)),
                            AuraStacks(ai, bot, m, cfg->tankHot, bot),
                            uint32(bot->GetShapeshiftForm()), lowMana ? 1 : 0);
                    }
                }
                if (stacks < want || left < refreshMs)
                {
                    if (HealCastNamed(ai, m, s, cfg->tankHot, h, State::Tank))
                    {
                        ++m->hotRolls;
                        m->hotTgt = h.u->GetGUIDLow();
                        return TickResult::Acted;
                    }
                }
            }
        }

        // ---- ③ 第二层：救急（swiftmend → 自然迅捷 + 治疗之触）----
        if (emergency)
        {
            HealTgt const& t = *lowest;
            bool const falling = t.rate > 0.5f;
            // ③-a 迅捷治愈：**只在目标身上真有在跳的 HoT 时**可用（它消耗回春/愈合换瞬抬）；
            //   留给"血线正在快速下降"的目标 —— 平稳掉血时留着它更值。
            if (cfg->finisher && falling
                && (TargetAuraRemain(ai, bot, m, "rejuvenation", t.u) > 0
                    || TargetAuraRemain(ai, bot, m, cfg->hotFill, t.u) > 0))
            {
                if (HealCastNamed(ai, m, s, cfg->finisher, t, State::Emergency))
                {
                    m->hotTgt = t.u->GetGUIDLow();
                    return TickResult::Acted;
                }
            }
            // ③-b 自然迅捷 + 治疗之触：真正的最后一口气。树形态**放不了治疗之触** ⇒ 先切出去。
            if (t.hpPct < nsHp && cfg->bigCdInstant && cfg->bigCdHeal)
            {
                if (cfg->form && cfg->formId && bot->GetShapeshiftForm() == cfg->formId)
                {
                    bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
                    m->castThisTick = true;
                    m->state = State::Emergency;
                    return TickResult::Acted;      // 切形态不占 GCD，下一 tick 接着放
                }
                if (AuraStacks(ai, bot, m, cfg->bigCdInstant, bot) == 0)
                {
                    if (TryCastSelf(ai, m, s, cfg->bigCdInstant))
                    {
                        m->state = State::Emergency;
                        return TickResult::Acted;
                    }
                }
                else if (HealCastNamed(ai, m, s, cfg->bigCdHeal, t, State::Emergency))
                {
                    ++m->hotNsUsed;
                    m->hotTgt = t.u->GetGUIDLow();
                    return TickResult::Acted;
                }
            }
            // ③-c 没有可兑现的 HoT：先把 HoT 铺上去（回春优先），让下一跳先顶着
            if (TargetAuraRemain(ai, bot, m, cfg->renew, t.u) <= 0
                && HealCastNamed(ai, m, s, cfg->renew, t, State::Emergency))
                return TickResult::Acted;
            if (HealCastNamed(ai, m, s, cfg->hotFill, t, State::Emergency))
                return TickResult::Acted;
        }

        // ---- ④ 第三层：填充（坦克回春/愈合续期 → 可预见团队伤害预铺）----
        //   预铺判据 = 剩余时间 + 受伤速率：`预计落地血量 = hp - rate × hot_lead_sec`。
        double const leadSec = TP(m, "hot_lead_sec", 3.0);
        int const rejRefresh = int(TP(m, "renew_refresh_ms", 3000.0));
        int const regRefresh = int(TP(m, "regrowth_refresh_ms", 3000.0));

        // 坦克：三层花已经在上面的第一层保住了，这里补回春/愈合（低优先，先看剩余时间）
        if (role != 2)
        {
            for (HealTgt const& h : list)
            {
                if (!h.tank)
                    continue;
                double const predictedPct = 100.0 * (double(h.hp) - double(h.rate) * leadSec
                    + HealIncomingHot(h.u, leadSec)) / double(h.maxHp ? h.maxHp : 1);
                bool const want = (h.hpPct < tankPct) || (h.rate > 0.5f && predictedPct < tankPct);
                if (!want)
                    break;
                if (cfg->renew && !lowMana
                    && TargetAuraRemain(ai, bot, m, cfg->renew, h.u) < rejRefresh)
                {
                    if (HealCastNamed(ai, m, s, cfg->renew, h, State::Tank))
                        return TickResult::Acted;
                }
                // 愈合的 HoT：用**低等级**填充（低等级 HoT 不覆盖满级 HoT，可共存）
                if (cfg->hotFill && !lowMana
                    && TargetAuraRemain(ai, bot, m, cfg->hotFill, h.u) < regRefresh)
                {
                    uint32 const id = cfg->hotFillRank > 0
                        ? SpellIdAtRank(ai, m, cfg->hotFill, uint32(cfg->hotFillRank), false)
                        : SpellId(ai, bot, m, cfg->hotFill, false);
                    if (id && HealCastId(ai, m, s, id, cfg->hotFill, h.u))
                    {
                        HealPending& p = m->healPending;
                        p.active = true;
                        p.tgt = h.u->GetObjectGuid();
                        p.spellId = id;
                        snprintf(p.name, sizeof(p.name), "%s", cfg->hotFill);
                        p.theory = HealTheory(bot, h.u, id);
                        p.startAt = now;
                        p.castEndAt = now + uint32(TP(m, "hot_fill_cast_ms", 2000.0));
                        p.preHp = h.hp;
                        p.hp0Pct = h.hpPct;
                        m->healTargetGuid = h.u->GetGUIDLow();
                        m->state = State::Tank;
                        return TickResult::Acted;
                    }
                }
                break;
            }
        }

        // 团队：预铺（不是反应）—— 按"剩余时间 + 受伤速率"决定先给谁挂 HoT
        if (role != 1 && !lowMana)
        {
            std::vector<HealTgt> sorted(list);
            std::sort(sorted.begin(), sorted.end(),
                [](HealTgt const& a, HealTgt const& b) { return a.hpPct < b.hpPct; });

            // 宁静：可预见的**持续**团队伤害窗口内提前引导（受伤人数够多 + 有速率才开）
            if (cfg->groupChannel)
            {
                int const need = int(TP(m, "tranq_count", 4.0));
                int hurt = 0;
                for (HealTgt const& h : sorted)
                    if (h.hpPct < raidPct - 5.0)
                        ++hurt;
                if (hurt >= need
                    && s.bot->GetShapeshiftForm() == cfg->formId
                    && TargetAuraRemain(ai, bot, m, cfg->groupChannel, bot) <= 0)
                {
                    if (HealCastNamed(ai, m, s, cfg->groupChannel, *lowest, State::Raid))
                        return TickResult::Acted;
                }
            }

            for (HealTgt const& h : sorted)
            {
                double const predictedPct = 100.0 * (double(h.hp) - double(h.rate) * leadSec
                    + HealIncomingHot(h.u, leadSec)) / double(h.maxHp ? h.maxHp : 1);
                // 预铺：预计会更低就先铺；HoT 剩余还够就等（不重复铺同一条 HoT）
                if (predictedPct >= raidPct && h.hpPct >= raidPct)
                    continue;
                if (cfg->renew && TargetAuraRemain(ai, bot, m, cfg->renew, h.u) < rejRefresh)
                {
                    if (HealCastNamed(ai, m, s, cfg->renew, h, State::Raid))
                        return TickResult::Acted;
                }
                if (cfg->hotFill && TargetAuraRemain(ai, bot, m, cfg->hotFill, h.u) < regRefresh)
                {
                    uint32 const id = cfg->hotFillRank > 0
                        ? SpellIdAtRank(ai, m, cfg->hotFill, uint32(cfg->hotFillRank), false)
                        : SpellId(ai, bot, m, cfg->hotFill, false);
                    if (id && HealCastId(ai, m, s, id, cfg->hotFill, h.u))
                    {
                        HealPending& p = m->healPending;
                        p.active = true;
                        p.tgt = h.u->GetObjectGuid();
                        p.spellId = id;
                        snprintf(p.name, sizeof(p.name), "%s", cfg->hotFill);
                        p.theory = HealTheory(bot, h.u, id);
                        p.startAt = now;
                        p.castEndAt = now + uint32(TP(m, "hot_fill_cast_ms", 2000.0));
                        p.preHp = h.hp;
                        p.hp0Pct = h.hpPct;
                        m->healTargetGuid = h.u->GetGUIDLow();
                        m->state = State::Raid;
                        return TickResult::Acted;
                    }
                }
            }
        }

        m->state = lowMana ? State::Recover : State::Idle;
        return TickResult::Decline;
    }

    // ==========================================================================
    // [2026-11-02 站长口径] **统一准备入口**（定义在文件后面，三条派发路径共用）：
    //   `TickPrepCore(..., inCombat)` = 唯一实现；`TickPrep()` = 脱战层；`TickUpkeep()` = 战斗层。
    //   DPS / 治疗 / 坦克三条路径都调它，不再各自维护第二套 Prep（见本文件末尾）。
    // ==========================================================================
    ai::dpsfsm::TickResult TickPrepCore(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool inCombat,
        bool combatWindow = false, bool* pending = nullptr);
    ai::dpsfsm::TickResult TickUpkeep(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool requiresTankForm = false);

    // ==========================================================================
    // HealCore 主入口（mode=5：神圣牧 / 戒律牧 / 神圣骑 / 恢复萨 / 恢复德）
    //   五治疗共用这套骨架；差异全在 HealCfgFor() 那张表 + 奶德的 hotModel 分支。
    // ==========================================================================
    static bool HealCancelRedundantCast(PlayerbotAI* ai, BotMem* m, Snapshot& s,
        HealCfg const* cfg, std::vector<HealTgt> const& patients)
    {
        HealPending& p = m->healPending;
        if (!p.active || !cfg || p.theory <= 0) return false;
        Spell* cur = s.bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cur || !cur->m_spellInfo || cur->m_spellInfo->Id != p.spellId
            || cur->getState() != SPELL_STATE_CASTING) return false;
        if (cur->GetCastTime() <= 0
            || cur->GetCastedTime() > uint32(cur->GetCastTime() / 2)) return false;
        auto named = [&](char const* name) { return name && std::string(p.name) == name; };
        bool const direct = named(cfg->bigHeal) || named(cfg->flashHeal) || named(cfg->filler);
        if (!direct) return false; // Never cancel a group heal or HoT based on one patient.
        for (HealTgt const& h : patients)
        {
            if (!h.u || h.u->GetObjectGuid() != p.tgt || cur->m_targets.getUnitTarget() != h.u) continue;
            ai::dpsfsm::policy::DirectHealCancelInput in;
            in.singleTargetDirect = true;
            in.remainingMs = cur->GetCastedTime();
            in.targetHpPct = h.hpPct;
            in.expectedHeal = float(p.theory);
            in.projectedDeficit = float(h.maxHp - h.hp) + std::max(0.0f, h.rate) * float(in.remainingMs) / 1000.0f;
            Unit* enemy = s.bot->GetMap() ? s.bot->GetMap()->GetUnit(m->healOpeningEnemy) : nullptr;
            in.imminentDamage = HealOpeningIncoming(h.u, enemy, in.remainingMs);
            if (!ai::dpsfsm::policy::ShouldCancelDirectHeal(in)) return false;
            s.bot->InterruptSpell(CURRENT_GENERIC_SPELL);
            p.active = p.opening = false;
            sLog.outError("[DPSFSM-HEAL-CANCEL] %s tgt=%s spell=%u hp=%.0f%% remaining=%u deficit=%.0f heal=%d",
                s.bot->GetName(), h.u->GetName(), p.spellId, h.hpPct, in.remainingMs, in.projectedDeficit, p.theory);
            return true;
        }
        (void)ai;
        return false;
    }

    static HealTgt const* HealLowestProjected(std::vector<HealTgt> const& list, float& projectedPct)
    {
        HealTgt const* lowest = nullptr;
        projectedPct = 101.0f;
        for (HealTgt const& h : list)
        {
            uint32 const maxHp = h.u->GetMaxHealth();
            // Reserve the same 1.5-second maintenance GCD as the healer planner.
            float const projected = h.hpPct - (maxHp ? h.rate * 150.0f / float(maxHp) : 0.0f);
            if (!lowest || projected < projectedPct)
            {
                lowest = &h;
                projectedPct = projected;
            }
        }
        return lowest;
    }

    static void ObserveEncounterOpening(BotMem* m, Player* bot)
    {
        if (!bot->IsInCombat())
        { m->encounterOpeningGuid = 0; m->encounterOpeningAt = 0; return; }
        Unit* enemy = encountertactics::Enemy(bot);
        if (!enemy) return;
        uint64 const guid = enemy->GetObjectGuid().GetRawValue();
        if (m->encounterOpeningGuid != guid || m->encounterOpeningInstance != bot->GetInstanceId())
        {
            m->encounterOpeningGuid = guid;
            m->encounterOpeningInstance = bot->GetInstanceId();
            m->encounterOpeningAt = HealSafeNow();
        }
    }

    static bool TickEncounterOpening(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!m->encounterOpeningAt || s.bot->HasCharmer() || s.casting
            || WorldTimer::getMSTimeDiff(m->encounterOpeningAt, HealSafeNow()) >= 10000) return false;
        encountertactics::Rule rule;
        Unit* boss = encountertactics::Enemy(s.bot, &rule);
        if (!boss || !rule.openingCooldowns || boss->GetObjectGuid().GetRawValue() != m->encounterOpeningGuid
            || s.bot->GetInstanceId() != m->encounterOpeningInstance) return false;
        Player* tank = nullptr;
        for (GroupReference* ref = s.bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member->IsAlive() && !member->HasCharmer() && member->IsInMap(s.bot)
                && PlayerbotAI::IsTank(member) && boss->GetVictim() == member) { tank = member; break; }
        }
        if (!tank || boss->getThreatManager().getThreat(tank) <= 0.0f
            || AttackAction::WaitingForTankThreat(ai,s.bot,boss)) return false;
        auto const spells = rule.openingSpells.find(s.bot->getClass());
        if (spells == rule.openingSpells.end()) return false;
        for (std::string const& name : spells->second)
        {
            uint32 const id = SpellId(ai,s.bot,m,name.c_str(),false);
            // Explicit readiness is mandatory even for NoGcd() candidates.
            if (!Ready(s.bot,id) || TargetAuraRemain(ai,s.bot,m,name.c_str(),s.bot) > 0) continue;
            if (TryCastSelf(ai,m,s,name.c_str()))
            {
                sLog.outError("[ENCOUNTER-OPENING] bot=%s boss=%u spell=%u elapsed=%u",
                    s.bot->GetName(),boss->GetEntry(),id,WorldTimer::getMSTimeDiff(m->encounterOpeningAt,HealSafeNow()));
                return true;
            }
        }
        return false;
    }

    static bool HealEncounterHealth(PlayerbotAI* ai, BotMem* m, Snapshot& s, HealCfg const* cfg,
        std::vector<HealTgt> const& list)
    {
        encountertactics::Rule rule;
        if (s.casting || !encountertactics::Enemy(s.bot,&rule) || rule.healFloor <= 0) return false;
        float projected;
        HealTgt const* patient = HealLowestProjected(list,projected);
        // Keep native emergency cooldown selection for genuinely critical cases.
        if (!patient || projected < TP(m,"emergency_hp",35.0) || projected >= rule.healFloor
            || (patient->rate > 0.5f && float(patient->hp)/patient->rate < 3.0f)) return false;
        if (cfg->disc)
            for (HealTgt const& h : list)
                if (DiscTtdSec(h) < TP(m,"disc_ps_ttd",6.0)) return false;
        char const* fast = cfg->hotModel ? cfg->hotFill : cfg->flashHeal;
        if (fast && HealCastNamed(ai,m,s,fast,*patient,State::Raid)) return true;
        return HealOneTarget(ai,m,s,cfg,*patient,rule.healFloor,TP(m,"heal_cap",90.0),false,State::Raid);
    }

    ai::dpsfsm::TickResult TickHealFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        using ai::dpsfsm::TickResult;
        HealCfg const* cfg = HealCfgFor(s.bot->getClass(), m->spec);
        if (!cfg)
            return TickResult::Decline;
        uint32 const now = HealSafeNow();
        if (!s.casting && s.bot->IsInCombat() && UseManaPotion(m, s))
            return TickResult::Acted;

        // [2026-11-08] 开场预读的取消必须发生在任何 `s.casting` 早退之前：
        //   旧全局 casting/GCD 门在 heal 派发前就 return，取消逻辑永远跑不到。
        if (HealOpeningCancel(ai, m, s.bot, now))
            return TickResult::Acted;

        // 先解析 opening（即使这一 tick 不施法也要把 patient 记下来）：
        //   奶德的三花预铺依赖 `HealCollectTargets()` 把该坦克标成 h.tank。
        bool const opening = HealOpeningActive(ai, m, s.bot);

        // Collect once, then give dispels the first available cast before any
        // encounter top-up, emergency heal, HoT maintenance or role-specific work.
        bool const disc = cfg->disc;
        int const role = int(TP(m, "heal_role", 0.0) + 0.5);    // 0=auto 1=tank 2=raid 3=dispel
        std::vector<HealTgt> list;
        HealCollectTargets(ai, m, s, list, true);
        HealFlushPending(ai, m, s, now);
        HealLogHps(m, s, now);
        if (cfg->hotModel)
            HealLogHot(ai, m, s, cfg, list, now);

        if (role != 3)
            if (Creature* boss = ai::akilzon::ActiveBoss(s.bot))
                for (HealTgt const& patient : list)
                {
                    if (!patient.u || patient.u != boss->GetVictim() || !patient.tank || patient.hpPct > 35.0f)
                        continue;
                    if (s.casting)
                    {
                        Spell* cast = s.bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                        if (!cast || cast->m_targets.getUnitTarget() == patient.u
                            || !cast->CanBeInterrupted() || cast->GetCastedTime() < 500)
                            return HoldWait(m, "healing");
                        s.bot->InterruptSpell(CURRENT_GENERIC_SPELL);
                        m->healPending.active = false;
                        return TickResult::Acted;
                    }
                    if ((cfg->disc && cfg->emergencyA && CastChecked(ai, m, s, cfg->emergencyA, patient.u))
                        || HealCastNamed(ai, m, s, cfg->flashHeal, patient, State::Emergency)
                        || HealOneTarget(ai, m, s, cfg, patient, 85.0, 90.0, false, State::Emergency))
                        return TickResult::Acted;
                    break;
                }

        // Finish an existing cast; on the next available cast, dispel first.
        // Native silence, stun, range and GCD checks remain in CastChecked.
        if (!s.casting && HealTryDispel(ai, m, s, cfg, list))
            return TickResult::Acted;
        if (s.bot->getClass() == CLASS_PRIEST && !s.casting && s.power <= 40.0f)
        {
            float projectedPct;
            HealTgt const* patient = HealLowestProjected(list, projectedPct);
            if ((!patient || projectedPct >= TP(m, "emergency_hp", 35.0))
                && TryPriestShadowfiend(ai, m, s))
                return TickResult::Acted;
        }
        if (role == 3 && !s.casting)
            return TickResult::Decline;

        if (disc && role != 3 && !s.casting)
        {
            if (HealEncounterHealth(ai,m,s,cfg,list)) return TickResult::Acted;
            ai::dpsfsm::TickResult const dr = TickHealDiscLead(ai, m, s, cfg, list, now);
            if (dr != TickResult::Decline)
                return dr;
        }

        if (role != 3 && !disc && HealEncounterHealth(ai,m,s,cfg,list)) return TickResult::Acted;
        if (s.casting && HealCancelRedundantCast(ai, m, s, cfg, list))
            return TickResult::Acted;

        double const lowManaPct = TP(m, "recover_mana", 20.0);
        bool const lowMana = s.power < lowManaPct;
        double const emergencyHp = TP(m, "emergency_hp", 35.0);
        bool const noHealthThreshold = HealWithoutHealthThreshold(ai, s.bot);
        double const tankPct = noHealthThreshold ? 100.0 : TP(m, "heal_tank_target", 85.0);
        double const raidPct = noHealthThreshold ? 100.0 : TP(m, "heal_target", 80.0);
        double const goalPct = noHealthThreshold ? 100.0 : TP(m, "heal_cap", 90.0);

        if (list.empty())
        {
            if (s.casting)
                return HoldWait(m, "healing");
            if (lowMana && UseManaPotion(m, s))
                return TickResult::Acted;
            if (TickUpkeep(ai, m, s) == TickResult::Acted)
                return TickResult::Acted;
            // 没有病人：先补图腾/形态/自身 HoT，再补 buff；蓝紧就喝药，然后交回引擎（喝水/魔杖归它）
            if (cfg->totems && HealTickTotems(ai, m, s))
                return TickResult::Acted;
            if (cfg->selfDraw && s.power < TP(m, "innervate_mana", 15.0)
                && TargetAuraRemain(ai, s.bot, m, cfg->selfDraw, s.bot) <= 0)
            {
                if (TryCastSelf(ai, m, s, cfg->selfDraw))
                {
                    m->state = State::Recover;
                    return TickResult::Acted;
                }
            }
            if (!s.bot->IsInCombat() && HealPrep(ai, m, s, cfg))
                return TickResult::Acted;
            m->state = State::Idle;
            return TickResult::Decline;
        }

        // Read-barred this tick: no off-GCD healer work should interrupt an active cast.
        if (s.casting)
            return HoldWait(m, "healing");

        float lowestProjectedPct;
        HealTgt const* lowest = HealLowestProjected(list, lowestProjectedPct);
        bool const emergencyPending = lowest && lowestProjectedPct < emergencyHp;

        // Direct-heal specs get an immediate emergency action before dispel or upkeep.
        if (role != 3 && !cfg->hotModel && emergencyPending)
        {
            if (role != 1)
            {
                if (cfg->emergencyA && CastChecked(ai, m, s, cfg->emergencyA, lowest->u))
                {
                    m->state = State::Emergency;
                    return TickResult::Acted;
                }
                if (cfg->emergencyB && CastChecked(ai, m, s, cfg->emergencyB, lowest->u))
                {
                    m->state = State::Emergency;
                    return TickResult::Acted;
                }
            }
            if (cfg->shield && !lowMana
                && TargetAuraRemain(ai, s.bot, m, cfg->shield, lowest->u) <= 0
                && HealCastNamed(ai, m, s, cfg->shield, *lowest, State::Emergency))
                return TickResult::Acted;
            if (HealCastNamed(ai, m, s, cfg->flashHeal, *lowest, State::Emergency))
                return TickResult::Acted;
            if (HealOneTarget(ai, m, s, cfg, *lowest, goalPct, goalPct, lowMana, State::Emergency))
                return TickResult::Acted;
        }

        if (!emergencyPending && TickEncounterOpening(ai,m,s)) return TickResult::Acted;

        // [2026-11-08] 直疗开场预读：坦克还满血、pull 已 pending/started 或已接战。
        //   放在救急之后（救急永远优先）、dispel/upkeep 之前（预读要占住开怪这一手）。
        //   奶德 hotModel 不走这里：TickHealHot 的三花第一层会预铺。
        if (role != 3 && !emergencyPending && opening && !cfg->hotModel
            && HealOpeningPrecast(ai, m, s, cfg, now))
            return TickResult::Acted;

        // HoT work follows the shared high-priority dispel check.
        if (cfg->hotModel)
        {
            TickResult const hotResult = TickHealHot(ai, m, s, cfg, list, now);
            if (hotResult != TickResult::Decline)
                return hotResult;
            if (emergencyPending)
                return HoldWait(m, "heal emergency");
            if (TickUpkeep(ai, m, s) == TickResult::Acted)
                return TickResult::Acted;
            return TickResult::Decline;
        }

        // Kargath's opening can cost several healing casts while Restoration
        // rebuilds its four totems. Cover the tank before optional upkeep.
        if (cfg->totems && role != 2 && ai::kargath::Active(s.bot))
            for (HealTgt const& patient : list)
                if (patient.tank && HealOneTarget(ai, m, s, cfg, patient, tankPct, goalPct, lowMana, State::Tank))
                    return TickResult::Acted;

        // ---- ③ 主坦维护（只盯"分配的主坦"）----
        if (role != 2)
        {
            for (HealTgt const& h : list)
            {
                if (!h.tank)
                    continue;
                // [2026-11-01 站长口径] 大地之盾（奶萨）：给主坦挂上，没了就补（9 层，挂上就不管）
                //   判据 = **固定 id 直接读**（HealEarthShieldLeft），不靠法术链；
                //   另外加一道"最多每 `tank_hot_recast_ms`(5000) 挂一次"的闸：万一读取口径再出岔子，
                //   也不至于把整轮的 GCD 全花在重挂盾上（实测有一轮 45 秒挂了 23 次大地之盾）。
                if (!emergencyPending && cfg->tankHot && !lowMana
                    && HealEarthShieldLeft(h.u) <= 0
                    && (!m->healTankHotAt
                        || WorldTimer::getMSTimeDiff(m->healTankHotAt, now) >= uint32(TP(m, "tank_hot_recast_ms", 5000.0))))
                {
                    if (HealCastNamed(ai, m, s, cfg->tankHot, h, State::Tank))
                    {
                        m->healTankHotAt = now;
                        return TickResult::Acted;
                    }
                }
                // [2026-11-05][DISC] **强效优先于 renew**：坦克正在掉血、且按大治疗读条外推
                //   落地会低于 `heal_tank_target` ⇒ 先补血再谈续 HoT。共享骨架把 renew 排在
                //   强效前面（对 HoT 模型合理），戒律牧没有 HoT 收益，压力期先续 HoT 会把
                //   最该补的那一手延后一个 GCD。`HealOneTarget` 自己判 needNow，不紧急时返回
                //   false，下面 renew 的判据完全不变。
                if (disc && h.rate > 0.5f
                    && DiscPredictedPct(ai, m, s, cfg, h) < tankPct
                    && HealOneTarget(ai, m, s, cfg, h, tankPct, goalPct, lowMana, State::Tank))
                    return TickResult::Acted;
                // renew 常驻：剩余 < `renew_refresh_ms` 才续（别每 tick 重挂）
                if (cfg->renew && !lowMana && h.hpPct < 95.0f)
                {
                    int const remain = TargetAuraRemain(ai, s.bot, m, cfg->renew, h.u);
                    if (remain < int(TP(m, "renew_refresh_ms", 3000.0)))
                    {
                        if (HealCastNamed(ai, m, s, cfg->renew, h, State::Tank))
                            return TickResult::Acted;
                    }
                }
                // 预读 + rank 降级（低级强效维持 → 高级强效顶尖刺）
                if (HealOneTarget(ai, m, s, cfg, h, tankPct, goalPct, lowMana, State::Tank))
                    return TickResult::Acted;
            }
        }

        // A tank assignment excludes other raid patients, not the healer itself.
        if (role == 1)
        {
            for (HealTgt const& h : list)
                if (h.u == s.bot && !h.tank
                    && HealOneTarget(ai, m, s, cfg, h, raidPct, goalPct, lowMana, State::Raid))
                    return TickResult::Acted;
        }

        // ---- ④ 团队 ----
        if (role != 1)
        {
            // [2026-11-01 站长口径] **治疗链（奶萨主技能）**：队伍里受伤人数 ≥ `chain_heal_count`(2)
            //   就放 chain heal（简化版的"串到最多受伤目标"：落点选血量最低的那个）。
            if (!lowMana && cfg->chainHeal && lowest)
            {
                int hurt = 0;
                double const chainHp = TP(m, "chain_heal_hp", 92.0);
                for (HealTgt const& h : list)
                    if (h.hpPct < chainHp)
                        ++hurt;
                if (hurt >= int(TP(m, "chain_heal_count", 2.0)))
                {
                    if (HealCastNamed(ai, m, s, cfg->chainHeal, *lowest, State::Raid))
                        return TickResult::Acted;
                }
            }
            // 群体治疗：小队里**多个人**同时掉血才值得（单人掉血放群体治疗是纯浪费蓝）
            if (!lowMana && cfg->groupHeal)
            {
                int const need = int(TP(m, "group_heal_count", 3.0));
                double const groupHp = TP(m, "group_heal_hp", 85.0);
                int hurt = 0;
                for (HealTgt const& h : list)
                    if (h.hpPct < groupHp)
                        ++hurt;
                if (hurt >= need && s.selfHp < groupHp + 5.0)
                {
                    if (HealCastNamed(ai, m, s, cfg->groupHeal, *lowest, State::Raid))
                        return TickResult::Acted;
                }
            }
            // 联结治疗：自己与队友同时告急（只治一个 GCD 能救两个）
            if (cfg->linkHeal && !lowMana && lowest && lowest->u != s.bot
                && s.selfHp < 60.0f && lowest->hpPct < 60.0f)
            {
                if (HealCastNamed(ai, m, s, cfg->linkHeal, *lowest, State::Raid))
                    return TickResult::Acted;
            }
            // 其余队友：血量最低者优先（预读 + rank 降级 同一套）
            std::vector<HealTgt> sorted(list);
            std::sort(sorted.begin(), sorted.end(),
                [](HealTgt const& a, HealTgt const& b) { return a.hpPct < b.hpPct; });
            for (HealTgt const& h : sorted)
            {
                if (h.tank)
                    continue;                      // 主坦已经在上面的 Tank 状态处理过
                if (HealOneTarget(ai, m, s, cfg, h, raidPct, goalPct, lowMana, State::Raid))
                    return TickResult::Acted;
            }
        }

        // Healing Way stacks are optional maintenance. Real tank/party healing
        // above owns every current deficit and naturally builds the same stacks.
        if (role != 2)
            for (HealTgt const& h : list)
            {
                if (!h.tank) continue;
                if (!emergencyPending && cfg->hwStack && TP(m, "hw_stack_enabled", 1.0) >= 1.0
                    && !lowMana && (h.hpPct < 95.0f || h.rate > 0.5f))
                {
                    int const wantSt = int(TP(m, "hw_stack_max", 3.0));
                    int const stacks = HealHealingWayStacks(h.u);
                    if (stacks < wantSt)
                    {
                        uint32 const hwId = SpellIdAtRank(ai, m, cfg->bigHeal,
                            uint32(TP(m, "hw_stack_rank", 1.0)), false);
                        int const castMs = CastMsWithMod(ai, m, s, cfg->bigHeal, 2500);
                        if (hwId && HealCastId(ai, m, s, hwId, cfg->bigHeal, h.u))
                        {
                            HealPending& p = m->healPending;
                            p.active = true;
                            p.tgt = h.u->GetObjectGuid();
                            p.spellId = hwId;
                            snprintf(p.name, sizeof(p.name), "%s", cfg->bigHeal);
                            p.theory = HealTheory(s.bot, h.u, hwId);
                            p.startAt = now;
                            p.castEndAt = now + uint32(castMs > 0 ? castMs : 0);
                            p.preHp = h.hp;
                            p.hp0Pct = h.hpPct;
                            m->healTargetGuid = h.u->GetGUIDLow();
                            m->state = State::Tank;
                            return TickResult::Acted;
                        }
                    }
                }
            }

        // Leave the next GCD available if a patient still needs care.
        bool const healingPending = std::any_of(list.begin(), list.end(), [&](HealTgt const& patient)
        {
            if ((patient.tank && role == 2) || (!patient.tank && role == 1 && patient.u != s.bot))
                return false;
            return patient.hpPct < (patient.tank ? tankPct : raidPct);
        });
        if (lowMana && UseManaPotion(m, s))
            return TickResult::Acted;
        if (!emergencyPending && !healingPending)
        {
            if (cfg->totems && HealTickTotems(ai, m, s))
                return TickResult::Acted;
            if (TickUpkeep(ai, m, s) == TickResult::Acted
                || (!s.bot->IsInCombat() && HealPrep(ai, m, s, cfg)))
                return TickResult::Acted;
        }

        m->state = lowMana ? State::Recover : State::Idle;
        return TickResult::Decline;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **坦克第 1 层：仇恨 / 生存 / 嘲讽 / 加怪**
    //
    //   口径来源：`dev/DESIGN_dps_fsm_graphs.md` §14（2026-11-01 站长确认）。
    //     · 威胁：**能打多少打多少**（不压着打）；"领先够用"只是下限，不是目标。
    //     · 多目标：**每只怪都要有仇恨余量** ⇒ 群拉优先顺劈/横扫/雷霆，不把仇恨全堆主目标。
    //     · Survival **按"预期受到伤害"触发**（用受伤速率外推下一段窗口会掉多少），**不是**当前血量；
    //       ⚠ 熊坦**绝不默认开树皮**（树皮把人形变回来，熊形态的护甲/生命/仇恨全丢）。
    //     · 嘲讽只对"victim 不是我"的目标用；对已经在自己身上的目标嘲讽 = 白交 CD
    //       ⇒ **不做预防性嘲讽**。
    //     · 第 2/3 层（拉怪路线、波次、boss 换嘲、躲地面）**不归这里**（§14.3：只消费不重造）。
    //
    //   复用（不重新发明）：`TickResult` / `CastFirst` / `TryCast` / `TryCastSelf` / `SpellId` /
    //     `TP` / `HoldWait` / `GcdLocked` / `SetStandState` 兜底 / `EngageScenarioTarget` /
    //     `AuraStacks` / `CountHostilesNear`（与 pack 统计同一份过滤 + 同一份"场景目标"）。
    //   威胁数据与 DPS 侧**同一份**：`Unit::getThreatManager().getThreat()`（即 Snapshot 的
    //     `myThreat`/`tankThreat` 来源，见 BuildSnapshot），不另建一套威胁模型。
    //
    //   为什么第 1 层先做防护战 + 熊德（这段是历史，保留以便回溯）：
    //     ① TBC 圣骑士**没有战士那种嘲讽**（`taunt` 是战士技能）。防骑的"接怪"是
    //        `righteous defense`：要先选**队友**、再把他身上的 3 只怪转过来，是"双目标的换嘲"，
    //        语义比"对一只怪 taunt"复杂得多，先把单目标路径做扎实；
    //     ② 防骑的核心仇恨是**地面 AoE**（`consecration` 落点）+ `avenger's shield` 弹射，
    //        落点/弹射目标属于"选位置/选目标"（§14.3 第 3 层），当前这层只有单体 target + 自身中心技；
    //     ③ 防骑的 `righteous fury` + `holy shield` 是"先开姿态再叠盾"的耦合，验收口径也不同
    //        （仇恨来源以神圣伤害为主），等前两个纯近战坦克的威胁/生存口径跑通后再接。
    //
    //   [2026-11-01 站长口径] **防护骑现在接进同一张图（只换动作表）**：
    //     站长口径原文："`righteous defense` 直接对敌人释放即可，核心会自己处理重定向
    //     （不需要先选队友）" ⇒ 所以防骑与战/熊共用骨架，分叉只在 `TankKind::PaladinProt`。
    //     ⚠ **实测修正（本次取证的硬事实，别当没看见）**：这条口径与本地核心不符 ——
    //       `Spell/Scripting/ClassScripts/Paladin.cpp → RighteousDefense::OnCheckTarget()`
    //       要求目标 `UNIT_FLAG_PLAYER_CONTROLLED` 或 `caster->CanAssistSpell(target)`；
    //       而 `RighteousDefense::OnEffectExecute()` 读的是 **unitTarget->getAttackers()**
    //       （"谁在打这个**友方**单位"）⇒ 对敌人释放必然被拒（`SPELL_FAILED_BAD_TARGETS`）。
    //       TBC 库里也**没有** `hand of reckoning`（62124 不存在），`hammer of the righteous` 同理。
    //       所以嘲讽按"站长口径优先、失败回落真实语义"三档（`PalTaunt`）：
    //         ① 先按站长口径**对敌人直接放**（成功即记 `rd`；核心哪天加了重定向，这条自动生效）；
    //         ② 放不出时退到 TBC 的真实语义：对**正在被打的那个友方目标**放，核心把咬他的最多
    //            3 只怪转给施法者（记 `rd_help`，验收字段 `tauntsrc` 里分得清）；
    //         ③ 再不行才 `hand of reckoning`（若学会；库里没有 ⇒ SpellId=0 直接跳过）。
    //
    //   防护骑动作表（站长口径 2026-11-01；阈值一律走 `TP()`）：
    //     Prep     : righteous fury（缺则补）→ holy shield → devotion aura
    //                （光环"二选一"：身上已有任意圣骑士光环就不再换，见 `PalAuraUp`）
    //     Taunt    : `PalTaunt()`（rd → rd_help → reckoning）
    //     Pickup   : avenger's shield（弹射由法术自身处理）→ judgement → 嘲讽
    //     Maintain : consecration（**第一手**，2026-11-20：不再要求多目标；脚边有怪就铺、
    //                按 CD 保持）→ seal（缺则补）→ judgement（蓝 < `prot_mana_low` 时只留
    //                最省的）→ hammer of the righteous（若学会）
    //                （holy shield / avenger's shield 已移出 Maintain，分别归 TickPrepCore 与拉怪）
    //     Survival : 按预期伤害触发 → divine protection → holy shield；
    //                `tank_surv_emerg` 第二档 lay on hands（圣疗只留给"真的要死"）
    // ==========================================================================
    enum class TankKind
    {
        None = 0,
        WarriorProt,    // 战士 · 防护（Spec::Protection + CLASS_WARRIOR）
        Bear,           // 德鲁伊 · 野性且熊形态（Spec::Feral 里猫/熊共用，用形态区分）
        PaladinProt     // [2026-11-01 站长口径] 圣骑士 · 防护（Spec::Protection + CLASS_PALADIN）
    };

    char const* TankKindName(TankKind k)
    {
        switch (k)
        {
            case TankKind::WarriorProt: return "war";
            case TankKind::Bear:        return "bear";
            case TankKind::PaladinProt: return "protpal";
            default:                    return "-";
        }
    }

    // [2026-11-01 实测修] 70 级的熊是**巨熊形态**（`FORM_DIREBEAR = 0x08`），不是 `FORM_BEAR = 0x05`。
    //   只判 FORM_BEAR 会让坦克图永远认为"还没变熊" ⇒ 卡在 Prep、一次仇恨技都不放
    //   （实测 3 轮全是 `state=Prep`、25 次 Dire Bear Form、0 嘲讽、主坦每轮死 4 次）。
    bool TankIsBearForm(Player* bot)
    {
        if (!bot)
            return false;
        uint8 const form = bot->GetShapeshiftForm();
        return form == FORM_BEAR || form == FORM_DIREBEAR;
    }

    // ==========================================================================
    // [2026-11-05 修复·德鲁伊准备形态死锁] **稳定原形态意图**（BotMem.prepRole / prepOrigForm）
    // --------------------------------------------------------------------------
    // 病根：准备层原来“先形态、后 MotW”，而本服 MotW 带 `SPELL_ATTR_NOT_SHAPESHIFT(0x10000)`
    //   且 `CastChecked()`/核心施法**不会自动脱形态** ⇒ 已经在猫/熊/枭兽里时 MotW 每 tick
    //   都撞 `SPELL_FAILED_NOT_SHAPESHIFT(64)`：形态一直对、MotW 一直缺、pending 一直真
    //   ⇒ 队伍回执永远不 ready（准备窗口死锁）。
    // 同时形态判据只看“当前形态” ⇒ 熊为了补 MotW/喝水脱形态后是 FORM_NONE，下一轮准备会按
    //   “不是熊 ⇒ 猫”变猫（`TankKindOf()` 也一起丢），把**唯一的熊角色来源**（当前形态）清掉。
    //
    // 取舍（三个边界，别改回去）：
    //   · 窗口失效：`ClearCombatPrep()` 只清回执/资源门，**不清 prepRole/prepOrigForm**
    //     —— 角色不是窗口状态，窗口没了熊也还是熊；
    //   · 死亡：同样保留；复活后由 `DrWantedForm()` 按同一个 prepRole 回巨熊/猫；
    //   · 突然进战：战斗中形态优先（“为 MotW 脱形态”只在 `!inCombat` 做）；若此刻正因为
    //     补 buff 没形态，`TankKindOf()` 仍按 prepRole 认它是熊 ⇒ 走坦克图，由
    //     `TickUpkeep() → TickPrepCore(inCombat=true)` 第一手把形态补回来，绝不掉成猫。
    // ==========================================================================

    // 该野性德鲁伊“原本该是什么角色”：1=猫 2=熊 0=还没有证据。
    //   只写**正面证据**；FORM_NONE / 没形态永远不是证据（脱形态、死亡、窗口过期都只是“暂时不在”）。
    //   熊证据优先：坦克角色不能被“此刻恰好是猫形态”顶掉。
    uint8 DrResolveRole(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !m)
            return 0;
        bool const bearEvidence = (m->spec == Spec::Feral)
            && (TankIsBearForm(bot)
                || DrHasAuraByName(bot, "dire bear form")
                || DrHasAuraByName(bot, "bear form")
                || IsScenarioTank(bot->GetGUIDLow())
                || PlayerbotAI::IsTank(bot));
        if (bearEvidence)
            m->prepRole = 2;
        else if (bot->GetShapeshiftForm() == FORM_CAT || DrHasAuraByName(bot, "cat form"))
            m->prepRole = 1;
        return m->prepRole;                 // 没证据 ⇒ 沿用上次角色（0 由调用方按历史默认=猫）
    }

    // 形态 ↔ 技能名（形态切换与“回形态成本”共用一份字符串，避免两处漂移）。
    char const* DrFormSpellName(ShapeshiftForm form)
    {
        switch (form)
        {
            case FORM_CAT:      return "cat form";
            case FORM_BEAR:     return "bear form";
            case FORM_DIREBEAR: return "dire bear form";
            case FORM_MOONKIN:  return "moonkin form";
            case FORM_TREE:     return "tree of life";   // ⚠ 本服 DB 名是 "Tree of Life"（不是 "... Form"）
            default:            return nullptr;
        }
    }

    // 回这个形态要花多少蓝：与 `DrPowerCost()` **完全同一份口径**
    //   （`spell_template.ManaCost` + `ManaCostPercentage × 基础法力`；形态按基础法力百分比计费）。
    //   0 = 解析不到（不预判，交给核心判 NO_POWER）。
    int DrFormCost(PlayerbotAI* ai, BotMem* m, ShapeshiftForm form)
    {
        char const* name = DrFormSpellName(form);
        return name ? DrPowerCost(ai, m, name, 0) : 0;
    }

    // “起手前留足回原形态的钱”：不预留就脱形态 = 下一手变不回去（蓝不足时反复变形还白烧 35%）。
    bool DrCanAffordForm(PlayerbotAI* ai, BotMem* m, ShapeshiftForm form)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || form == FORM_NONE)
            return true;
        int const cost = DrFormCost(ai, m, form);
        if (cost <= 0)
            return true;                    // 读不到成本：不假装能算，交给核心判
        return int(bot->GetPower(POWER_MANA)) >= cost;
    }

    // 该德鲁伊这一 tick **应该**处于的形态（稳定角色口径，与“当前形态”无关）：
    //   · 平衡 = 枭兽；野性 = 按 prepRole（没证据时沿用历史默认猫）；恢复 = 只保住已有/正在恢复的树形态；
    //   · 技能没学会 ⇒ FORM_NONE（不假装能变，也不把“没学”当失败）。
    ShapeshiftForm DrWantedForm(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !m)
            return FORM_NONE;
        if (m->spec == Spec::Balance)
            return SpellId(ai, bot, m, "moonkin form", false) ? FORM_MOONKIN : FORM_NONE;
        if (m->spec == Spec::Restoration)
        {
            // 树形态只在“已经在这个形态里 / 我们为补 buff 主动脱了它”时补回，不主动新增
            //   （治疗图的 HealPrep 仍按 HealCfg.form 维护，口径不重复）。
            if (!SpellId(ai, bot, m, "tree of life", false))
                return FORM_NONE;
            return (bot->GetShapeshiftForm() == FORM_TREE || m->prepOrigForm == uint8(FORM_TREE))
                ? FORM_TREE : FORM_NONE;
        }
        if (m->spec == Spec::Feral)
        {
            uint8 role = DrResolveRole(ai, m);
            if (role == 0)
                role = 1;                   // 一点证据都没有时沿用历史默认（野性=猫）；熊只认正面证据
            if (role == 2)
                return SpellId(ai, bot, m, "dire bear form", false) ? FORM_DIREBEAR
                    : (SpellId(ai, bot, m, "bear form", false) ? FORM_BEAR : FORM_NONE);
            return SpellId(ai, bot, m, "cat form", false) ? FORM_CAT : FORM_NONE;
        }
        return FORM_NONE;
    }

    // 引擎为**走位**挂的形态（旅行/水栖/飞行）：准备层不抢 ——
    //   否则会变成“引擎上旅行形态 → 我们每 tick 脱形态”的来回。
    bool DrIsTravelForm(ShapeshiftForm form)
    {
        return form == FORM_TRAVEL || form == FORM_AQUA
            || form == FORM_FLIGHT || form == FORM_FLIGHT_EPIC;
    }

    // 当前形态是不是“角色形态”（猫/熊/枭兽/树）。走位形态永远不算；
    //   没有目标形态（want=FORM_NONE）时，非走位形态都可以摘（喝水/补 buff 用）。
    bool DrInRoleForm(ShapeshiftForm want, ShapeshiftForm cur)
    {
        if (DrIsTravelForm(cur))
            return false;
        if (want == FORM_NONE)
            return true;
        if (want == FORM_DIREBEAR)
            return cur == FORM_DIREBEAR || cur == FORM_BEAR;   // 熊的两种形态都算角色形态
        return want == cur;
    }

    // 包里有没有能喝的（与 `DrinkAction::Execute` 同一份判据：`inventory items` 的 "drink" 组）。
    //   只为“喝水要先脱形态”这一步服务；`BOT_CHEATS=item` 时饮水走作弊法术，不需要包里有水。
    bool DrHasDrink(PlayerbotAI* ai)
    {
        if (!ai || !ai->GetAiObjectContext())
            return false;
        auto* items = ai->GetAiObjectContext()->GetValue<std::list<Item*>>("inventory items", "drink");
        if (!items)
            return false;
        std::list<Item*> const list = items->Get();
        return !list.empty();
    }

    // 这一 tick 该不该按坦克图跑（`Spec` 里 Protection 同时是战士/圣骑士 ⇒ 必须看职业）。
    TankKind TankKindOf(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !m)
            return TankKind::None;
        if (bot->getClass() == CLASS_WARRIOR && m->spec == Spec::Protection)
            return TankKind::WarriorProt;
        // 野性只有一个 Spec 值（猫/熊共用 Feral）⇒ 按**稳定角色**区分（站长口径）：
        //   不为熊新造 Spec，也不另写一套 FSM。`DrResolveRole()` 把“当前熊形态 / 场景坦克 /
        //   真实坦克职责 / 已记录的熊角色”合成一个判据 —— 熊脱形态喝水/补 buff 后仍然是熊
        //   （否则 TankKindOf 跟着形态一起丢，准备层会把坦克变猫）。
        if (bot->getClass() == CLASS_DRUID && m->spec == Spec::Feral
            && DrResolveRole(ai, m) == 2)
            return TankKind::Bear;
        // [2026-11-01 站长口径] **防护骑**：`Spec::Protection` 同时是战士/圣骑士 ⇒ 必须看职业。
        //   惩戒骑是 `Spec::Retribution`（走 TickRetFsm），两个分支互斥、谁也不进谁的图。
        //   没有形态/姿态可等 ⇒ 不需要"按形态区分"的额外标记（与德鲁伊不同）。
        if (bot->getClass() == CLASS_PALADIN && m->spec == Spec::Protection)
            return TankKind::PaladinProt;
        return TankKind::None;
    }

    // 受伤速率（HP 点/秒，EMA）。Survival 的唯一输入 —— 口径是"下一段窗口会掉多少"，
    //   所以必须能**衰减**：停手/被治疗 2 秒后速率掉到三成，不会因为一次尖刺一直交 CD。
    void TankSampleTaken(BotMem* m, Player* bot, uint32 now)
    {
        if (!m || !bot)
            return;
        uint32 const hp = bot->GetHealth();
        if (!m->tankHpAt)
        {
            m->tankHpAt = now;
            m->tankHp = hp;
            return;
        }
        uint32 const dt = WorldTimer::getMSTimeDiff(m->tankHpAt, now);
        if (dt < 200)              // 采样粒度：同一毫秒级的 tick 不重复算
            return;
        int32 const loss = int32(m->tankHp) - int32(hp);
        // 只累计"掉血"：被治疗抬起来的血不算受伤，否则治疗量会把速率算歪。
        float const inst = (loss > 0) ? float(loss) * 1000.0f / float(dt) : 0.0f;
        float const decay = float(std::exp(-double(dt) / 2000.0));
        m->tankDmgRate = m->tankDmgRate * decay + inst * (1.0f - decay);
        if (m->tankDmgRate < 0.5f)
            m->tankDmgRate = 0.0f;
        m->tankHpAt = now;
        m->tankHp = hp;
    }

    // 多目标时的"仇恨余量"：lead = 我的威胁 / 最高竞争威胁，取**最危险的那只**。
    //   为什么取最小：站长口径是"每只怪都要有仇恨余量"，最差的那只才代表达标与否。
    //   竞争威胁 = 同地图 40 码内其它玩家的威胁（队友 DPS / 假人场景里的对照 DPS bot 都算），
    //   没有竞争者时记 99（"没人抢"）。只在 10 秒一条的诊断里算，不进决策路径。
    //   ⚠ 读法（与 `AttackAction::WaitingForTankThreat` 同一条，别搞反方向）：
    //     威胁表挂在**被威胁的那一方**身上 ⇒ "我对这只怪的仇恨" = `add->getThreatManager().getThreat(我)`。
    //     （`bot->getThreatManager().getThreat(add)` 读到的是"这只怪对我的仇恨"，玩家的表上基本恒 0。）
    void TankLead(Player* bot, std::vector<Unit*> const& adds,
                  int& outAdds, float& outWorstLead, float& outMinMine)
    {
        outAdds = 0;
        outWorstLead = 0.0f;
        outMinMine = 0.0f;
        if (!bot || !bot->GetMap())
            return;
        Map::PlayerList const& players = bot->GetMap()->GetPlayers();
        for (Unit* u : adds)
        {
            if (!u || !u->IsAlive())
                continue;
            float const mine = u->getThreatManager().getThreat(bot);
            float rival = 0.0f;
            for (auto it = players.begin(); it != players.end(); ++it)
            {
                Player* p = it->getSource();
                if (!p || p == bot || !p->IsAlive())
                    continue;
                if (bot->GetDistance(p) > 40.0f)
                    continue;
                float const t = u->getThreatManager().getThreat(p);
                if (t > rival)
                    rival = t;
            }
            ++outAdds;
            float const lead = (rival > 0.0f) ? (mine / rival) : (mine > 0.0f ? 99.0f : 0.0f);
            if (outAdds == 1 || lead < outWorstLead)
                outWorstLead = lead;
            if (outAdds == 1 || mine < outMinMine)
                outMinMine = mine;
        }
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **防护骑动作表**（细节与两条嘲讽路径见 TickTankFsm 上面的大段注释）
    //
    //   复用（不重新发明）：`AuraStacks`（自身 buff 的"任意 rank 叠层"查询）、`TryCastSelf`
    //     （自身增益）、`CastFirst`（吃名字的目标技能）、`SpellId`/`SpellIdAtRank`
    //     （蓝量降级与 1 级奉献）、`CastSelfCenteredId`（自身中心 AoE，惩戒/神圣骑已共用）、
    //     `Ready`/`GcdActive`、`TP`。
    // ==========================================================================

    // 自身某个 buff 在不在（按名字 → 最高 rank，链条自动覆盖各 rank；与 AuraStacks 同一份解析）
    bool PalBuffUp(PlayerbotAI* ai, Player* bot, BotMem* m, char const* name)
    {
        return AuraStacks(ai, bot, m, name, bot) > 0;
    }

    // [2026-11-01 站长口径] 光环"二选一"的判据：**按已有光环判断** —— bot 身上已经有任意一个
    //   圣骑士光环（虔诚/惩戒/专注/暗影/冰霜/火焰抗性）就**不再换**，避免把惩戒光环/专注光环顶掉。
    //   （防护骑默认给虔诚光环，但那只是"一个都没挂"时的默认值，不是优先级。）
    bool PalAuraUp(PlayerbotAI* ai, Player* bot, BotMem* m)
    {
        static char const* kPalAuras[] = {
            "devotion aura", "retribution aura", "concentration aura",
            "shadow resistance aura", "frost resistance aura", "fire resistance aura"
        };
        for (char const* n : kPalAuras)
            if (PalBuffUp(ai, bot, m, n))
                return true;
        return false;
    }

    // 圣印（审判的弹药）：任意一种圣印挂着就算"有"（审判给的是当前圣印的那一发）
    bool PalAnySealUp(PlayerbotAI* ai, Player* bot, BotMem* m, int minRemaining = 0)
    {
        static char const* kSeals[] = {
            "seal of righteousness", "seal of wisdom", "seal of command", "seal of blood",
            "seal of vengeance", "seal of the crusader", "seal of justice", "seal of light"
        };
        for (char const* n : kSeals)
            if (minRemaining > 0 ? TargetAuraRemain(ai, bot, m, n, bot) > minRemaining : PalBuffUp(ai, bot, m, n))
                return true;
        return false;
    }

    // 缺才补（buff 在就不再放，省 GCD）：返回 true = 这一 tick 放了
    bool PalKeepBuff(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        if (!m || !s.bot || PalBuffUp(ai, s.bot, m, name))
            return false;
        return TryCastSelf(ai, m, s, name);
    }

    // [2026-11-01 站长口径·防护骑] 两个"TBC 库里可能不存在"的技能（`hammer of the righteous` /
    //   `hand of reckoning`）只解析一次：`SpellId()` 对解析不出来的名字是**负缓存 + 5 秒重解析**，
    //   每 tick 问一次就会让 `[DPSFSM-IDS] reparse` 刷屏（实测每个名字每 5 秒一条）。
    //   这里一次判定就够：这个场景里"会不会"不会变。
    void PalOptionalIds(PlayerbotAI* ai, BotMem* m)
    {
        if (!m || m->palOptIdsDone)
            return;
        m->palOptIdsDone = true;
        m->palHammerId = SpellId(ai, ai->GetBot(), m, "hammer of the righteous", false);
        m->palReckId = SpellId(ai, ai->GetBot(), m, "hand of reckoning", false);
        if (!m->palHammerId || !m->palReckId)
            sLog.outError("[DPSFSM-TANK] %s 防护骑可选技能：hammer of the righteous=%u "
                "hand of reckoning=%u（0 = 本服法术表里没有/没学会，对应动作自动跳过）",
                ai->GetBot()->GetName(), m->palHammerId, m->palReckId);
    }

    // [2026-11-01 站长口径] **直接对敌人放**的施法入口（嘲讽专用）。
    //   为什么不走 CastChecked：`righteous defense` 在核心里的目标类型是
    //   `TARGET_UNIT_TARGET_FRIENDLY(21)`，`ai->CanCastSpell(敌方目标)` 必然拒，
    //   而 CastChecked 的"自修复"分支会把它改打自己 ⇒ 永远放不出、也看不到真实结果。
    //   这里按站长口径**原样对敌人 CastSpell**，成功/失败如实返回：成功记 `rd`（核心将来支持
    //   重定向时这条直接生效），失败由调用方回落到真实语义，并留一条 30 秒节流的诊断。
    bool PalCastOnEnemyRaw(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name, Unit* enemy)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        if (!m || !s.bot || !enemy || !enemy->IsAlive())
            return false;
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        if (!id || !Ready(s.bot, id))
            return false;
        SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
        if (entry && s.bot->HasGCD(entry))
            return false;                     // GCD 没转完：这一手放不出，等下一 tick
        s.bot->SetFacingToObject(enemy);
        SpellCastResult const res = FsmCast(s.bot, __func__, enemy, id, uint32(TRIGGERED_NONE));
        if (res != SPELL_CAST_OK)
        {
            uint32 const nowMs = WorldTimer::getMSTime();
            uint32 const safeNow = nowMs ? nowMs : 1;
            if (!m->tankRdLogAt || WorldTimer::getMSTimeDiff(m->tankRdLogAt, safeNow) >= 30000)
            {
                m->tankRdLogAt = safeNow;
                sLog.outError("[DPSFSM-TANK] %s %s 对敌人直接放被拒：id=%u result=%d"
                    "（核心要求友方目标 ⇒ 回落'对 victim 放'的真实语义）",
                    s.bot->GetName(), name, id, int(res));
            }
            return false;
        }
        ++m->castCount;
        m->castThisTick = true;
        m->lastOk[id] = time(nullptr);
        m->lastCastId = id;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        return true;
    }

    // [2026-11-01 站长口径] 防护骑的嘲讽：三档（对敌人直接放 → 对 victim 放 → hand of reckoning）。
    //   `src` 回填验收字段（rd / rd_help / reckoning）。
    //   ⚠ 第 ② 档是**真实语义**，不是替代口径：核心 `RighteousDefense::OnEffectExecute()` 做的事
    //     就是"把 unitTarget 身上的 attackers 最多转 3 只给施法者" ⇒ unitTarget 必须是
    //     **正在被这些怪打的友方单位**（= enemy 的 victim），否则这一发没有语义。
    bool PalTaunt(PlayerbotAI* ai, BotMem* m, Snapshot& s, Unit* enemy, char const** src)
    {
        if (!m || !enemy || !enemy->IsAlive())
            return false;

        // ① 站长口径：直接对敌人放
        if (PalCastOnEnemyRaw(ai, m, s, "righteous defense", enemy))
        {
            ++m->tankTauntRd;
            ++m->tankTauntRdDir;
            m->tankLastTauntSrc = "rd";
            if (src) *src = "rd";
            return true;
        }

        // ② TBC 真实语义：对"正在被这只怪打"的友方目标放（核心把 attackers 转过来）
        Unit* victim = enemy->GetVictim();
        if (victim && victim != s.bot && victim->IsAlive() && victim->IsInWorld()
            && !sServerFacade.IsHostileTo(s.bot, victim))
        {
            if (TryCast(ai, m, s, "righteous defense", victim))
            {
                ++m->tankTauntRd;
                ++m->tankTauntRdHelp;
                m->tankLastTauntSrc = "rd_help";
                if (src) *src = "rd_help";
                return true;
            }
        }
        else if (victim && victim != s.bot && victim->IsAlive() && victim->IsInWorld())
        {
            // [2026-11-01 实测] 双档都放不出时**说清楚为什么**（30 秒节流）：绝大多数是
            //   "抢仇恨的 DPS 与主坦敌对"（假人场景随机 bot 跨阵营）——
            //   righteous defense 是友方目标法术，对敌对玩家不存在"重定向"这回事。
            //   场景侧的修法：`SimScenario.cpp → PickTankRivalGuid()` 要求同阵营。
            uint32 const nowMs = WorldTimer::getMSTime();
            uint32 const safeNow = nowMs ? nowMs : 1;
            if (!m->tankRdLogAt || WorldTimer::getMSTimeDiff(m->tankRdLogAt, safeNow) >= 30000)
            {
                m->tankRdLogAt = safeNow;
                sLog.outError("[DPSFSM-TANK] %s righteous defense 无法重定向：victim=%s 对我是敌对/"
                    "不可协助（友方目标法术），本轮嘲讽只能靠对目标直接放",
                    s.bot->GetName(), victim->GetName());
            }
        }

        // ③ 没有/放不出 ⇒ hand of reckoning（若学会）。TBC 库里没有 62124 ⇒ id=0，直接跳过
        //    （id 只解析一次，见 `PalOptionalIds()` —— 否则负缓存每 5 秒重解析会刷屏）。
        if (m->palReckId && TryCast(ai, m, s, "hand of reckoning", enemy))
        {
            ++m->tankTauntReck;
            m->tankLastTauntSrc = "reckoning";
            if (src) *src = "reckoning";
            return true;
        }
        return false;
    }

    // [2026-11-01 实测修] **自身保命技直接按 id 放**（`divine protection` 498 / `lay on hands` 633）。
    //   为什么不用 TryCastSelf：`CastChecked` 对"名字没解析出来 / 已会但 CD / CanCastSpell 拒绝"
    //   全都是**静默 false**，于是出现"Survival 进了两次、一次都没放出去、日志里查不到原因"
    //   （实测某一轮 `surv=0`，主坦 20%→12% 被打死）。这里走与 `CastSelfCenteredId` 同一条路
    //   （核心 `Unit::CastSpell(self)`），失败按 10 秒节流记一条**带 result 码**的诊断。
    bool PalCastSelfRaw(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        if (!ai || ai->SkillIssuedThisTick()) return false;
        if (!m || !s.bot)
            return false;
#ifndef MANGOSBOT_TWO
        // TBC Divine Protection is immunity and abandons tanking at any HP.
        if (std::string(name) == "divine protection" && PlayerbotAI::IsTank(s.bot))
            return false;
#endif
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        auto noteFail = [&](char const* why, int result)
        {
            uint32 const nowMs = WorldTimer::getMSTime();
            uint32 const safeNow = nowMs ? nowMs : 1;
            uint32& last = m->tankSurvLogAt[id];
            if (!last || WorldTimer::getMSTimeDiff(last, safeNow) >= 10000)
            {
                last = safeNow;
                sLog.outError("[DPSFSM-TANK] %s 保命技 %s 放不出：%s id=%u result=%d hp=%.0f",
                    s.bot->GetName(), name, why, id, result, double(s.bot->GetHealthPercent()));
            }
            return false;
        };
        if (!id)
            return noteFail("没学会/本服没有这个技能", 0);
        if (!s.bot->HasSpell(id))
            return noteFail("法术书里没有", 0);
        // ⚠ 注意：核心 `WorldObject::IsSpellReady()` **把公共冷却也算进去**
        //   （`if (!m_cooldownMap.IsGlobalCooldownExpired(now)) return false;`）⇒ 这里 false
        //   多半只是"GCD 还在转"，不是真的在 CD 里。Survival 档遇到这种情况**不能就这样交回 Maintain**
        //   （那一手会被仇恨循环拿去放奉献/审判，GCD 永远轮不到保命技）⇒ 调用方改成 Hold 等下一 tick。
        if (!s.bot->IsSpellReady(id))
            return noteFail("公共冷却/技能冷却中", 0);
        SpellEntry const* entry = sServerFacade.LookupSpellInfo(id);
        if (entry && s.bot->HasGCD(entry))
            return false;                   // GCD 没转完：这一手放不出，等下一 tick（不算失败）
        SpellCastResult const res = FsmCast(s.bot, __func__, s.bot, id, uint32(TRIGGERED_NONE));
        if (res != SPELL_CAST_OK)
            return noteFail("核心拒绝", int(res));
        ++m->castCount;
        m->castThisTick = true;
        m->lastOk[id] = time(nullptr);
        m->lastCastId = id;
        PlayerbotAI::RecordSpellCast(s.bot->GetObjectGuid(), id);
        return true;
    }

    // [2026-11-02 站长口径] **防护骑的 Prep 已收敛进统一准备表**（`TickPrepCore` 的 paladin/Protection
    //   分支：righteous fury → holy shield → 光环 → 圣印/祝福），这里不再保留第二套 `PalPrep()`
    //   —— 删掉的就是原来那段"long buff 三件套"，避免同一 tick 两个地方抢着放同一个技能。
    //   仍保留的唯一用途是给 `TickTankFsm` 判"要不要先站对"（只读，不放技能）。

    // 防护骑的"还要不要 Prep"：只判**长 buff**（正义之怒 / 光环），不拿 10 秒一掉的圣盾当条件。
    bool PalNeedPrep(PlayerbotAI* ai, Player* bot, BotMem* m)
    {
        if (!m || !bot)
            return false;
        return !PalBuffUp(ai, bot, m, "righteous fury") || !PalAuraUp(ai, bot, m);
    }

    // 防骑共用的圣印/审判判据：低蓝智慧，Boss正常蓝量十字军。
    // Judgements are triggered effects, not learned spells. Check all TBC ranks.
    bool PalProtJudgementUp(Unit* target, bool wisdom)
    {
        if (!target || !target->IsAlive())
            return false;
        if (wisdom)
            return target->HasAura(20186) || target->HasAura(20354)
                || target->HasAura(20355) || target->HasAura(27164);
        return target->HasAura(21183) || target->HasAura(20188)
            || target->HasAura(20300) || target->HasAura(20301)
            || target->HasAura(20302) || target->HasAura(20303) || target->HasAura(27159);
    }

    bool PalProtBossTarget(Snapshot& s)
    {
        return s.target && s.target->IsAlive() && s.target->GetTypeId() == TYPEID_UNIT
            && sObjectMgr.IsEncounter(s.target->GetEntry(), s.target->GetMapId());
    }

    // Preparation/upkeep and combat must agree on the seal, including a
    // Crusader seal staged for judgement while the global cooldown expires.
    char const* PalProtSeal(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (double(s.power) < TP(m, "prot_mana_low", 25.0))
            return SpellId(ai, s.bot, m, "seal of wisdom", false)
                ? "seal of wisdom" : "seal of righteousness";
        if (PalProtBossTarget(s) && !PalProtJudgementUp(s.target, false)
            && SpellId(ai, s.bot, m, "seal of the crusader", false)
            && (PalBuffUp(ai, s.bot, m, "seal of the crusader")
                || Ready(s.bot, SpellId(ai, s.bot, m, "judgement", false))))
            return "seal of the crusader";
        return "seal of righteousness";
    }

    // [2026-11-17 站长口径] 奉献是**脚下**的地面 AoE：脚边没怪就别放。
    //   意外开怪时坦克还站在原地，旧逻辑照样放 ⇒ 烧空气、白占 GCD，
    //   观感就是"防骑原地奉献、没有先走上去"。判据：当前目标在奉献半径内，或另有 ≥2 只交战怪在半径内。
    bool PalConsecrationWorth(PlayerbotAI* ai, Player* bot, Unit* target, float radius)
    {
        if (!bot || !bot->IsInWorld() || !bot->GetMap())
            return false;
        if (target && target->IsAlive() && target->IsInMap(bot)
            && bot->IsWithinDistInMap(target, radius))
            return true;
        return CountHostilesNear(ai, bot, radius, nullptr, true) >= 2;
    }

    // [2026-11-17 站长口径] 防骑圣疗**可以救别人**：队友（坦克/治疗优先）将死时先救人。
    //   条件：目标血 < `loh_save_hp`(25%)、30 码内、有视线；自己血量由调用方把关（别把自己献掉）。
    bool PalLoHSave(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        Player* bot = s.bot;
        Group* group = bot ? bot->GetGroup() : nullptr;
        if (!bot || !group)
            return false;
        Player* best = nullptr;
        float bestHp = 100.0f;
        float const threshold = float(TP(m, "loh_save_hp", 25.0));
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot))
                continue;
            if (!PlayerbotAI::IsTank(member) && !PlayerbotAI::IsHeal(member))
                continue;
            if (member->GetHealthPercent() >= threshold)
                continue;
            if (bot->GetDistance(member) > 30.0f || !bot->IsWithinLOSInMap(member, true))
                continue;
            if (member->GetHealthPercent() < bestHp)
            {
                bestHp = member->GetHealthPercent();
                best = member;
            }
        }
        if (!best)
            return false;
        return TryCast(ai, m, s, "lay on hands", best);
    }

    bool PalMaintain(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        // [2026-11-17 站长口径] 防骑也按职责给队友补祝福（缺才补，一次一个 GCD）。
        if (PalAssignBlessing(ai, m, s))
            return true;
        bool acted = false;
        double const lowManaPct = TP(m, "prot_mana_low", 25.0);
        bool const lowMana = (double(s.power) < lowManaPct);

        // [2026-11-20 站长口径·防骑奉献] **奉献是防骑仇恨循环的第一手**（与正义之怒/神圣之盾同层：
        //   低于保命/嘲讽/救场，高于圣印维持、审判、锤子等填充），**不再要求"多目标"**：
        //   · 病根：原来 `aoe` = `AoeCount10` >= `tank_aoe_pack` || `AoeCount30` >= ...，
        //     单体 boss / 双目标以外的场合恒为 false ⇒ 防骑整场一次奉献都不放
        //     （云端同一段：`[DPSFSM-TANK] ... kind=protpal adds=1 onme=0 engaged=1` 配
        //      `[DPSFSM-DMG] ... spell=0 name=white/melee` = 只有白字、零法术伤害）；
        //   · 引擎侧的动作（`ProtectionPaladinStrategy` 的 consecration 行）在战斗里够不着：
        //     状态机独占施法权（`[FSM-CASTLOCK] ... 引擎施法被拒`）⇒ 调那边的权重没有意义，
        //     必须落在本 FSM 的仇恨循环里；
        //   · 什么时候不能放：脚边没有怪（`PalConsecrationWorth`：目标不在 `pal_cons_radius` 内
        //     且身边 <2 只交战怪 ⇒ 先走上去；保留 [2026-11-17] "别空放烧 GCD" 的口径）；
        //   · 蓝：`prot_mana_low`(25%) 以上放满级；低蓝只放 `consecration_rank` 的省蓝 rank，
        //     且必须 >= `prot_mana_floor`(10%)；
        //   · 就绪/公共冷却由 `CastSelfCenteredId` 自己判（`Ready` + `HasGCD`）：这一手放不出就
        //     落到下面的维持/填充，下一 tick 再来 ⇒ "开战首次可用时立即施放、之后按 CD 保持"。
        {
            float const consRadius = float(TP(m, "pal_cons_radius", 8.0));
            bool const consWorth = PalConsecrationWorth(ai, s.bot, s.target, consRadius);
            if (consWorth && !lowMana)
            {
                uint32 const consMax = SpellId(ai, s.bot, m, "consecration", false);
                if (consMax && CastSelfCenteredId(ai, m, s, consMax, "consecration"))
                    acted = true;
            }
            else if (consWorth && s.power >= float(TP(m, "prot_mana_floor", 10.0)))
            {
                // 蓝紧时的 1 级奉献：只为了"每只怪都吃到仇恨"，不为了伤害。
                double const consRank = TP(m, "consecration_rank", 1.0);
                uint32 const cons1 = SpellIdAtRank(ai, m, "consecration",
                    uint32(consRank < 1.0 ? 1 : int(consRank)), false);
                if (cons1 && CastSelfCenteredId(ai, m, s, cons1, "consecration"))
                    acted = true;
            }
        }

        bool const boss = PalProtBossTarget(s);
        char const* const seal = PalProtSeal(ai, m, s);
        if (PalKeepBuff(ai, m, s, seal))
            return true;
        // Put the required debuff up before spending GCDs on optional damage.
        // Melee refreshes our judgement; Wisdom need not be consumed repeatedly.
        bool const utilityJudgement = boss || lowMana;
        char const* const judgeSeal = lowMana ? "seal of wisdom" : "seal of the crusader";
        if (utilityJudgement && !PalProtJudgementUp(s.target, lowMana)
            && PalBuffUp(ai, s.bot, m, judgeSeal)
            && CastFirst(ai, m, s, { "judgement" }))
            return true;

        // ② 神圣之盾：**移出 Maintain** —— [2026-11-02 站长口径] 神圣之盾统一由准备/维护入口
        //   （`TickPrepCore` → paladin/Protection 的 `holy shield` 行）负责，判据只有一份，
        //   避免两处各判一次、以后漂移（两条判据同时命中时靠 GCD 挡住，但那是巧合不是设计）。
        // ③ 复仇者之盾：**移出 Maintain** —— [2026-11-08 站长口径] 它是**拉怪起手**，
        //   不能被输出循环消耗 CD（实测：一场里 202 次命中/23.8% 伤害，拉下一波时永远 NOT_READY，
        //   坦克只能站在聚怪点等 CD，整组停死）。拉怪由 PullStrategy 负责出手，这里不再施放。
        // 正义的伤害审判不移除已有辅助审判；低蓝时保留智慧圣印回蓝。
        if (!acted && !lowMana && PalBuffUp(ai, s.bot, m, "seal of righteousness")
            && CastFirst(ai, m, s, { "judgement" }))
            acted = true;
        if (!acted && m->palHammerId && CastFirst(ai, m, s, { "hammer of the righteous" }))
            acted = true;
        return acted;
    }

    // ==========================================================================
    // [2026-11-08 站长口径·坦克焦点] 换焦点 = snapshot + 实际 victim 一起动，缺一不可。
    // --------------------------------------------------------------------------
    // 病根（本轮引入）：Pickup/Taunt 只写了 `s.target = pick/lost`：
    //   · `s.dist` / `s.targetHp` 还是**上一只怪**的读数 ⇒ Maintain 里所有按距离/血量算的判据
    //     （射程、斩杀/DoT、`s.dist > ...`）都在按错的数值算；
    //   · `bot->GetVictim()` 没跟着换 ⇒ 白字挥砍还打在旧目标上，"嘲讽失败 → 继续打仇恨"
    //     有一半落在错的怪身上（正在打队友的那只反而没人接）。
    // 做法：三项（target / targetHp / dist）当场重算；300ms 的计数与仇恨缓存是"对当前目标"的
    //   口径（`scanCacheTarget` 指纹）⇒ 换目标必须让它立刻失效；
    //   再用核心 `Unit::Attack()` 把 victim 切过去（与引擎/真人点攻击同一条路径）。
    //   换 victim 失败时按核心的不对称处置：`_removeAttacker()` 清掉"我还挂在它攻击者集合里"
    //   的残留，再 Attack 一次 —— 与 prio5 抢占里那段 AttackStop 重试同一个根因。
    //   ⚠ 不用 `AttackStop(false, true)`：那会无差别打断读条（坦克自己不读治疗，但没必要开这个口子）。
    // ==========================================================================
    static bool TankFocusTarget(PlayerbotAI* ai, BotMem* m, Snapshot& s, Unit* tgt)
    {
        Player* bot = s.bot;
        if (!bot || !tgt || !tgt->IsAlive() || !tgt->IsInWorld())
            return false;
        if (!bot->IsInWorld() || !bot->GetMap() || bot->GetMap() != tgt->GetMap())
            return false;
        if (!ai::kargath::AllowsTarget(bot, tgt) || ai::kargath::DeferRearPickup(bot, tgt))
            return false;

        s.target = tgt;
        s.targetHp = tgt->GetHealthPercent();
        s.dist = bot->GetDistance(tgt);
        // [2026-11-08 站长口径] 坦克选中的目标 = **全队集火点**（集火是团队行为，
        //   不是每个 bot 各自抢）。其余 DPS 只跟随这个点，且仍受仇恨门约束。
        PublishGroupFocus(bot->GetMap(), tgt, WorldTimer::getMSTime());
        m->scanCacheValid = false;
        m->scanCacheTarget = ObjectGuid();

        // The movement/attack engine reads its own target value. Repair it even
        // when the actual victim has already switched to the rescue target.
        Unit* const previous = bot->GetVictim();
        if (previous && previous != tgt)
            ::AiSetValue<ObjectGuid>(ai->GetAiObjectContext(), "old target", previous->GetObjectGuid());
        ::AiSetValue<ObjectGuid>(ai->GetAiObjectContext(), "current target", tgt->GetObjectGuid());
        bot->SetSelectionGuid(tgt->GetObjectGuid());

        if (bot->GetVictim() == tgt && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
            return true;
        if (bot->IsMounted())
            return false;

        if (bot->Attack(tgt, true))
            return true;

        if (Unit* old = bot->GetVictim())
        {
            bot->MeleeAttackStop(old);      // 停挥砍（保留 old 的 m_attacking 语义由 AttackStop 收尾）
            bot->AttackStop();
        }
        tgt->_removeAttacker(bot);
        return bot->Attack(tgt, true);
    }

#ifdef MANGOSBOT_TWO
    static constexpr char BearChargeSpell[] = "feral charge - bear";
#else
    static constexpr char BearChargeSpell[] = "feral charge";
#endif

    static bool TankChargeInRange(PlayerbotAI* ai, Unit* target, char const* spell)
    {
        Player* bot = ai->GetBot();
        if (bot->getClass() == CLASS_DRUID)
        {
            float maximum = 0.0f, minimum = 0.0f;
            if (!ai->GetSpellRange(spell, &maximum, &minimum, target))
                return false;
            float const distanceSq = bot->GetDistance(target, true, DIST_CALC_NONE);
            return distanceSq >= minimum * minimum && distanceSq <= maximum * maximum;
        }
        float const distance = bot->GetDistance(target);
        return distance >= 8.0f && distance <= 25.0f;
    }

    static Unit* TankInterceptPending(PlayerbotAI* ai, BotMem* m)
    {
        if (!ai || !m || !m->tankInterceptStartedAt)
            return nullptr;
        Player* bot = ai->GetBot();
        Unit* target = ai->GetUnit(m->tankInterceptTarget);
        Unit* victim = target ? target->GetVictim() : nullptr;
        uint32 const now = WorldTimer::getMSTime();
        bool const valid = bot && bot->IsAlive() && !partypos::TankWallAssigned(bot) && !aurahazard::Active(bot) && !partypos::CastCoverActive(bot) && target && target->IsAlive()
            && target->IsInWorld() && target->IsInMap(bot) && target->IsInCombat()
            && PossibleAttackTargetsValue::AllowsTarget(target, bot)
            && victim && victim != bot && victim->GetTypeId() == TYPEID_PLAYER && bot->IsFriend(victim)
            && !PlayerbotAI::IsTank(static_cast<Player*>(victim))
            && TankChargeInRange(ai, target, bot->getClass() == CLASS_DRUID ? BearChargeSpell : "intercept")
            && WorldTimer::getMSTimeDiff(m->tankInterceptStartedAt, now) < 2500;
        if (valid)
            return target;
        m->tankInterceptTarget = ObjectGuid();
        m->tankInterceptStartedAt = 0;
        return nullptr;
    }

    // Ranged rescue uses a bounded stance/GCD intent. Warrior Intercept requires
    // Berserker stance (verified from the actual spell masks); bear keeps bear form.
    static bool TankRescueCharge(PlayerbotAI* ai, BotMem* m, Snapshot& s, Unit* target)
    {
        auto release = [&]()
        {
            m->tankInterceptStartedAt = 0;
            m->tankInterceptTarget = ObjectGuid();
            return false;
        };
        TankKind const kind = TankKindOf(ai, m);
        if (!target || !PossibleAttackTargetsValue::AllowsTarget(target, s.bot)
            || ai::kargath::DeferRearPickup(s.bot, target)
            || partypos::TankWallAssigned(s.bot) || aurahazard::Active(s.bot) || partypos::CastCoverActive(s.bot)
            || (kind != TankKind::WarriorProt && kind != TankKind::Bear))
            return release();
        if (kind == TankKind::Bear && !TankIsBearForm(s.bot))
            return release();

        char const* const spell = kind == TankKind::Bear ? BearChargeSpell : "intercept";
        uint32 const spellId = SpellId(ai, s.bot, m, spell, false);
        SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellId);
        Unit* victim = target->GetVictim();
        // Recheck hard conditions across the stance transition. A simultaneous
        // GCD cannot turn immunity, lost LOS or insufficient rage into a wait.
        if (!target->IsAlive() || !target->IsInWorld() || !target->IsInMap(s.bot)
            || !target->IsInCombat() || !victim || victim == s.bot
            || victim->GetTypeId() != TYPEID_PLAYER || !s.bot->IsFriend(victim)
            || PlayerbotAI::IsTank(static_cast<Player*>(victim))
            || !spellInfo || !TankChargeInRange(ai, target, spell) || !s.bot->IsWithinLOSInMap(target, true)
            || target->IsImmuneToSpell(spellInfo, false, 0, s.bot)
            || s.rage < SpellCost(ai, m, spell))
            return release();

        uint32 const raw = WorldTimer::getMSTime();
        uint32 const now = raw ? raw : 1;
        Unit* pending = TankInterceptPending(ai, m);
        if (pending && pending != target) return release();
        if (!pending)
        {
            if (!Ready(s.bot, spellId)
                || (m->tankInterceptAttemptAt && WorldTimer::getMSTimeDiff(m->tankInterceptAttemptAt, now) < 5000))
                return false;
            m->tankInterceptTarget = target->GetObjectGuid();
            m->tankInterceptStartedAt = now;
            m->tankInterceptAttemptAt = now;
        }

        // Only a known GCD is a bounded wait. Once an actual cast attempt fails,
        // release the intent and continue ordinary pickup/taunt in this same tick.
        if (s.bot->HasGCD(nullptr))
        {
            HoldWait(m, "rescue-charge-gcd");
            return true;
        }
        if (!Ready(s.bot, spellId)) return release();
        if (kind == TankKind::WarriorProt && s.bot->GetShapeshiftForm() != FORM_BERSERKERSTANCE)
        {
            if (TryCastSelf(ai, m, s, "berserker stance")) return true;
            return release();
        }
        if (!TryCast(ai, m, s, spell, target)) return release();
        TankFocusTarget(ai, m, s, target);
        m->tankInterceptStartedAt = 0;
        m->tankInterceptTarget = ObjectGuid();
        ++m->tankPickups;
        return true;
    }

    // Rescue movement keeps the combat focus until a safe path is admitted.
    // A failed taunt must not fall back to attacking the old, already-held mob.
    // [2026-11-17 站长口径] **冲锋开怪**：接战距离够时先冲锋（熊＝野性冲锋，战士＝拦截），
    //   比走过去快，而且冲锋本身带定身/伤害，顺手把仇恨立起来。
    //   只在"还没贴脸、目标当前也没在打我（仇恨没坐稳）"的接战阶段用；已经是我拉的就不冲。
    bool TankChargeOpener(PlayerbotAI* ai, BotMem* m, Snapshot& s, Unit* target)
    {
        if (!ai || !m || !target || !s.bot || !s.bot->IsInWorld())
            return false;
        if (!PossibleAttackTargetsValue::AllowsTarget(target, s.bot))
            return false;
        TankKind const kind = TankKindOf(ai, m);
        if (kind != TankKind::Bear && kind != TankKind::WarriorProt)
            return false;
        if (kind == TankKind::Bear && !TankIsBearForm(s.bot))
            return false;
        if (!target->IsAlive() || !target->IsInWorld() || !target->IsInMap(s.bot))
            return false;
        if (target->GetVictim() == s.bot)                       // 已经在打我：正常贴身，不需要冲
            return false;
        // Out of combat warriors use Charge in Battle Stance; in-combat
        // engagement uses Intercept in Berserker Stance. Costs, cooldowns and
        // the core spell/path checks remain authoritative.
        char const* const spell = kind == TankKind::Bear ? BearChargeSpell
            : (s.bot->IsInCombat() ? "intercept" : "charge");
        if (!TankChargeInRange(ai, target, spell) || !s.bot->IsWithinLOSInMap(target, true))
            return false;
        uint32 const id = SpellId(ai, s.bot, m, spell, false);
        if (!id || !Ready(s.bot, id))
            return false;
        if (s.rage < SpellCost(ai, m, spell))
            return false;
        if (kind == TankKind::WarriorProt)
        {
            ShapeshiftForm const required = s.bot->IsInCombat() ? FORM_BERSERKERSTANCE : FORM_BATTLESTANCE;
            if (s.bot->GetShapeshiftForm() != required)
                return TryCastSelf(ai, m, s, s.bot->IsInCombat() ? "berserker stance" : "battle stance");
        }
        bool const issued = TryCast(ai, m, s, spell, target);
        if (issued)
            sLog.outError("[TANK-OPENER] guid=%u target=%u spell=%u combat=%u",s.bot->GetGUIDLow(),target->GetEntry(),id,uint32(s.bot->IsInCombat()));
        return issued;
    }

    bool TankApproach(PlayerbotAI* ai, BotMem* m, Snapshot& s, Unit* target, bool rescue)
    {
        Player* bot = s.bot;
        if (!target || !target->IsAlive() || !target->IsInMap(bot) || !bot->CanAttack(target)
            || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
        PullStrategy* pull = PullStrategy::Get(ai);
        bool const playerDirected = PossibleAttackTargetsValue::IsPlayerSkullMarked(target, bot)
            || (pull && pull->IsPlayerRangedPullTarget(target));
        if (bot->CanReachWithMeleeAttack(target) && bot->IsWithinLOSInMap(target, true))
        {
            if (rescue && bot->GetVictim() != target) TankFocusTarget(ai, m, s, target);
            return false;
        }
        auto& motion = *bot->GetMotionMaster();
        MovementOwner const moveOwner = rescue && ai::kargath::Active(bot)
            ? MovementOwner::Arena : MovementOwner::Combat;
        MotionMaster::MovementScope movementOwner(motion, moveOwner);
        if (!ai->CanMove() || bot->IsNonMeleeSpellCasted(false, false, true)
            || !motion.CanChangeMovement() || bot->HasAura(29768)) return false;
        if (!playerDirected && (ai::spread::OwnsPosition(bot) || partypos::TankWallAssigned(bot)
            || partypos::TrackedConeEnemy(bot) || partypos::CastCoverActive(bot) || aurahazard::Active(bot)))
            return false;

        ObjectGuid const guid = target->GetObjectGuid();
        uint32 const now = WorldTimer::getMSTime();
        bool const followingTarget = m->tankApproachTarget == guid
            && m->tankApproachSpline == bot->movespline->GetId()
            && motion.OwnsBotMovement(moveOwner) && !bot->movespline->Finalized();
        if (m->tankApproachTarget == guid && m->tankApproachAt
            && WorldTimer::getMSTimeDiff(m->tankApproachAt, now) < 750)
            return followingTarget;
        m->tankApproachTarget = guid;
        m->tankApproachAt = now ? now : 1;
        m->tankApproachSpline = 0;
        float x, y, z;
        float const reach = bot->GetCombinedCombatReach(target, true) * 0.9f;
        // [2026-11-19 站长口径·S1] 目标自己不是 idle 禁区：以前默认 false ⇒ 正在打/要打的这只
        //   也按 `GetCombatReach() + IDLE_MOB_MARGIN(8.0)` 算包络，而近战点必然落在它自己的包络里
        //   ⇒ `phase=no-safe-position` 自锁（只转身不走）。只放宽目标本身，其余检查全保留。
        bool const admittedTarget = partypos::AdmitApproachTarget(bot, target);
        bool const solverOk = partypos::FindNearestCombatPosition(bot, target, 0.0f, reach, x, y, z,
            false, playerDirected, admittedTarget, playerDirected);
        bool const moveOk = solverOk && (playerDirected || ai::pullback::MoveAllowed(bot, x, y, z));
        bool moving = false;
        if (moveOk)
        {
            uint32 const previousSpline = bot->movespline->GetId();
            motion.MovePoint(0, Position(x, y, z, 0.0f), FORCED_MOVEMENT_RUN, 0.0f, true, guid);
            moving = motion.OwnsBotMovement(moveOwner) && !bot->movespline->Finalized()
                && (followingTarget || previousSpline != bot->movespline->GetId());
            if (moving)
                m->tankApproachSpline = bot->movespline->GetId();
        }
        {
            // 下一轮 A/B 用：admitted=1 是否真的发生、求解/`MoveAllowed` 哪一段在拦。
            static thread_local std::map<uint32, uint32> s_approachLogAt;   // guid → 上次打印 ms（按地图线程隔离）
            uint32 const rawNow = WorldTimer::getMSTime();
            uint32 const logNow = rawNow ? rawNow : 1;
            uint32& lastLog = s_approachLogAt[bot->GetGUIDLow()];
            if ((admittedTarget || !solverOk || !moveOk)
                && (!lastLog || WorldTimer::getMSTimeDiff(lastLog, logNow) >= 5000))
            {
                lastLog = logNow;
                sLog.outError("[TANK-APPROACH] bot=%u target=%u admitted=%d dist=%.1f reason=%s solver=%d move=%d started=%d skull=%d tcombat=%d bcombat=%d",
                    bot->GetGUIDLow(), target->GetGUIDLow(), admittedTarget ? 1 : 0, bot->GetDistance(target),
                    admittedTarget ? (bot->GetVictim() == target ? "victim" : "current-target") : "-",
                    solverOk ? 1 : 0, moveOk ? 1 : 0, int(moving),
                    int(PossibleAttackTargetsValue::IsSkullMarked(target, bot)),
                    target->IsInCombat() ? 1 : 0, bot->IsInCombat() ? 1 : 0);
            }
        }
        if (!solverOk || !moveOk)
        {
            time_t const stamp = time(nullptr);
            if (!m->lastCloseTry || stamp - m->lastCloseTry >= 5)
            {
                m->lastCloseTry = stamp;
                auto const* pull = ai::pullback::Inspect(bot);
                sLog.outError("[DPSFSM-TANK-MOVE] bot=%s target=%u rescue=%d dist=%.1f los=%d phase=no-safe-position pullback=%d scanned=%u routesKnown=%d obstacles=%u",
                    bot->GetName(), target->GetGUIDLow(), rescue ? 1 : 0, bot->GetDistance(target),
                    bot->IsWithinLOSInMap(target, true) ? 1 : 0, pull ? 1 : 0,
                    pull ? pull->scanned : 0, pull && pull->routesKnown ? 1 : 0,
                    pull ? uint32(pull->obstacles.size()) : 0);
            }
        }
        return moving;
    }

    static bool TryTankSkullApproach(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        Player* bot = s.bot;
        Group* group = bot->GetGroup();
        if (!group) return false;

        int const skullIndex = RtiTargetValue::GetRtiIndex("skull");
        ObjectGuid const skullGuid = group->GetTargetIcon(skullIndex);
        if (!skullGuid) return false;
        Unit* skull = ai->GetUnit(skullGuid);
        bool const playerMarked = group->IsPlayerTargetIcon(skullIndex);
        if (!skull || !bot->CanAttack(skull)
            || (!playerMarked && (!bot->IsInCombat() || !partypos::EngagedByParty(bot, skull)))
            || ai::kargath::DeferRearPickup(bot, skull)
            || !PossibleAttackTargetsValue::IsPossibleTarget(skull, bot, sPlayerbotAIConfig.sightDistance, false)) return false;

        // Follow an already selected skull, or switch to one this tank is holding.
        Unit* victim = skull->GetVictim();
        Unit* selected = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (!playerMarked && skull != s.target && skull != selected && victim != bot) return false;
        if (victim && victim != bot && victim->GetTypeId() == TYPEID_PLAYER
            && bot->IsFriend(victim) && PlayerbotAI::IsTank(static_cast<Player*>(victim))) return false;

        if (bot->CanReachWithMeleeAttack(skull) && bot->IsWithinLOSInMap(skull, true))
        {
            if (bot->GetVictim() != skull || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
                return TankFocusTarget(ai, m, s, skull);
            return false;
        }

        if (!TankApproach(ai, m, s, skull, false)) return false;
        if (bot->GetVictim() != skull)
            TankFocusTarget(ai, m, s, skull);
        return true;
    }

    ai::dpsfsm::TickResult TickTankFsm(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        Player* bot = s.bot;
        TankKind const kind = TankKindOf(ai, m);
        if (kind == TankKind::None)
            return TickResult::Decline;
        if (s.target && (!ai::kargath::AllowsTarget(bot, s.target) || ai::kargath::DeferRearPickup(bot, s.target)))
            if (Unit* boss = ai::kargath::ActiveBoss(bot))
                TankFocusTarget(ai, m, s, boss);

        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const now = nowMs ? nowMs : 1;
        TankSampleTaken(m, bot, now);
        // Evaluate rescue/pickup before optional upkeep; required tank form is
        // still admitted by Prep below, while ordinary buffs cannot delay rescue.
        // [2026-11-01 站长口径·防护骑] 可选技能 id 一次结算（见 PalOptionalIds()）
        if (kind == TankKind::PaladinProt)
            PalOptionalIds(ai, m);

        // 敌人列表与 pack 统计/场景目标同一份过滤：假人场景只有"声明过的假人"，
        //   副本里退回"附近可攻击目标"（不改变原行为）。
        std::vector<Unit*> adds;
        CountHostilesNear(ai, bot, float(TP(m, "tank_scan_range", 30.0)), &adds, true);
        Unit* sharedBoss = ai::dpsfsm::CuratorFocusTarget(bot);
        if (sharedBoss && sharedBoss->GetEntry() == 15691
            && AttackAction::UsesRankedTankCeiling(sharedBoss, bot))
            adds.assign(1, sharedBoss);
        else
            sharedBoss = nullptr;

        // [2026-11-02 修·副本加怪接管] `tank_pickup_adds`（默认 1）：
        //   除了"零仇恨的新怪"，fresh），也要接管"正在打队友、但不在我身上"的怪（rescue）。
        //   实测 onme=3 / adds=12 时另外 9 只在打队友，坦克却只盯零仇恨的站桩怪 ⇒ 队友被打死。
        //   设 0 = 回旧行为（只接管 fresh），便于 A/B。
        double const tankPickupAdds = TP(m, "tank_pickup_adds", 1.0);
        int onMe = 0;
        Unit* lost = nullptr;       // 已经有我的仇恨、但 victim 确实在打别人（丢仇恨）
        Unit* fresh = nullptr;      // 全新目标：我还没有任何威胁（加怪接管）
        Unit* rescue = nullptr;     // 正在打队友、却不在我身上的怪（优先接管）
        Unit* lowThreat = nullptr;
        float lowestLead = 0.0f;
        float lostDist = 1.0e9f, freshDist = 1.0e9f, rescueDist = 1.0e9f;
        // [2026-11-08 站长口径] 坦克接管目标**按优先级表排序**，不能只看距离：
        //   实测 557：召唤者 18313(priority=3) 站在坦克 2 码外 962 秒没被选中，
        //   坦克一直去接管 0 优先级的召唤物 ⇒ 召唤者无限供货。
        int lostTier = -1, freshTier = -1, rescueTier = -1;
        for (Unit* u : adds)
        {
            if (!u || !u->IsAlive() || !PossibleAttackTargetsValue::AllowsTarget(u, bot))
                continue;
            float const mine = u->getThreatManager().getThreat(bot);
            if (partypos::EngagedByParty(bot, u) && tanksplit::Decide(bot, u).take)
            {
                float const lead = tanksplit::ThreatLead(*u, *bot);
                if ((!lowThreat || lead < lowestLead) && !tanksplit::HasSecuredMob(*u, *bot, lead)
                    && (u->GetVictim() == bot || !tanksplit::GiveWayToIdlePeer(bot, u)))
                {
                    lowThreat = u;
                    lowestLead = lead;
                }
            }
            if (u->GetVictim() == bot)
            {
                ++onMe;
                continue;
            }
            if (ai::kargath::DeferRearPickup(bot, u)) continue;
            // [2026-11-20 站长口径·双坦分流] 归属判据统一在 `tanksplit::Decide()`（见 TankSplit.h）：
            //   队友坦只拉着 1 只 ⇒ 继续跳过（[2026-11-17] 的"不抢"口径不变）；
            //   他同时拉着 >=2 只 ⇒ 他超载，这只**允许我接**（否则先手那名坦把两只都拉住后，
            //   另一名坦被这条判据永久挡在外面 ⇒ 两只怪的 victim 永远是同一个人）。
            //   单坦/队友坦不在附近 ⇒ why=single-tank，判据恒为"可以接"，与改动前一致。
            if ((u == sharedBoss && tanksplit::HeldByPeer(bot, u)) || !tanksplit::Decide(bot, u).take)
                continue;
            // 读法见 TankLead() 的注释：威胁表挂在"被威胁的那一方"身上。
            float const d = bot->GetDistance(u);
            int const tier = PossibleAttackTargetsValue::ThreatTier(u, bot);
            // [2026-11-02 修] victim 是队友（友方玩家）且不是我 ⇒ 这只怪正在打队友。
            // [2026-11-08] **候选一律算**（与 `tank_pickup_adds` 开关解耦）：开关只决定
            //   "要不要为 rescue 进 Pickup"；嘲讽失败后的回落也要知道谁是救援目标。
            {
                Unit* const v = u->GetVictim();
                Player* const pv = (v && v->GetTypeId() == TYPEID_PLAYER) ? static_cast<Player*>(v) : nullptr;
                if (((pv && pv != bot && bot->IsFriend(pv)) || ai::IsPartyEscort(bot, v))
                    && (tier > rescueTier || (tier == rescueTier && d < rescueDist)))
                {
                    rescueTier = tier;
                    rescueDist = d;
                    rescue = u;
                }
            }
            if (mine > 0.0f)
            {
                if (tier > lostTier || (tier == lostTier && d < lostDist))
                {
                    lostTier = tier;
                    lostDist = d;
                    lost = u;
                }
            }
            else if (tier > freshTier || (tier == freshTier && d < freshDist))
            {
                // [2026-11-20 站长口径·双坦分流] 我手里已经有怪、而队里还有**空着的**坦克 ⇒
                //   这只新怪先让给他（他 kGiveWayMs 内没接手，我照旧拉，绝不把怪晾着）。
                if (tanksplit::GiveWayToIdlePeer(bot, u))
                    continue;
                freshTier = tier;
                freshDist = d;
                fresh = u;
            }
        }

        // ---- ① Prep：姿态 / 形态 / 长 buff（没有敌人也要补，开打前先站对）----
        bool needPrep = false;
        if (kind == TankKind::WarriorProt)
            needPrep = (bot->GetShapeshiftForm() != FORM_DEFENSIVESTANCE);
        else if (kind == TankKind::PaladinProt)
            // [2026-11-01 站长口径] 防骑没有姿态/形态，"站对"= 正义之怒 + 光环（长 buff）；
            //   神圣之盾 10 秒一掉，**不**拿它当 Prep 条件（否则 Taunt/Pickup 的窗口会被 Prep 吃掉），
            //   它的日常维持归 Maintain（`PalMaintain` ②）。
            needPrep = PalNeedPrep(ai, bot, m);
        else
            needPrep = !TankIsBearForm(bot);

        // ---- ② Survival：按"预期受到伤害"触发（受伤速率 × 下一段窗口），不是当前血量 ----
        double const windowSec = TP(m, "tank_surv_window", 4.0);
        double const projected = double(bot->GetHealth()) - double(m->tankDmgRate) * windowSec;
        double const floorHp = double(bot->GetMaxHealth()) * TP(m, "tank_surv_floor", 35.0) / 100.0;
        bool const expectedDying = (m->tankDmgRate > 0.0f && projected <= floorHp);
        bool const veryLow = (bot->GetHealthPercent() <= float(TP(m, "tank_surv_emerg", 20.0)));

        bool const survivalNeeded = (bot->IsInCombat() || !adds.empty()) && (expectedDying || veryLow);
        if (survivalNeeded)
        {
            m->tankInterceptStartedAt = 0;
            m->tankInterceptTarget = ObjectGuid();
        }
        else if (Unit* pending = TankInterceptPending(ai, m))
        {
            if (TankRescueCharge(ai, m, s, pending))
                return m->castThisTick ? TickResult::Acted : TickResult::Hold;
            // False means a hard failure already released the intent. Continue
            // into ordinary pickup/taunt/mitigation instead of swallowing the tick.
        }

        // Admit the opener before defensive-stance upkeep, otherwise each
        // preparation tick undoes the stance required by Charge/Intercept.
        if (!survivalNeeded && !rescue && TankChargeOpener(ai,m,s,s.target))
            return m->castThisTick ? TickResult::Acted : TickResult::Hold;

        State st = State::Maintain;
        if (survivalNeeded)
            st = State::Survival;
        else if (adds.empty())
            st = State::Idle;
        else if (needPrep)
            st = State::Prep;
        else if (fresh || (tankPickupAdds >= 1.0 && rescue))
            st = State::Pickup;
        else if (lost)
            st = State::Taunt;

        if (st == State::Prep && TickUpkeep(ai, m, s, /*requiresTankForm=*/true) == TickResult::Acted)
            return TickResult::Acted;

        if (st == State::Maintain && adds.size() == 1)
        {
            Unit* const shared = adds.front();
            if (tanksplit::HeldByPeer(bot, shared) && PossibleAttackTargetsValue::AllowsTarget(shared, bot)
                && PossibleAttackTargetsValue::CanReachTarget(shared, bot, false))
            {
                if (bot->GetVictim() != shared || s.target != shared)
                    TankFocusTarget(ai, m, s, shared);
                if (TankApproach(ai, m, s, shared, false))
                    return HoldWait(m, "tank-assist-approach");
            }
        }

        char const* tauntName = (kind == TankKind::WarriorProt) ? "taunt" : "growl";
        bool acted = false;

        // [2026-11-17 站长口径] **防骑圣疗允许救急**：队友（坦克/治疗优先）将死时，先救人再说仇恨。
        //   自己血量还在安全线以上才用；圣疗耗光蓝，所以只在"真的要死"时出手一次。
        if (kind == TankKind::PaladinProt
            && bot->GetHealthPercent() > float(TP(m, "loh_self_floor", 25.0))
            && TP(m, "tank_loh", 1.0) >= 1.0 && PalLoHSave(ai, m, s))
        {
            ++m->tankSurvivals;
            acted = true;
        }

        // Idle can mean the selected skull is outside the local pickup scan.
        // Rescue, pickup, survival and required preparation retain priority.
        if (!acted && !needPrep && !rescue && (st == State::Maintain || st == State::Idle)
            && TryTankSkullApproach(ai, m, s))
            return HoldWait(m, "tank-skull-approach");

        if (!acted && st == State::Maintain && TickUpkeep(ai, m, s) == TickResult::Acted)
            return TickResult::Acted;

        switch (st)
        {
            case State::Idle:
                break;

            case State::Prep:
                // [2026-11-02 站长口径] **坦克 Prep 分支已删除**：形态/姿态/正义之怒/神圣之盾/光环
                //   统一由本函数开头那一次 `TickUpkeep()` 负责。走到这里还判"没站对"= 这一 tick
                //   补不上（GCD/退避/没学会）⇒ 照常打仇恨，绝不空转（原行为也是这样兜底的）。
                acted = false;
                st = (adds.empty() ? State::Idle : State::Maintain);
                break;

            case State::Survival:
                // 战士：盾墙 → 破釜（都是"预期要被打死"才交，CD 3~5 分钟）
                // 熊：狂暴回复 → 生存本能；⚠ **不默认开树皮**（会变回人形，丢熊形态的护甲/生命/仇恨）
                if (kind == TankKind::WarriorProt)
                {
                    if (CastFirst(ai, m, s, { "shield wall" })) { ++m->tankSurvivals; acted = true; }
                    else if (CastFirst(ai, m, s, { "last stand" })) { ++m->tankSurvivals; acted = true; }
                    else if (bot->GetShapeshiftForm() != FORM_DEFENSIVESTANCE)
                        acted = TryCastSelf(ai, m, s, "defensive stance");
                }
                else if (kind == TankKind::PaladinProt)
                {
                    // [2026-11-01 站长口径] 防骑：divine protection → `tank_surv_emerg` 第二档
                    //   lay on hands（**圣疗只留给"真的要死"**）→ holy shield（掉了补）。
                    //   ⚠ 顺序是实测修正：原来把 holy shield 放在圣疗前面，而神圣之盾 10 秒一掉，
                    //   于是"真的要死"那一刻总是先用一次 GCD 补盾、圣疗永远轮不到 ——
                    //   实测第 1 轮主坦 15% 血被两只怪打死（deaths=1），日志里 `lay on hands`
                    //   一次都没被问过。现在 veryLow 时圣疗**先于**补盾。
                    if (PalCastSelfRaw(ai, m, s, "divine protection")) { ++m->tankSurvivals; acted = true; }
                    else if (veryLow && TP(m, "tank_loh", 1.0) >= 1.0
                        && PalCastSelfRaw(ai, m, s, "lay on hands"))
                    {
                        ++m->tankSurvivals;
                        acted = true;
                    }
                    else if (PalKeepBuff(ai, m, s, "holy shield"))
                        acted = true;
                    // [2026-11-01 实测修] **保命技这一手放不出时 Hold，不交回 Maintain**：
                    //   核心 `IsSpellReady()` 把 GCD 也算进去，而坦克几乎每个 GCD 都在放仇恨技 ⇒
                    //   "进 Survival 那一刻 GCD 正好在转"是常态。原来直接退回 Maintain，那一手就被
                    //   仇恨循环拿去放奉献/审判（把 GCD 继续占住），保命技永远轮不到 ——
                    //   实测第 4/6 轮 `divine protection` id=5573 一次都没放出去、主坦 18%→14%→死。
                    //   Hold 只空这一手，下一 tick GCD 一转好就真放（`holdIntent` 已登记）。
                    if (!acted && GcdLocked(s))
                    {
                        m->state = State::Survival;
                        return HoldWait(m, "pal-survival-gcd");
                    }
                }
                else
                {
                    if (CastFirst(ai, m, s, { "frenzied regeneration" })) { ++m->tankSurvivals; acted = true; }
                    else if (CastFirst(ai, m, s, { "survival instincts" })) { ++m->tankSurvivals; acted = true; }
                }
                // CD 都在转：保命交给治疗/走位（不归这层），仇恨照打（不站桩）
                if (!acted)
                    st = State::Maintain;
                break;

            case State::Pickup:
            {
                // [2026-11-02 修·副本加怪接管] 优先接管"正在打队友"的怪（rescue），
                //   其次才是零仇恨的新怪（fresh，可能只是站着没动的）。
                //   为什么：实测 onme=3 / adds=12 时剩下 9 只在打队友，坦克只盯最近的零仇恨怪
                //   ⇒ 队友先死；而去拉站桩怪又会把旁边整间房拉过来。
                Unit* const pick = (tankPickupAdds >= 1.0 && rescue) ? rescue : fresh;
                float const pickDist = (pick && pick == rescue) ? rescueDist : freshDist;
                if (!pick)
                {
                    st = State::Maintain;
                    break;
                }
                // [2026-11-12 站长口径] 真人队长在队 ⇒ 机器人不主动开怪：`fresh`（还没人打、
                //   只是站着的怪）一律不拉，起手交给人类队长；`rescue`（怪已经在打队友）照常救场。
                if (ai->GroupLedByHuman() && !rescue)
                {
                    st = State::Maintain;
                    break;
                }
                // [2026-11-12 修·救场与拉怪来回切] 先试着真正出手，**出手成功后才切焦点**。
                //   原来先 `TankFocusTarget(pick)` 再试冲锋/嘲讽/远程拉：pick 够不着时焦点已经
                //   切过去（当前正在拉的怪被丢），下一 tick 又切回来 —— 这就是站长说的来回切换。
                if (TankRescueCharge(ai, m, s, pick))
                {
                    acted = true;
                    break;
                }
                // Intercept failed/released: Taunt requires defensive stance.
                if (kind == TankKind::WarriorProt && bot->GetShapeshiftForm() != FORM_DEFENSIVESTANCE
                    && TryCastSelf(ai,m,s,"defensive stance")) { acted=true; break; }
                // ① 怪已经在打别人（DPS 先手/加怪）⇒ 嘲讽最快
                if (pickDist <= float(TP(m, "tank_taunt_range", 28.0)) && pick->GetVictim())
                {
                    // [2026-11-01 站长口径] 防骑没有 taunt/growl：走 `PalTaunt()` 的三档（rd 优先）
                    if (kind == TankKind::PaladinProt)
                    {
                        char const* tsrc = nullptr;
                        if (PalTaunt(ai, m, s, pick, &tsrc))
                        {
                            ++m->tankTaunts;
                            ++m->tankPickups;
                            TankFocusTarget(ai, m, s, pick);
                            acted = true;
                            break;
                        }
                    }
                    else if (CastFirst(ai, m, s, { tauntName }, pick))
                    {
                        ++m->tankTaunts;
                        ++m->tankPickups;
                        TankFocusTarget(ai, m, s, pick);
                        acted = true;
                        break;
                    }
                }
                // ② 远程拉：战士 投掷/射击；熊 精灵之火（凶猛）；防骑 复仇者之盾 → 审判
                //    [2026-11-01 站长口径] 复仇者之盾的**弹射由法术自身处理**（不在这里选第二目标）；
                //    CD 中就审判（10 秒、不吃蓝），再不行回落到嘲讽（上面 ① 已经试过一次）。
                if (kind == TankKind::WarriorProt)
                {
                    if (!bot->IsInCombat() && !pick->IsInCombat()
                        && CastFirst(ai, m, s, { "shoot", "throw" }, pick))
                    { ++m->tankPickups; TankFocusTarget(ai, m, s, pick); acted = true; }
                }
                else if (kind == TankKind::PaladinProt)
                {
                    // [2026-11-08 站长口径] 复仇者之盾只做拉怪起手，不在这里抢 CD：
                    //   拾取阶段直接用审判，够不到就交给上层走位接触。
                    if (CastFirst(ai, m, s, { "judgement" }, pick)) { ++m->tankPickups; TankFocusTarget(ai, m, s, pick); acted = true; }
                }
                else if (CastFirst(ai, m, s, { "faerie fire (feral)" }, pick)) { ++m->tankPickups; TankFocusTarget(ai, m, s, pick); acted = true; }
                // ③ 拉不到（没远程/够不着）：按常规仇恨打，交给上层走位去接触
                if (!acted)
                    st = State::Maintain;
                break;
            }

            case State::Taunt:
                if (!lost)
                {
                    st = State::Maintain;
                    break;
                }
                // [2026-11-12 修·来回切换] 同样先出手、成功后再切焦点：嘲讽/拦截放不出时
                //   不动当前目标（继续把仇恨打回旧目标），避免焦点在 lost/rescue 之间来回跳。
                if (TankRescueCharge(ai, m, s, lost))
                {
                    acted = true;
                    break;
                }
                if (kind == TankKind::WarriorProt && bot->GetShapeshiftForm() != FORM_DEFENSIVESTANCE
                    && TryCastSelf(ai,m,s,"defensive stance")) { acted=true; break; }
                // **只对"确实在打别人"的目标嘲讽**（站点口径：对已经在自己身上的目标无效）
                if (kind == TankKind::PaladinProt)
                {
                    // [2026-11-01 站长口径] 防骑：righteous defense（对目标直接放，放不出退真实语义）
                    //   → hand of reckoning（若学会）。两条都不行就照常打仇恨（嘲讽不是唯一手段）。
                    if (lostDist <= float(TP(m, "tank_taunt_range", 28.0)))
                    {
                        char const* tsrc = nullptr;
                        if (PalTaunt(ai, m, s, lost, &tsrc))
                        {
                            ++m->tankTaunts;
                            TankFocusTarget(ai, m, s, lost);
                            acted = true;
                            break;
                        }
                    }
                    st = State::Maintain;
                    break;
                }
                if (lostDist <= float(TP(m, "tank_taunt_range", 28.0))
                    && CastFirst(ai, m, s, { tauntName }, lost))
                {
                    ++m->tankTaunts;
                    TankFocusTarget(ai, m, s, lost);
                    acted = true;
                    break;
                }
                // [2026-11-12] 嘲讽放不出（CD / 没学会 / 免疫 / 超距）时**不切目标**：
                //   继续把仇恨打回 lost 身上（lost 的威胁本来就在我这儿，打回来比换目标快）；
                //   以前这里一律 `TankFocusTarget(rescue ?: lost)`，会在两只怪之间来回跳。
                st = State::Maintain;
                break;

            case State::Maintain:
            default:
                break;
        }

        if (!acted && !survivalNeeded && !needPrep && rescue && tankPickupAdds >= 1.0
            && TankApproach(ai, m, s, rescue, true))
            return HoldWait(m, "tank-rescue-approach");

        if (!acted && kind == TankKind::WarriorProt && bot->IsInCombat())
        {
            char const* const reflection = "spell reflection";
            uint32 const reflectionId = SpellId(ai, bot, m, reflection);
            if (Ready(bot, reflectionId) && bot->GetShield(true) && !bot->HasAura(reflectionId)
                && s.rage >= SpellCost(ai, m, reflection))
            {
                constexpr uint32 reflectionWindowMs = 1500;
                auto targetsTank = [bot](Unit* enemy)
                {
                    if (!enemy || !enemy->IsAlive() || !enemy->IsInWorld()
                        || enemy->GetMap() != bot->GetMap() || !sServerFacade.IsHostileTo(bot, enemy))
                        return false;

                    Spell const* cast = enemy->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                    return cast && cast->getState() == SPELL_STATE_CASTING
                        && cast->m_targets.getUnitTargetGuid() == bot->GetObjectGuid()
                        && cast->GetCastedTime() > 0 && cast->GetCastedTime() <= reflectionWindowMs
                        && IsReflectableSpell(cast->m_spellInfo) && !IsAreaOfEffectSpell(cast->m_spellInfo);
                };
                auto const& attackers = bot->getAttackers();
                if (targetsTank(s.target) || std::any_of(attackers.begin(), attackers.end(), targetsTank)
                    || std::any_of(adds.begin(), adds.end(), targetsTank))
                    acted = TryCastSelf(ai, m, s, reflection);
            }
        }

        // ---- ③ Maintain：仇恨循环（"其余"那一档；多目标优先群体仇恨）----
        if (st == State::Maintain && !acted)
        {
            if (s.casting)
            {
                m->state = State::Maintain;
                return HoldWait(m, "tanking");
            }

            if (lowThreat && !rescue && bot->CanReachWithMeleeAttack(lowThreat))
                TankFocusTarget(ai, m, s, lowThreat);

            int const aoePack = int(TP(m, "tank_aoe_pack", 2.0));
            // [2026-11-02 修] 群拉判据同样只看"已进战"（原来 adds.size() 把站桩怪也算进来）。
            bool const aoe = (AoeCount10(s, m) >= aoePack) || (AoeCount30(s, m) >= aoePack);
            int const rage = s.rage;

            if (kind == TankKind::WarriorProt)
            {
                // Maintain mitigation on engaged enemies, including a single boss.
                // A queued next-swing cleave must not starve these GCD actions.
                auto debuffRadius = [&](char const* name) -> float
                {
                    uint32 const id = SpellId(ai, bot, m, name, false);
                    SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(id);
                    float radius = 0.0f;
                    if (spell)
                        for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                            if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[effect]))
                                radius = std::max(radius, GetSpellRadius(entry));
                    return radius;
                };
                float const thunderRadius = debuffRadius("thunder clap");
                float const demoRadius = debuffRadius("demoralizing shout");
                bool needThunder = false, needDemo = false;
                auto considerDebuffs = [&](Unit* enemy)
                {
                    if (!enemy || !enemy->IsAlive() || !enemy->IsInCombat()) return;
                    float const distance = bot->GetDistance(enemy);
                    if (thunderRadius > 0.0f && distance <= thunderRadius && TargetAuraRemain(ai, bot, m, "thunder clap", enemy) <= 3000)
                        needThunder = true;
                    if (demoRadius > 0.0f && distance <= demoRadius && TargetAuraRemain(ai, bot, m, "demoralizing shout", enemy) <= 3000)
                        needDemo = true;
                };
                considerDebuffs(s.target);
                for (Unit* enemy : adds) considerDebuffs(enemy);
                if (needThunder && TP(m, "tank_thunder_clap", 1.0) >= 1.0
                    && rage >= SpellCost(ai, m, "thunder clap")
                    && CastSelfCentered(ai, m, s, "thunder clap"))
                    acted = true;
                else if (needDemo && rage >= SpellCost(ai, m, "demoralizing shout")
                    && CastSelfCentered(ai, m, s, "demoralizing shout"))
                    acted = true;
                else if (aoe && lowThreat && rage >= SpellCost(ai, m, "thunder clap")
                    && CastSelfCentered(ai, m, s, "thunder clap"))
                    acted = true;
                else if (aoe && rage >= SpellCost(ai, m, "cleave") && TrySwing(ai, m, s, "cleave"))
                    acted = true;
                // 单体仇恨：盾猛(6s) → 复仇(5s) → 盾牌格挡(提高格挡/复仇触发) → 破甲/毁灭打击
                else if (CastFirst(ai, m, s, { "shield slam" }))
                    acted = true;
                else if (CastFirst(ai, m, s, { "revenge" }))
                    acted = true;
                else if (TP(m, "tank_shield_block", 1.0) >= 1.0 && CastFirst(ai, m, s, { "shield block" }))
                    acted = true;
                else
                {
                    // 破甲没叠满就先用便宜的破甲；叠满 5 层后改打毁灭打击（同族技能、伤害更高），
                    //   叠满后继续打也是纯仇恨收益（站长口径"能打多少打多少"，不压着打）。
                    int const want = int(TP(m, "tank_sunder_stack", 5.0));
                    int const stacks = AuraStacks(ai, s.bot, m, "sunder armor", s.target);
                    if (stacks < want)
                    {
                        if (CastFirst(ai, m, s, { "sunder armor", "devastate" }))
                            acted = true;
                    }
                    else if (CastFirst(ai, m, s, { "devastate", "sunder armor" }))
                        acted = true;
                }
            }
            else if (kind == TankKind::PaladinProt)
            {
                // [2026-11-20 站长口径] 防骑：动作表见 `PalMaintain()`（**奉献优先** → 圣印 →
                //   审判 → 锤子；蓝 < `prot_mana_low` 只留最省的几手；奉献不再要求多目标）。
                acted = PalMaintain(ai, m, s);
            }
            else
            {
                // [2026-11-12 站长口径] 熊坦**保持挫志**（Demoralizing Roar）：和战士的挫志同一口径 ——
                //   按法术半径扫"已进战"的怪，目标/近身怪缺了或 3 秒内过期就补；范围外的不算。
                bool const bearNeedDemo = [&]() -> bool
                {
                    uint32 const demoId = SpellId(ai, bot, m, "demoralizing roar", false);
                    SpellEntry const* demoSpell = sSpellTemplate.LookupEntry<SpellEntry>(demoId);
                    if (!demoSpell)
                        return false;
                    float demoRadius = 0.0f;
                    for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                        if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(demoSpell->EffectRadiusIndex[effect]))
                            demoRadius = std::max(demoRadius, GetSpellRadius(entry));
                    if (demoRadius <= 0.0f)
                        return false;
                    bool need = false;
                    auto consider = [&](Unit* enemy)
                    {
                        if (need || !enemy || !enemy->IsAlive() || !enemy->IsInCombat())
                            return;
                        if (bot->GetDistance(enemy) <= demoRadius
                            && TargetAuraRemain(ai, bot, m, "demoralizing roar", enemy) <= 3000)
                            need = true;
                    };
                    consider(s.target);
                    for (Unit* enemy : adds)
                        consider(enemy);
                    return need;
                }();
                // Keep Mangle on cooldown on the focus target; Swipe fills the
                // remaining AoE GCDs instead of starving every single-target hit.
                if (bearNeedDemo && rage >= SpellCost(ai, m, "demoralizing roar")
                    && CastSelfCentered(ai, m, s, "demoralizing roar"))
                    acted = true;
                else if (aoe && lowThreat && CastFirst(ai, m, s, { "swipe (bear)", "swipe" }))
                    acted = true;
                // [2026-11-01 实测修] 裂伤**只能用 `mangle (bear)`**：本服还存着一个同名的
                //   33917 "Mangle"（Category 0 / RecoveryTime 0 / StartRecoveryTime 0 ⇒ 无 CD 无 GCD），
                //   `SpellId()` 的名字兜底一旦命中它，就变成每 tick 都放得出来
                //   （实测熊坦 45 秒 mangle 373 次、casts=393）。绝不加 "mangle" 这个名字兜底。
                else if (CastFirst(ai, m, s, { "mangle (bear)" }))
                    acted = true;
                else if (aoe && CastFirst(ai, m, s, { "swipe (bear)", "swipe" }))
                    acted = true;
                else
                {
                    // 割伤叠满 `tank_lacerate_stack` 之后改用槌击（下一次平砍附带、没 GCD），
                    //   仍然是"能打多少打多少"；怒气不够就继续割伤。
                    int const want = int(TP(m, "tank_lacerate_stack", 5.0));
                    int const stacks = AuraStacks(ai, s.bot, m, "lacerate", s.target);
                    if (stacks < want)
                    {
                        if (CastFirst(ai, m, s, { "lacerate" }))
                            acted = true;
                    }
                    else if (rage >= 10 && CastFirst(ai, m, s, { "maul" }))
                        acted = true;
                    else if (CastFirst(ai, m, s, { "lacerate" }))
                        acted = true;
                }
            }
        }

        LogTransition(ai, m, s, st);

        // ---- ④ 验收日志：每 10 秒一条（字段固定，脚本可直接切）----
        //   [2026-11-01 站长口径·防护骑] 新增两个字段，**只加不改**（旧脚本按前缀切也能继续用）：
        //     kind=   —— 这一轮按哪张动作表跑（war / bear / protpal）；
        //     taunt=  —— 最近一次**真的放出去**的嘲讽来源（rd / rd_help / reckoning / none）。
        //                战/熊恒 none（它们的 taunt/growl 由 `CastFirst` 直接放，来源单一不必细分）；
        //                防骑 rd = 按站长口径直接对敌人放成功，rd_help = 退到"对 victim 放"成功。
        if (!m->tankLastLog || WorldTimer::getMSTimeDiff(m->tankLastLog, now) >= 10000)
        {
            m->tankLastLog = now;
            int nAdds = 0;
            float worstLead = 0.0f, minMine = 0.0f;
            TankLead(bot, adds, nAdds, worstLead, minMine);
            // [2026-11-02 修·只加不改] 新增 `engaged=30 码内已进战数`，用来证明
            //   "adds 很大但真正进战的很少"；旧字段位置不动，旧脚本照旧能切。
            sLog.outError("[DPSFSM-TANK] %s state=%s kind=%s taunt=%s adds=%d onme=%d lead=%.2f hp=%.0f inc=%.0f engaged=%d",
                bot->GetName(), ai::dpsfsm::StateName(m->state), TankKindName(kind), m->tankLastTauntSrc,
                nAdds, onMe, double(worstLead),
                double(bot->GetHealthPercent()), double(m->tankDmgRate), s.engaged30);
            (void)minMine;      // 只做诊断预留（"最少的那只怪有多少仇恨"），不进日志格式
        }

        // [2026-11-17 站长口径] 接战先用冲锋（熊/防战），冲到再进正常循环。
        if (st == State::Maintain && !rescue && TankChargeOpener(ai, m, s, s.target))
            return TickResult::Acted;
        if (st == State::Maintain && !rescue && TankApproach(ai, m, s, lowThreat ? lowThreat : s.target, lowThreat != nullptr))
            return acted ? TickResult::Acted : HoldWait(m, "tank-approach");

        // [2026-11-01 实测] **已在近战位、这一手没技能可放**时，把这一手留给状态机（Hold）而不是
        //   交回引擎：坦克站在怪堆里等 CD/怒气时，引擎会拿这一手去切姿态（实测一轮
        //   `Defensive Stance` 15 次 + `Battle Stance` 15 次来回顶，等于 30 个 GCD 全废）。
        //   只在"已经在近战范围"时才 Hold：够不着/要拉怪时仍然 Decline，让引擎去走位（§14.3 走位不归 FSM）。
        if (!acted && st == State::Maintain && onMe > 0 && bot->GetVictim()
            && bot->CanReachWithMeleeAttack(bot->GetVictim()))
            return HoldWait(m, "tank-gcd-wait");

        return acted ? TickResult::Acted : TickResult::Decline;
    }

    // ==========================================================================
    // [2026-11-01 站长口径] **状态机独占施法权（mode=5 的战斗里）**
    //   口径：`mode=5` 且**处于战斗**（IsInCombat 或 有 victim）⇒ 引擎不得施法，
    //         无论状态机这一 tick 出手与否；脱战仍放行（补 buff / 喝水 / 上马 / 治疗 / 复活 / 拾取）。
    //   为什么落在 Tick() 的**返回值**上：PlayerbotAI::UpdateAIInternal 里
    //       `fsmHandled = dpsfsm::Tick(this)`  →  `fsmOwnsBot = fsmHandled`
    //       `m_fsmCastLock = fsmOwnsBot && (bot->IsInCombat() || bot->GetVictim())`
    //   返回 true 只合上**施法**闸门（动作层 EngineCastGuardListener + 出口层 CastSpell），
    //   引擎这一 tick 照跑 DoNextAction ⇒ 走位/追击/平砍/上马/拾取/交易全不受影响（不用 Hold）。
    //   FSM is the single combat decision path; in combat it owns spell decisions while the engine retains movement and utility actions.
    //   No tune-file or per-bot ownership override exists.
    //   统计：`[FSM-CAST] bot=.. fsm=.. engine=.. blocked=.. inCombat=..`（每 bot 30 秒一条）
    //     fsm     = 状态机本段成功施法次数（BotMem::castCount 差值）
    //     engine  = 本段总成功施法（Player::botSpellCounts 求和差值）− fsm（引擎侧实放，近似）
    //     blocked = 闸门合上且状态机本 tick 没出手的 tick 数（= 引擎被拒掉施法机会的次数；
    //               真实的"被拒尝试次数"记在 PlayerbotAI.cpp 的静态计数里，本文件读不到）
    // ==========================================================================
    namespace
    {
        struct OwnCastStat
        {
            uint32 lastMs = 0;      // 上次打印时刻（0 = 首次登记）
            uint64 fsmSeen = 0;     // 上次采样 BotMem::castCount
            uint64 totalSeen = 0;   // 上次采样 botSpellCounts 总和
            uint32 gatedSeen = 0;   // 本段"闸合上且状态机没出手"的 tick 数
        };
    }

    static uint64 TotalBotSpellCasts(Player* bot)
    {
        uint64 n = 0;
        for (std::map<uint32, uint64>::const_iterator it = bot->botSpellCounts.begin();
            it != bot->botSpellCounts.end(); ++it)
            n += it->second;
        return n;
    }

    static void NoteOwnCastTick(PlayerbotAI* ai, BotMem* m, bool owns, bool fsmCast, bool inCombat)
    {
        Player* bot = ai->GetBot();
        if (!bot)
            return;
        uint32 const guid = bot->GetGUIDLow();
        uint32 const nowMs = WorldTimer::getMSTime();
        uint64 const total = TotalBotSpellCasts(bot);

        static std::mutex s_mutex;
        static std::unordered_map<uint32, OwnCastStat> s_stat;
        std::lock_guard<std::mutex> lock(s_mutex);
        OwnCastStat& st = s_stat[guid];
        if (owns && !fsmCast)
            ++st.gatedSeen;
        if (!st.lastMs)
        {
            st.lastMs = nowMs ? nowMs : 1;
            st.fsmSeen = m->castCount;
            st.totalSeen = total;
            return;
        }
        if (WorldTimer::getMSTimeDiff(st.lastMs, nowMs ? nowMs : 1) < 30000)
            return;

        uint64 const fsmCasts = (m->castCount > st.fsmSeen) ? (m->castCount - st.fsmSeen) : 0;
        uint64 const dTotal = (total > st.totalSeen) ? (total - st.totalSeen) : 0;
        uint64 const engineCasts = (dTotal > fsmCasts) ? (dTotal - fsmCasts) : 0;
        sLog.outError("[FSM-CAST] bot=%s fsm=%u engine=%u blocked=%u inCombat=%d",
            bot->GetName(), uint32(fsmCasts), uint32(engineCasts), st.gatedSeen, inCombat ? 1 : 0);

        st.lastMs = nowMs ? nowMs : 1;
        st.fsmSeen = m->castCount;
        st.totalSeen = total;
        st.gatedSeen = 0;
    }

    // ==========================================================================
    // [2026-11-02 站长口径] **全职业 准备(Prep) / 维护(Upkeep) 共用的一张表** —— `TickPrepCore()`
    // --------------------------------------------------------------------------
    // 病根：假人/副本都有"开打前"这一段（场景准备窗口 `prep_seconds` + 脱战），原来只有萨满
    //   用上了（`ShTickTotemsPrep`）—— 冰甲、枭兽/猫/熊形态、姿态、圣印、恶魔护甲、宠物、
    //   武器附魔、奥术智慧/韧/野性印记全靠战斗中顺手补，白花开打后的 GCD。
    // 站长口径：准备窗口应该给**所有职业**的准备都写好；而且**形态会掉、盾会没、宠物会死、
    //   圣印会消 —— 战斗中也要维护（Upkeep）**，不能只在脱战做。
    //   两层结构（共用这一张表，判据只写一份）：
    //     · `TickPrep()`   = 脱战 / 场景准备窗口：逐项补齐（一次一个 GCD）；
    //     · `TickUpkeep()` = 战斗中：只做"当前缺失/即将到期"的项，优先级
    //                        `救急 > 爆发 > Upkeep(形态/盾/图腾/宠物/圣印) > 常规循环`，
    //                        由 `TickInner` 在专精战斗图**之前**调用（见 TickUpkeep 注释）。
    // 六条纪律（都是踩过坑换来的）：
    //   ① **一次只做一个动作**：一个 GCD 一项，成功就返回 Acted；
    //   ② **缺什么补什么**：先读光环/形态/宠物/层数/到期时间，不缺就跳过（`SpellId()==0` 也跳过）；
    //   ③ **失败就跳过、继续下一项，绝不 Decline 死循环**（踩过的坑：卡在 Prep 整场 0 输出）：
    //      放失败记 `prepFailAt` 退避 5 秒，这一项不占 GCD，循环继续查后面的项；
    //   ④ **失败必须有日志、不许静默**：
    //        成功：`[DPSFSM-PREP] <bot> spec=<x> item=<name> ok incombat=<0|1>`
    //        跳过：`[DPSFSM-PREP] <bot> spec=<x> item=<name> skip reason=<...> incombat=<0|1>`
    //      reason 至少三类：`notlearned`（SpellId==0）/ `castfailed`（学会了但 TryCast 失败）/
    //      `aura`（前置：光环已在 / 已满足）/ `cooldown`（该项刚失败，退避中）/ `noitem`
    //      （前置物品没有：毒药/可召唤宠物）/ `fsm`（该项由专精自己的战斗图负责，本层不插）。
    //      **同一 bot 同一 item 的失败日志 10 秒最多一条**（`prepSkipLogAt`），
    //      但每个 item 的第一次失败一定打出来。
    //   ⑤ 战斗中施法权始终在状态机：Upkeep 是状态机自己放，**不交回引擎**；放不出就 Decline
    //      继续常规循环（Decline 在这里 = 本 tick 不占 GCD，不是把施法权让给引擎）。
    //   ⑥ 开关：`prep_enable`（默认 1；0 = 关掉本入口）。返回 Acted 只在**真的放出了技能**时。
    // ==========================================================================
    ai::dpsfsm::TickResult TickPrepCore(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool inCombat,
        bool combatWindow, bool* pending)
    {
        using ai::dpsfsm::TickResult;

        if (!ai || !m || !s.bot || !s.bot->IsInWorld() || !s.bot->IsAlive())
            return TickResult::Decline;
        if (TP(m, "prep_enable", 1.0) < 1.0)
            return TickResult::Decline;
        // 脱战层只在脱战跑；维护层只在战斗里跑（两层共用同一张表，判据不重复写）
        bool const fighting = (s.bot->IsInCombat() || s.bot->GetVictim() != nullptr);
        if (inCombat != fighting)
            return TickResult::Decline;
        // 读条/GCD 中什么也插不进去（与闸门 A 同一口径）
        if (s.casting || s.bot->HasGCD(nullptr))
            return TickResult::Decline;
        if (!s.bot->IsStandState())
            s.bot->SetStandState(UNIT_STAND_STATE_STAND);

        Player* bot = s.bot;
        uint32 const nowMs = WorldTimer::getMSTime();
        uint32 const now = nowMs ? nowMs : 1;

        // ---- 日志：成功每次都打；跳过/失败按 item 10 秒节流（保证每种 item 至少一条）----
        //   末尾 `incombat=` 是为了验收能分辨"脱战补齐"与"战斗中维护"（前缀格式不变）。
        auto prepLog = [&](char const* item, char const* reason)
        {
            if (!reason)
            {
                ++m->prepCasts;
                sLog.outError("[DPSFSM-PREP] %s spec=%s item=%s ok incombat=%d",
                    bot->GetName(), SpecName(m->spec), item, inCombat ? 1 : 0);
                return;
            }
            uint32& last = m->prepSkipLogAt[item];
            if (last && WorldTimer::getMSTimeDiff(last, now) < 10000)
                return;
            last = now;
            sLog.outError("[DPSFSM-PREP] %s spec=%s item=%s skip reason=%s incombat=%d",
                bot->GetName(), SpecName(m->spec), item, reason, inCombat ? 1 : 0);
        };

        // 该项刚从"放失败"里退避出来没有？（5 秒；不挡后面的项）
        auto blocked = [&](char const* item) -> bool
        {
            auto it = m->prepFailAt.find(item);
            return it != m->prepFailAt.end() && WorldTimer::getMSTimeDiff(it->second, now) < 5000;
        };
        // 学会了没有（`SpellId()==0` ⇒ notlearned，跳过）
        auto learned = [&](char const* item) -> bool
        {
            return SpellId(ai, bot, m, item, false) != 0;
        };
        // 自身准备项：放失败 → 5 秒退避后**继续尝试**（不放弃），并每 10 秒一条根因日志
        auto admitted = [&](char const* item) -> bool
        {
            // Keep finite buffs of at most two minutes for imminent combat.
            // Persistent stances/auras work in both windows. Long finite buffs are
            // expedition tasks and must not consume combat-maintenance GCDs.
            if (strcmp(item, "stealth") == 0)
                return combatWindow;
            // Five-second active blocking belongs to actual incoming attacks, not
            // a party readiness acknowledgement that could outlive the effect.
            if (strcmp(item, "shield block") == 0 && !inCombat)
                return false;
            uint32 const id = SpellId(ai, bot, m, item, false);
            SpellEntry const* info = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
            int32 const duration = info ? GetSpellDuration(info) : 0;
            if (inCombat)
                // Charged shields can be consumed well before their nominal long duration.
                return duration <= 120000 || (info && info->procCharges > 0);
            return combatWindow || duration <= 0 || duration > 120000;
        };
        auto markPending = [&]() { if (pending) *pending = true; };
        auto prepSelf = [&](char const* item) -> bool
        {
            if (!admitted(item))
                return false;
            if (strcmp(item, "shield block") == 0 || strcmp(item, "holy shield") == 0)
            {
                Item* shield = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
                if (!shield || shield->GetProto()->InventoryType != INVTYPE_SHIELD)
                {
                    prepLog(item, "noitem");
                    return false; // Optional shield ability is not a cooldown/mana wait.
                }
            }
            if (!inCombat && bot->GetPowerType() == POWER_RAGE)
            {
                uint32 const id = SpellId(ai, bot, m, item, false);
                SpellEntry const* info = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
                if (info && info->powerType == POWER_RAGE)
                {
                    Spell check(bot, info, false);
                    if (check.CheckPower(true) == SPELL_FAILED_NO_POWER)
                    {
                        // Rage does not regenerate while standing outside combat.
                        // Use the real resource generator when safe; otherwise this
                        // item is deferred until engagement, never a passive wait.
                        if (combatWindow && bot->GetHealthPercent() >= 50.0f && learned("bloodrage")
                            && TryCastSelf(ai, m, s, "bloodrage"))
                        {
                            PrepNoteOk(m, "bloodrage");
                            prepLog("bloodrage", nullptr);
                            return true;
                        }
                        prepLog(item, "resource-on-engage");
                        return false;
                    }
                }
            }
            if (blocked(item))
            {
                markPending();
                prepLog(item, "cooldown");
                return false;
            }
            if (!TryCastSelf(ai, m, s, item))
            {
                markPending();
                // [2026-11-02 站长口径] **瞬时未就绪（GCD 差一点）不能退避**：
                //   原来先写 prepFailAt 再判瞬时 ⇒ 明明是"下 tick 就能放"，却被 5 秒退避挡住，
                //   表现成"形态一直放不出来"。顺序改成：先判瞬时 ⇒ 记 cooldown、不写退避、下 tick 立刻重试。
                if (PrepFailureTransient(ai, bot, SpellId(ai, bot, m, item, false)))
                {
                    prepLog(item, "cooldown");
                    return false;
                }
                m->prepFailAt[item] = now;
                uint32 const fails = ++m->prepFails[item];
                PrepLogCastFail(ai, m, s, item, fails, State::Prep);
                prepLog(item, "castfailed");
                return false;
            }
            m->prepFailAt.erase(item);
            PrepNoteOk(m, item);
            prepLog(item, nullptr);
            return true;
        };
        auto prepSelfIfLearned = [&](char const* item) -> bool
        {
            if (!learned(item))
            {
                prepLog(item, "notlearned");
                return false;
            }
            return prepSelf(item);
        };
        auto prepAuraUp = [&](char const* item, Unit* unit) -> bool
        {
            if (!combatWindow || inCombat)
                return AuraStacks(ai, bot, m, item, unit) > 0;
            uint32 const id = SpellId(ai, bot, m, item, false);
            SpellEntry const* info = id ? sServerFacade.LookupSpellInfo(id) : nullptr;
            int32 const duration = info ? GetSpellDuration(info) : 0;
            // A window acknowledgement must cover the next opening, not an aura
            // that expires on the next tick. Never request an unachievable margin.
            int32 const margin = duration > 120000 ? 30000 :
                (duration > 0 ? std::min<int32>(5000, duration / 4) : 0);
            return TargetAuraRemain(ai, bot, m, item, unit) > margin;
        };
        // 缺才补；临战回执还要求光环剩余时间足以覆盖起手。
        auto prepBuff = [&](char const* item) -> bool
        {
            if (prepAuraUp(item, bot))
            {
                prepLog(item, "aura");
                return false;
            }
            return prepSelfIfLearned(item);
        };
        auto findBuffTarget = [&](char const* single, char const* party, uint32 partyId = 0) -> Player*
        {
            auto needsBuff = [&](Player* member)
            {
                return member && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                    && bot->GetDistance(member) <= 30.0f && bot->IsWithinLOSInMap(member)
                    && !prepAuraUp(single, member)
                    && (!partyId ? !prepAuraUp(party, member) : !member->HasAura(partyId))
                    && (!partyId || ai->CanCastSpell(partyId, member, 0));
            };
            if (needsBuff(bot))
                return bot;
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (ref->getSource() != bot && needsBuff(ref->getSource()))
                        return ref->getSource();
            return nullptr;
        };
        auto prepGroupBuff = [&](char const* single, char const* party) -> bool
        {
            bool const singleKnown = learned(single);
            if ((!singleKnown && !learned(party)) || !admitted(singleKnown ? single : party))
                return false;
            char const* item = single;
            Player* target = nullptr;
            if (bot->GetGroup() && admitted(party) && !blocked(party))
            {
                uint32 const partyId = SpellId(ai, bot, m, party, false);
                if (partyId && Ready(bot, partyId))
                {
                    if (Player* partyTarget = findBuffTarget(single, party, partyId))
                    {
                        item = party;
                        target = partyTarget;
                    }
                }
            }
            if (!target)
                target = findBuffTarget(single, party);
            if (!target)
                return false;
            if (!learned(item))
                return false;
            if (blocked(item))
            {
                markPending();
                prepLog(item, "cooldown");
                return false;
            }
            if (TryCast(ai, m, s, item, target))
            {
                m->prepFailAt.erase(item);
                PrepNoteOk(m, item);
                prepLog(item, nullptr);
                return true;
            }
            markPending();
            if (PrepFailureTransient(ai, bot, SpellId(ai, bot, m, item, false)))
            {
                prepLog(item, "cooldown");
                return false;
            }
            m->prepFailAt[item] = now;
            uint32 const fails = ++m->prepFails[item];
            PrepLogCastFail(ai, m, s, item, fails, State::Prep);
            prepLog(item, "castfailed");
            return false;
        };

        switch (bot->getClass())
        {
            // ---------------- 法师：护甲（按专精取能放的）→ 奥术智慧 ----------------
            case CLASS_MAGE:
            {
                char const* armor[3] = { "ice armor", "molten armor", "mage armor" };
                if (m->spec == Spec::Fire)
                {
                    armor[0] = "molten armor"; armor[1] = "mage armor"; armor[2] = "ice armor";
                }
                else if (m->spec == Spec::Arcane)
                {
                    armor[0] = "mage armor"; armor[1] = "ice armor"; armor[2] = "molten armor";
                }
                bool armorUp = false;
                for (char const* n : armor)
                    if (AuraStacks(ai, bot, m, n, bot) > 0) { armorUp = true; break; }
                if (!armorUp)
                {
                    // 按专精顺序取**第一个学会了**的护甲；放不出就退到下一个（失败已留痕）
                    for (char const* n : armor)
                        if (learned(n) && prepSelf(n))
                            return TickResult::Acted;
                }
                else
                {
                    prepLog(armor[0], "aura");
                }
                if (prepGroupBuff("arcane intellect", "arcane brilliance"))
                    return TickResult::Acted;
                break;
            }

            // ---------------- 德鲁伊：MotW 先于形态 → 形态（鸟=枭兽 / 猫=猫 / 熊=巨熊）→ 队伍印记 ----
            //   [2026-11-05 修复·准备形态死锁] 本服 MotW 的 SpellTemplate.Attributes 含
            //   `SPELL_ATTR_NOT_SHAPESHIFT(0x10000)`，而 `CastChecked()`/核心施法**不自动脱形态**
            //   ⇒ 旧顺序“先形态、后 MotW”一旦已经处于形态里就永远补不上（每 tick pending、
            //   每 5 秒一条 castfailed，队伍回执永远不 ready）。
            //   新顺序（只在脱战层）：有形态先**记住原形态并摘掉**，下一 tick 补 MotW，
            //   补上后再按**稳定角色**（prepRole，不是 FORM_NONE）回原形态；一次一个 native 动作。
            //   战斗中形态优先（不做“为 buff 脱形态”），见 `DrResolveRole()` 上面的取舍说明。
            case CLASS_DRUID:
            {
                ShapeshiftForm const want = DrWantedForm(ai, m);
                ShapeshiftForm const cur = bot->GetShapeshiftForm();
                bool const motwLearned = learned("mark of the wild") || learned("gift of the wild");
                bool const motwGap = motwLearned && !inCombat && findBuffTarget("mark of the wild", "gift of the wild");

                if (motwGap && (cur == FORM_NONE || DrInRoleForm(want, cur)))
                {
                    if (cur != FORM_NONE)
                    {
                        ShapeshiftForm const restore = (want != FORM_NONE) ? want : cur;
                        // 回原形态要花的蓝（形态按基础法力百分比收费，见 `DrPowerCost()`）必须先留够；
                        //   不够就留在形态里、把 MotW 记 pending，交给上面的恢复层（饮水）——
                        //   绝不在蓝不够时反复脱/穿形态，把 35% 基础法力白烧掉。
                        if (!DrCanAffordForm(ai, m, restore))
                        {
                            markPending();
                            prepLog("mark of the wild", "mana");
                            break;
                        }
                        m->prepOrigForm = uint8(restore);
                        bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
                        // native 动作不是施法 ⇒ **不写 castThisTick / m->castCount**：
                        //   `DidCastThisTick()` 仍为 false，走位/喝水照旧归引擎；返回 Acted
                        //   只表示“这一手由状态机决定”。
                        prepLog("mark of the wild", "form-off");
                        return TickResult::Acted;
                    }
                    // 已经在人形：先尝试野性赐福。
                    if (prepGroupBuff("mark of the wild", "gift of the wild"))
                        return TickResult::Acted;
                    // 补不上/够不着 ⇒ `pending` 已由 prepGroupBuff 记下（不错报 ready）；
                    //   保持人形等下一 tick 重试 —— 回形态只会让 MotW 再次 NOT_SHAPESHIFT。
                    break;
                }

                // ---- 形态维护（按稳定角色；判据不看“现在是不是没形态”）----
                if (want != FORM_NONE && cur != want)
                {
                    // 回形态要花的蓝不够 ⇒ 记 pending，让恢复层先把蓝拉起来（同一份 DrPowerCost 口径）。
                    if (!inCombat && !DrCanAffordForm(ai, m, want))
                    {
                        markPending();
                        prepLog(DrFormSpellName(want), "mana");
                    }
                    else if (prepSelfIfLearned(DrFormSpellName(want)))
                    {
                        // 树形态是“保住/补回”的临时意图；猫/熊/枭兽由 prepRole / 专精长期决定。
                        m->prepOrigForm = (want == FORM_TREE) ? uint8(FORM_NONE) : uint8(want);
                        return TickResult::Acted;
                    }
                    else
                    {
                        // 形态没补上（GCD/冷却/蓝不够…）⇒ 这一项仍是**待补**：回执不能算 ready。
                        //   不记退避、不放弃，下一 tick 继续试（与其它准备项同一口径）。
                        markPending();
                    }
                }
                else if (want != FORM_NONE)
                {
                    prepLog(DrFormSpellName(want), "aura");
                }
                else
                {
                    char const* const expected = (m->spec == Spec::Balance) ? "moonkin form"
                        : (m->spec == Spec::Restoration) ? "tree of life"
                        : (m->prepRole == 2) ? "dire bear form" : "cat form";
                    if (!learned(expected))
                        prepLog(expected, "notlearned");
                }

                // 走到这里：要么本来就没有 MotW 缺口（reason=aura）；要么缺口还在、但当前是
                //   引擎挂的旅行/水栖/飞行形态（reason=form）—— 先让形态路径/引擎处理，
                //   等它变回角色形态的下一 tick 再补 MotW（不在走位形态上反复脱/穿）。
                //   远处或 LOS 挡住的队友不构成缺口（本窗口补不上）。
                //   战斗中 `admitted()` 本来就不收长 buff ⇒ 连日志都不打（免得每 10 秒一条噪声）。
                if (motwLearned && !inCombat)
                    prepLog("mark of the wild", motwGap ? "form" : "aura");
                break;
            }

            // ---------------- 牧师：暗影形态（暗牧）→ 心灵之火 → 真言术韧 ----------------
            case CLASS_PRIEST:
            {
                if (m->spec == Spec::Shadow)
                {
                    if (AuraStacks(ai, bot, m, "shadowform", bot) > 0)
                        prepLog("shadowform", "aura");
                    else if (learned("shadowform") && prepSelf("shadowform"))
                        return TickResult::Acted;
                    else if (!learned("shadowform"))
                        prepLog("shadowform", "notlearned");
                }
                if (prepBuff("inner fire"))
                    return TickResult::Acted;
                if (prepGroupBuff("power word: fortitude", "prayer of fortitude"))
                    return TickResult::Acted;
                break;
            }

            // ---------------- 萨满：四槽图腾（复用现成那套）→ 护盾 → 武器附魔（增强）----------------
            case CLASS_SHAMAN:
            {
                if (m->spec == Spec::Elemental || m->spec == Spec::Enhancement || m->spec == Spec::Restoration)
                {
                    // ⚠ 图腾**不重写**：脱战直接复用 `ShTickTotemsPrep()`（三系口径/记账/日志都在里面）；
                    //   战斗中图腾由萨满自己的战斗图（`ShTotemNeed` 的四条判据）维护 —— 这里不插，
                    //   否则群架时会按单体图腾组重铺（inAoe 上下文只有战斗图知道）。
                    if (inCombat)
                    {
                        prepLog("totems", "fsm");
                    }
                    else if (combatWindow && ShTickTotemsPrep(ai, m, s, pending))
                    {
                        prepLog("totems", nullptr);
                        return TickResult::Acted;
                    }
                    else
                    {
                        prepLog("totems", "aura");
                    }
                }
                if (char const* shield = ai::PreferredShamanShield(ai, m->spec == Spec::Elemental))
                {
                    if (prepBuff(shield))
                        return TickResult::Acted;
                }
                if (m->spec == Spec::Enhancement)
                {
                    // 武器附魔：主手没有临时附魔才抹；风怒武器 → 没有就石化武器（放不出跳过）
                    Item* const mh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
                    if (!mh)
                        prepLog("windfury weapon", "noitem");
                    else if (mh->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) != 0)
                        prepLog("windfury weapon", "aura");
                    else if (learned("windfury weapon") && prepSelf("windfury weapon"))
                        return TickResult::Acted;
                    else if (!learned("windfury weapon") && learned("rockbiter weapon")
                        && prepSelf("rockbiter weapon"))
                        return TickResult::Acted;
                }
                break;
            }

            // ---------------- 圣骑：圣印（按专精）→ 光环（已有不换）→ 祝福 ----------------
            case CLASS_PALADIN:
            {
                char const* seal = "seal of righteousness";
                if (m->spec == Spec::Protection)
                    seal = PalProtSeal(ai, m, s);
                else if (m->spec == Spec::Retribution)
                    seal = (bot->GetTeam() == HORDE) ? "seal of blood" : "seal of command";
                else if (m->spec == Spec::Holy)
                    seal = "seal of wisdom";
                bool const sealUp = m->spec == Spec::Protection
                    ? TargetAuraRemain(ai, bot, m, seal, bot) > (combatWindow ? 5000 : 0)
                    : PalAnySealUp(ai, bot, m, combatWindow ? 5000 : 0);
                if (!sealUp)
                {
                    if (learned(seal) && prepSelf(seal))
                        return TickResult::Acted;
                    if (m->spec != Spec::Protection && strcmp(seal, "seal of righteousness") != 0
                        && learned("seal of righteousness") && prepSelf("seal of righteousness"))
                        return TickResult::Acted;
                    if (!learned(seal))
                        prepLog(seal, "notlearned");
                }
                else
                {
                    prepLog("seal", "aura");
                }
                // [2026-11-02 站长口径·防护骑] **正义之怒 + 神圣之盾** 必须进通用表（Prep 与 Upkeep 两层）：
                //   `righteous fury` 会被驱散 / 掉线重登后常见地掉；`holy shield` 同理。
                //   与坦克路径（`TickTankFsm` 的 PalPrep，同一套"缺才补"判据）**对齐而不重复**：
                //   坦克派发在 TickInner 里排在通用准备之前 ⇒ 同一 tick 不会两边抢着放同一个技能。
                if (m->spec == Spec::Protection)
                {
                    if (PalBuffUp(ai, bot, m, "righteous fury"))
                        prepLog("righteous fury", "aura");
                    else if (learned("righteous fury") && prepSelf("righteous fury"))
                        return TickResult::Acted;
                    else if (!learned("righteous fury"))
                        prepLog("righteous fury", "notlearned");
                    if (prepBuff("holy shield"))
                        return TickResult::Acted;
                }
                if (PalAuraUp(ai, bot, m))
                    prepLog("devotion aura", "aura");
                else if (learned("devotion aura") && prepSelf("devotion aura"))
                    return TickResult::Acted;
                else if (!learned("devotion aura"))
                    prepLog("devotion aura", "notlearned");
#ifdef MANGOSBOT_ONE
                if ((!inCombat || !bot->GetGroup()) && PalAssignBlessing(ai, m, s))
                    return TickResult::Acted;
#else
                char const* const blessing = (m->spec == Spec::Holy)
                    ? "blessing of wisdom" : "blessing of might";
                if (bot->GetGroup() && !inCombat)
                {
                    if (PalAssignBlessing(ai, m, s))
                        return TickResult::Acted;
                }
                else if (prepBuff(blessing))
                    return TickResult::Acted;
#endif
                break;
            }

            // ---------------- 战士：姿态（按专精）→ 战斗怒吼（防护加盾牌格挡）----------------
            case CLASS_WARRIOR:
            {
                if (TankInterceptPending(ai, m))
                    return TickResult::Decline;
                if (m->spec == Spec::Protection)
                {
                    if (bot->GetShapeshiftForm() == FORM_DEFENSIVESTANCE)
                        prepLog("defensive stance", "aura");
                    else if (learned("defensive stance") && prepSelf("defensive stance"))
                        return TickResult::Acted;
                    else if (!learned("defensive stance"))
                        prepLog("defensive stance", "notlearned");
                    // 盾牌格挡：学会了才放（防御姿态下才有意义）
                    if (bot->GetShapeshiftForm() == FORM_DEFENSIVESTANCE)
                    {
                        if (AuraStacks(ai, bot, m, "shield block", bot) > 0)
                            prepLog("shield block", "aura");
                        else if (learned("shield block") && prepSelf("shield block"))
                            return TickResult::Acted;
                        else if (!learned("shield block"))
                            prepLog("shield block", "notlearned");
                    }
                }
                else
                {
                    char const* const stanceName = (m->spec == Spec::Fury)
                        ? "berserker stance" : "battle stance";
                    ShapeshiftForm const want = (m->spec == Spec::Fury)
                        ? FORM_BERSERKERSTANCE : FORM_BATTLESTANCE;
                    if (bot->GetShapeshiftForm() == want)
                        prepLog(stanceName, "aura");
                    else if (learned(stanceName) && prepSelf(stanceName))
                        return TickResult::Acted;
                    else if (!learned(stanceName))
                        prepLog(stanceName, "notlearned");
                }
                // A self-centred party aura is cast once on its caster, not once per
                // member out of its effect radius (which can never satisfy that member).
                if (prepBuff("battle shout"))
                    return TickResult::Acted;
                break;
            }

            // ---------------- 盗贼：主手毒药/磨刀石 → 潜行（非战斗系）----------------
            case CLASS_ROGUE:
            {
                Item* const mh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
                if (!mh)
                {
                    prepLog("poison", "noitem");
                }
                else if (mh->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) != 0)
                {
                    prepLog("poison", "aura");
                }
                else if (Item* const poison = ai->FindPoison())
                {
                    // 对**主手槽**抹毒（与 RogueActions 的 ApplyPoisonAction 同一条路径）
                    ai->ImbueItem(poison, uint8(EQUIPMENT_SLOT_MAINHAND));
                    prepLog("poison", nullptr);
                    return TickResult::Acted;
                }
                else
                {
                    prepLog("poison", "noitem");
                }
                if (!inCombat && m->spec != Spec::Combat)
                {
                    if (AuraStacks(ai, bot, m, "stealth", bot) > 0)
                        prepLog("stealth", "aura");
                    else if (learned("stealth") && prepSelf("stealth"))
                        return TickResult::Acted;
                    else if (!learned("stealth"))
                        prepLog("stealth", "notlearned");
                }
                break;
            }

            // ---------------- 猎人：宠物（复用 SummonPetIfNeeded）→ 守护 → 猎人印记 ----------------
            case CLASS_HUNTER:
            {
                if (!PetPresent(s))
                {
                    // 复用现成的宠物生命周期守卫（call/revive/create 都在里面，自带 [DPSFSM-PET] 日志）
                    if (HunterPetGuard(ai, m, s))
                    {
                        prepLog("pet", nullptr);
                        return TickResult::Acted;
                    }
                    prepLog("pet", "noitem");
                }
                else
                {
                    prepLog("pet", "aura");
                }
                char const* const aspect = (m->spec == Spec::Survival)
                    ? "aspect of the monkey" : "aspect of the hawk";
                char const* const aspectAlt = (m->spec == Spec::Survival)
                    ? "aspect of the hawk" : "aspect of the monkey";
                static char const* const kAspects[] = {
                    "aspect of the hawk", "aspect of the monkey", "aspect of the viper",
                    "aspect of the cheetah", "aspect of the wolf", "aspect of the pack"
                };
                bool aspectUp = false;
                for (char const* n : kAspects)
                    if (AuraStacks(ai, bot, m, n, bot) > 0) { aspectUp = true; break; }
                if (aspectUp)
                {
                    prepLog(aspect, "aura");
                }
                else if (learned(aspect) && prepSelf(aspect))
                {
                    return TickResult::Acted;
                }
                else if (learned(aspectAlt) && prepSelf(aspectAlt))
                {
                    return TickResult::Acted;
                }
                else if (!learned(aspect) && !learned(aspectAlt))
                {
                    prepLog(aspect, "notlearned");
                }
                // 猎人印记：要有目标才补（准备窗口里通常没有目标；有就打一发）
                if (s.target && s.target->IsAlive())
                {
                    if (TargetAuraRemain(ai, bot, m, "hunter's mark", s.target) > 0)
                        prepLog("hunter's mark", "aura");
                    else if (learned("hunter's mark") && TryCast(ai, m, s, "hunter's mark", s.target))
                    {
                        prepLog("hunter's mark", nullptr);
                        return TickResult::Acted;
                    }
                    else if (learned("hunter's mark"))
                        prepLog("hunter's mark", "castfailed");
                }
                break;
            }

            // ---------------- 术士：恶魔护甲 → 召唤恶魔（复用 SummonPetIfNeeded）→ 灵魂链接 --------
            case CLASS_WARLOCK:
            {
                if (prepBuff("fel armor"))
                    return TickResult::Acted;
                // 旧名字兜底（本服若只有 demon armor/demon skin）
                if (AuraStacks(ai, bot, m, "fel armor", bot) == 0)
                {
                    if (prepBuff("demon armor"))
                        return TickResult::Acted;
                    if (AuraStacks(ai, bot, m, "demon armor", bot) == 0
                        && prepBuff("demon skin"))
                        return TickResult::Acted;
                }
                // [2026-11-08] 恶魔牺牲在身 ⇒ 跳过"补宠"整段（补宠会驱散增益，见 SummonPetIfNeeded）。
                if (!PetPresent(s) && !WarlockSacrificeActive(ai, m, s))
                {
                    char const* const petName = (m->spec == Spec::Demonology)
                        ? "summon felguard" : "summon imp";
                    if (SummonPetIfNeeded(ai, m, s, petName))
                    {
                        prepLog(petName, nullptr);
                        return TickResult::Acted;
                    }
                    if (m->spec == Spec::Demonology && SummonPetIfNeeded(ai, m, s, "summon imp"))
                    {
                        prepLog("summon imp", nullptr);
                        return TickResult::Acted;
                    }
                    prepLog(petName, "noitem");
                }
                else
                {
                    prepLog("pet", "aura");
                }
                // [2026-11-08] **准备阶段就交牺牲**：0/21/40 的恶魔牺牲是开怪前
                //   把宠物换成 30 分钟增益；等进战斗再由 TickWarlockFsmCore 交会
                //   撞上群怪 Aoe/开场攒仇恨。这里按同一份 `WarlockCanSacrifice()`
                //   判据（学会 + 宠物在场 + 不是刚召唤的 8 秒），成功即占一个 GCD。
                if (WarlockCanSacrifice(ai, m, s, now)
                    && TryCastPet(ai, m, s, "demonic sacrifice"))
                {
                    prepLog("demonic sacrifice", nullptr);
                    return TickResult::Acted;
                }
                // 灵魂链接（学会了、有宠物、光环不在才放）
                if (learned("soul link"))
                {
                    if (AuraStacks(ai, bot, m, "soul link", bot) > 0)
                        prepLog("soul link", "aura");
                    else if (PetPresent(s) && prepSelf("soul link"))
                        return TickResult::Acted;
                }
                break;
            }

            default:
                break;
        }

        return TickResult::Decline;
    }

    // [2026-11-02 站长口径] **Prep 层**（脱战 / 场景准备窗口）：整张表逐项补齐。
    ai::dpsfsm::TickResult TickPrep(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool combatWindow = false)
    {
        return TickPrepCore(ai, m, s, false, combatWindow);
    }

    // Shared resource task: both expedition and imminent-combat preparation use it.
    // Keep the engine's existing drink action available; never stand up to buff while
    // recovery is in progress. Hysteresis avoids drinking a sip before each pull.
    static bool PreparationNeedsRecovery(Player* bot, BotMem* m)
    {
        if (!bot || !m)
            return false;
        // [2026-11-05 修复] 必须读 **POWER_MANA 的真实百分比**：`GetPowerPercent()` 读的是
        //   `GetPowerType()` —— 猫/熊形态下那是能量/怒气（常常接近 100%）⇒ 蓝只剩 10% 也判
        //   “不用喝水”，于是准备层一直卡在“形态里不能补 MotW / 不能喝水”的死锁里。
        //   这里改用 `GetPowerPercent(POWER_MANA)` 重载（德鲁伊任何形态都有真实法力池）。
        if (!bot->GetMaxPower(POWER_MANA))
        {
            m->prepRecovering = false;
            return false;
        }
        float const mana = bot->GetPowerPercent(POWER_MANA);
        // [2026-11-17 站长口径] **熊坦不按法系口径喝水**：它的蓝只用于变身/应急，
        //   原来统一按 `mediumMana`(40%) 进、固定 85% 出 ⇒ 每次脱战都喝一整壶；
        //   而 `PrepareForPull()` 用的是同一个判据 ⇒ 整队还得等熊把蓝喝到 85%。
        //   这里给德鲁伊坦克单独一套阈值（默认 15% 进 / 30% 出）。
        float enterMana = float(sPlayerbotAIConfig.mediumMana);
        float exitMana = 85.0f;
        if (bot->getClass() == CLASS_DRUID && PlayerbotAI::IsTank(bot))
        {
            enterMana = float(TP(m, "bear_mana_enter", 15.0));
            exitMana = float(TP(m, "bear_mana_exit", 30.0));
        }
        if (mana < enterMana
            || (!bot->IsStandState() && mana < exitMana))
            m->prepRecovering = true;
        if (mana >= exitMana)
            m->prepRecovering = false;
        return m->prepRecovering;
    }

    // Observational only: never call Mem/StateOf/CurrentOrd/FindTarget from here.
    static bool TraceAdmissionDecision(PlayerbotAI* ai, Unit* target, char const* reason,
        bool result, int routeGate = -1, int partyCombat = -1, int prepActive = -1, int eligible = -1)
    {
        // Report the actual denied gate even when diagnostic logging is disabled.
        if (!result && ai && (strncmp(reason, "request-", 8) == 0 || strncmp(reason, "execute-", 8) == 0))
            if (ai::PullStrategy* pull = ai::PullStrategy::Get(ai))
                pull->ReportPreparationWait(target, reason);
        if (!PlayerbotAI::PullAdmissionTraceEnabled()) return result;
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot) { sLog.outError("[PB-PREPGATE] reason=%s result=%d bot=none", reason, int(result)); return result; }
        uint64 const seq = ai->TracePullAdmission(reason, target, int(result));
        sLog.outError("[PB-PREPGATE] bot=%u seq=" UI64FMTD " traceId=" UI64FMTD " reason=%s result=%d routeGate=%d partyCombat=%d prepActive=%d eligible=%d intent=none",
            bot->GetGUIDLow(), seq, ai->GetPullAdmissionTraceId(), reason, int(result), routeGate, partyCombat, prepActive, eligible);
        if (!bot->IsInWorld()) return result;
        bool const targetLocal = target && target->IsInWorld() && target->IsInMap(bot);
        auto snapshot = [&](Player* member)
        {
            if (!member) return;
            bool const world = member->IsInWorld();
            bool const sameMap = world && member->IsInMap(bot);
            if (!sameMap)
            {
                sLog.outError("[PB-PARTY] bot=%u seq=" UI64FMTD " member=%u map=0 inst=0 alive=-1 world=%d sameMap=0 combat=-1 victim=unknown sampling=not-local",
                    bot->GetGUIDLow(), seq, member->GetGUIDLow(), int(world));
                return;
            }
            Unit* victim = member->GetVictim();
            sLog.outError("[PB-PARTY] bot=%u seq=" UI64FMTD " member=%u map=%u inst=%u alive=%d world=1 sameMap=1 combat=%d victim=" UI64FMTD " mana=%u/%u targetAttacksMember=%d memberAttacksTarget=%d targetHasMemberAttacker=%d",
                bot->GetGUIDLow(), seq, member->GetGUIDLow(), member->GetMapId(), member->GetInstanceId(), int(member->IsAlive()), int(member->IsInCombat()),
                victim ? victim->GetObjectGuid().GetRawValue() : uint64(0), member->GetPower(POWER_MANA), member->GetMaxPower(POWER_MANA),
                targetLocal ? int(target->GetVictim() == member) : -1, targetLocal ? int(victim == target) : -1,
                targetLocal ? int(target->getAttackers().count(member) != 0) : -1);
            {
                std::lock_guard<std::mutex> lock(dungeonroute::StateMutex());
                auto const it = dungeonroute::States().find(member);
                if (it != dungeonroute::States().end())
                    sLog.outError("[PB-ROUTESAVED] bot=%u seq=" UI64FMTD " member=%u stage=%u curOrdSaved=%u lockOrd=%u intent=none",
                        bot->GetGUIDLow(), seq, member->GetGUIDLow(), uint32(it->second.stageOrd), uint32(it->second.ord), uint32(it->second.lockOrd));
                else
                    sLog.outError("[PB-ROUTESAVED] bot=%u seq=" UI64FMTD " member=%u state=none intent=none", bot->GetGUIDLow(), seq, member->GetGUIDLow());
            }
            std::lock_guard<std::mutex> lock(s_memMutex);
            auto const it = s_mem.find(member->GetGUIDLow());
            if (it == s_mem.end() || !it->second)
            {
                sLog.outError("[PB-PREPSAVED] bot=%u seq=" UI64FMTD " member=%u state=none", bot->GetGUIDLow(), seq, member->GetGUIDLow());
                return;
            }
            BotMem const* pm = it->second.get();
            sLog.outError("[PB-PREPSAVED] bot=%u seq=" UI64FMTD " member=%u prepDriver=" UI64FMTD " prepTarget=" UI64FMTD " prepStage=%u prepMap=%u prepInst=%u requestedAt=%u readyAt=%u resourcesReady=%d wasReady=%d recovering=%d",
                bot->GetGUIDLow(), seq, member->GetGUIDLow(), pm->prepDriver.GetRawValue(), pm->prepTarget.GetRawValue(), uint32(pm->prepStage),
                pm->prepMap, pm->prepInstance, pm->prepRequestedAt, pm->prepReadyAt, int(pm->prepResourcesReady), int(pm->prepWasReady), int(pm->prepRecovering));
        };
        snapshot(bot);
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (ref->getSource() != bot) snapshot(ref->getSource());
        return result;
    }

    static void ClearCombatPrep(BotMem* m)
    {
        if (PlayerbotAI::PullAdmissionTraceEnabled())
            sLog.outError("[PB-PREPCLEAR] ms=%u member=%u prepDriver=" UI64FMTD " prepTarget=" UI64FMTD " prepStage=%u prepMap=%u prepInst=%u requestedAt=%u readyAt=%u resourcesReady=%d wasReady=%d context=unavailable",
                WorldTimer::getMSTime(), m->guid, m->prepDriver.GetRawValue(), m->prepTarget.GetRawValue(), uint32(m->prepStage), m->prepMap, m->prepInstance,
                m->prepRequestedAt, m->prepReadyAt, int(m->prepResourcesReady), int(m->prepWasReady));
        m->prepDriver.Clear();
        m->prepTarget.Clear();
        m->prepRequestedAt = 0;
        m->prepReadyAt = 0;
        m->prepWasReady = false;
        m->prepResourcesReady = false;
    }

    // A native pending opening may preselect its victim without entering combat.
    // The exception belongs only to the exact, unexpired route preparation tuple.
    static bool NativePullReservation(Player* bot, BotMem* m, uint32 now)
    {
        if (!bot || !m || !bot->IsInWorld() || !bot->GetMap() || !m->prepRequestedAt
            || bot->IsInCombat() || bot->GetMapId() != m->prepMap
            || bot->GetInstanceId() != m->prepInstance
            || WorldTimer::getMSTimeDiff(m->prepRequestedAt, now) >= 30000)
            return false;
        Player* driver = bot->GetMap()->GetPlayer(m->prepDriver);
        Creature* target = bot->GetMap()->GetCreature(m->prepTarget);
        if (!driver || !driver->IsAlive() || !driver->IsInWorld() || driver->IsInCombat()
            || (driver != bot && (!bot->GetGroup() || driver->GetGroup() != bot->GetGroup()))
            || !target || !target->IsAlive() || !target->IsInWorld() || target->IsInCombat()
            || (driver->GetVictim() && driver->GetVictim() != target)
            || (bot->GetVictim() && (bot != driver || bot->GetVictim() != target)))
            return false;
        ai::PullStrategy* pull = ai::PullStrategy::Get(driver->GetPlayerbotAI());
        if (!pull || !pull->IsPullPendingToStart() || pull->GetTarget() != target)
            return false;
        if (pull->IsBossOpening(target) || pull->HasPendingManualPull()) return true;
        if (!dungeonroute::RouteEnabled()) return false;
        std::lock_guard<std::mutex> lock(dungeonroute::StateMutex());
        auto const it = dungeonroute::States().find(driver);
        return it != dungeonroute::States().end() && it->second.stageOrd == m->prepStage;
    }

    static bool CombatPrepActive(Player* bot, BotMem* m, uint32 now)
    {
        if (!m->prepRequestedAt)
            return false;
        Player* driver = bot->GetMap()->GetPlayer(m->prepDriver);
        Creature* target = bot->GetMap()->GetCreature(m->prepTarget);
        int routeEnabled = -1, driverStage = -1;
        bool const reservation = NativePullReservation(bot, m, now);
        // [2026-11-08] 死锁修正：准备窗口原先要求"driver 没有 victim（除非 native reservation）"，
        //   但 reservation 又要求 `pull->IsPullPendingToStart()`，而 RequestPull 只在准备通过后才发，
        //   于是"坦克先把要拉的怪选中 → 准备永远判无效 → 永远不 RequestPull"。
        //   实测 557：[PB-PREPINVALID] driverVictim=<非0> routeEnabled=-1 driverStage=-1，整组停死。
        //   ⇒ 只要 victim 就是本次要拉的那只目标，准备窗口仍然有效。
        bool const botVictimOk = !bot->GetVictim() || reservation
            || (bot == driver && target && bot->GetVictim() == target);
        bool const driverVictimOk = !driver || !driver->GetVictim() || reservation
            || (target && driver->GetVictim() == target);
        bool const valid = !bot->IsInCombat() && botVictimOk
            && bot->GetMapId() == m->prepMap && bot->GetInstanceId() == m->prepInstance
            && WorldTimer::getMSTimeDiff(m->prepRequestedAt, now) < 30000
            && driver && driver->IsAlive() && driver->IsInWorld()
            && (driver == bot || (bot->GetGroup() && driver->GetGroup() == bot->GetGroup()))
            && !driver->IsInCombat() && driverVictimOk
            && (reservation || ((routeEnabled = int(dungeonroute::RouteEnabled()))
                && (driverStage = int(dungeonroute::StateOf(driver).stageOrd)) == m->prepStage))
            && target && target->IsAlive() && target->IsInWorld() && !target->IsInCombat();
        if (!valid)
        {
            if (PlayerbotAI::PullAdmissionTraceEnabled())
            {
                TraceAdmissionDecision(bot->GetPlayerbotAI(), target, "prep-invalid-before-clear", false, -1, -1, 0);
                sLog.outError("[PB-PREPINVALID] bot=%u traceId=" UI64FMTD " now=%u age=%u driverExists=%d driverAlive=%d driverWorld=%d driverCombat=%d driverVictim=" UI64FMTD " routeEnabled=%d driverStage=%d targetExists=%d targetAlive=%d targetWorld=%d",
                    bot->GetGUIDLow(), bot->GetPlayerbotAI() ? bot->GetPlayerbotAI()->GetPullAdmissionTraceId() : uint64(0), now,
                    WorldTimer::getMSTimeDiff(m->prepRequestedAt, now), int(driver != nullptr), driver ? int(driver->IsAlive()) : -1,
                    driver ? int(driver->IsInWorld()) : -1, driver ? int(driver->IsInCombat()) : -1,
                    driver && driver->GetVictim() ? driver->GetVictim()->GetObjectGuid().GetRawValue() : uint64(0),
                    routeEnabled, driverStage, int(target != nullptr), target ? int(target->IsAlive()) : -1, target ? int(target->IsInWorld()) : -1);
            }
            ClearCombatPrep(m);
        }
        return valid;
    }

    static bool FsmAdmissionEligible(Player* bot, BotMem* m)
    {
        PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
        if (!ai || !m) return false;
        if (m->spec == Spec::Unknown) m->spec = DetectSpec(ai);
        bool derived = false;
        return ResolveMode(m, derived) == DecisionMode::Fsm && TP(m, "prep_enable", 1.0) >= 1.0;
    }

    static bool RouteAdmissionGate(Player* bot, BotMem* m)
    {
        if (bot && bot->GetPlayerbotAI())
            if (ai::PullStrategy* pull=ai::PullStrategy::Get(bot->GetPlayerbotAI()))
                if (pull->IsPullPendingToStart() && (pull->IsBossOpening() || pull->HasPendingManualPull())
                    && FsmAdmissionEligible(bot,m)) return true;
        if (!bot || !bot->GetMap() || !bot->GetMap()->IsDungeon() || !dungeonroute::RouteEnabled())
            return false;
        dungeonroute::MapRoute const* route = dungeonroute::GetMapRoute(bot->GetMapId());
        return route && route->loaded && route->verified && FsmAdmissionEligible(bot, m);
    }

    static bool PartyInCombat(Player* bot, bool includeVictim = true)
    {
        if (bot->IsInCombat()) return true;
        if (includeVictim && bot->GetVictim())
        {
            ai::PullStrategy* pull = ai::PullStrategy::Get(bot->GetPlayerbotAI());
            // Even an invalid/expired native pending must not turn victim selection
            // into a combat exemption. Its exact tuple is checked by the caller.
            if (!pull || !pull->IsPullPendingToStart()
                || !RouteAdmissionGate(bot, Mem(bot->GetGUIDLow())))
                return true;
        }
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (member && member->IsAlive() && member->IsInWorld()
                    && member->IsInMap(bot) && member->IsInCombat())
                    return true;
            }
        return false;
    }

    // A member that cannot acknowledge (fsm-pending / regrouping / casting / dead / low
    // mana) may not hold the whole party. After this long the driver pulls without that
    // member and logs it; low mana is skipped immediately (only recorded).
    static constexpr uint32 PrepAckTimeoutMs = 10000;
    // Re-arm throttle: an expired prep window is re-requested at most once per this gap.
    static constexpr uint32 PrepRearmMs = 2000;

    bool PrepareForPull(PlayerbotAI* driverAi, Unit* target, uint16 stageOrd)
    {
        Player* driver = driverAi ? driverAi->GetBot() : nullptr;
        if (!driver || !target || !driver->IsAlive() || !driver->IsInWorld()
            || !target->IsAlive() || !target->IsInWorld() || !driver->IsInMap(target))
            return false;
        uint32 const raw = WorldTimer::getMSTime();
        uint32 const now = raw ? raw : 1;
        bool ready = true;
        bool resourcesReady = true;
        std::string blockedBy;
        char const* blockedReason = "";
        BotMem* const prepMem = Mem(driver->GetGUIDLow());
        if (prepMem && prepMem->prepTarget != target->GetObjectGuid())
        {
            prepMem->prepBlockedAt.clear();
            prepMem->prepResetLogged.clear();
            prepMem->prepTimedOut = false;
        }
        uint32 prepSkipped = 0;
        char const* prepSkipReason = "";
        uint32 prepSkipWaited = 0;
        std::string prepSkippedList;
        auto waitFor = [&](Player* member, char const* reason)
        {
            ready = false;
            bool const resource = strcmp(reason, "mana") == 0 || strcmp(reason, "dead") == 0
                || strcmp(reason, "regroup") == 0 || strcmp(reason, "combat") == 0;
            if (resource)
                resourcesReady = false;
            // Missing acknowledgments are downstream of a resource barrier; report the cause.
            if (blockedBy.empty() || (resource && strcmp(blockedReason, "fsm-pending") == 0))
            {
                blockedBy = member ? member->GetName() : "offline";
                blockedReason = reason;
            }
        };
        // Soft barriers wait at most PrepAckTimeoutMs, then the member is skipped and
        // recorded. `combat` stays hard: a real fight is handled by the pickup path.
        auto softWait = [&](Player* member, char const* reason)
        {
            if (!prepMem)
            {
                waitFor(member, reason);
                return;
            }
            uint32& since = prepMem->prepBlockedAt[member ? member->GetGUIDLow() : 0];
            if (!since)
                since = now;
            uint32 const waited = WorldTimer::getMSTimeDiff(since, now);
            if (waited < PrepAckTimeoutMs)
            {
                waitFor(member, reason);
                return;
            }
            if (!prepSkipped)
            {
                prepSkipReason = reason;
                prepSkipWaited = waited;
            }
            if (member)
            {
                if (!prepSkippedList.empty())
                    prepSkippedList += ',';
                prepSkippedList += std::to_string(member->GetGUIDLow());
            }
            ++prepSkipped;
        };
        auto request = [&](Player* member)
        {
            // Only the current instance party can take part in this preparation.
            if (!member || !member->IsInWorld() || !member->IsInMap(driver))
                return;
            if (!member->IsAlive())
            {
                softWait(member, "dead"); // Allow resurrection up to the timeout.
                return;
            }
            float const regroupRange = PlayerbotAI::IsHeal(member)
                ? std::min(35.0f, partypos::UsableCombatRange(member, driver, partypos::ROLE_HEALER)) : 45.0f;
            float const regroupDx = member->GetPositionX() - driver->GetPositionX();
            float const regroupDy = member->GetPositionY() - driver->GetPositionY();
            float const regroupDz = member->GetPositionZ() - driver->GetPositionZ();
            if (PlayerbotAI::IsHeal(member)
                ? regroupDx * regroupDx + regroupDy * regroupDy + regroupDz * regroupDz > regroupRange * regroupRange
                : member->GetDistance(driver) > 45.0f)
                softWait(member, "regroup");
            BotMem* m = Mem(member->GetGUIDLow());
            if (PreparationNeedsRecovery(member, m))
            {
                // Low mana is recorded, never waited for: one OOM member must not stop
                // the pull (mana recovers between pulls).
                if (!m->prepManaSkipLogged)
                {
                    m->prepManaSkipLogged = true;
                    sLog.outError("[PB-PREP-SKIP] driver=%u member=%u reason=mana waited_ms=0",
                        driver->GetGUIDLow(), member->GetGUIDLow());
                }
            }
            if (member->IsNonMeleeSpellCasted(false, false, true))
                softWait(member, "casting");
            if (member->IsInCombat() || (member->GetVictim()
                && !(member == driver && m->prepTarget == target->GetObjectGuid()
                    && m->prepStage == stageOrd && NativePullReservation(member, m, now))))
            {
                ClearCombatPrep(m);
                waitFor(member, "combat");
                return;
            }
            // Pre-pull preparation may refill resources: the member is out of combat
            // (the combat branch above returned) and the pull has not started yet, so a
            // direct mana top-up and cooldown clear is preparation, not combat injection.
            {
                uint32 const manaMax = member->GetMaxPower(POWER_MANA);
                uint32 const manaBefore = member->GetPower(POWER_MANA);
                bool const manaChanged = manaMax && manaBefore < manaMax;
                member->RemoveAllCooldowns();
                if (manaMax)
                    member->SetPower(POWER_MANA, manaMax);
                bool const firstReset = prepMem && prepMem->prepResetLogged.insert(member->GetGUIDLow()).second;
                if (manaChanged || firstReset)
                    sLog.outError("[PB-PREP-RESET] guid=%u mana_before=%u mana_after=%u cd_cleared=1",
                        member->GetGUIDLow(), manaBefore, member->GetPower(POWER_MANA));
            }
            // All members share resource/busy/combat barriers; only managed bots owe an FSM ack.
            PlayerbotAI* ai = member->GetPlayerbotAI();
            if (!ai)
                return;
            if (!FsmAdmissionEligible(member, m))
                return;
            bool const same = m->prepDriver == driver->GetObjectGuid()
                && m->prepTarget == target->GetObjectGuid() && m->prepStage == stageOrd
                && m->prepMap == driver->GetMapId() && m->prepInstance == driver->GetInstanceId();
            if (!same || !m->prepRequestedAt
                || WorldTimer::getMSTimeDiff(m->prepRequestedAt, now) >= 30000)
            {
                m->prepReadyAt = 0;
                m->prepWasReady = false;
                m->prepManaSkipLogged = false;
                sLog.outError("[DPSFSM-PREP-WINDOW] %s phase=request driver=%u map=%u inst=%u stage=%u target=" UI64FMTD,
                    member->GetName(), driver->GetGUIDLow(), driver->GetMapId(), driver->GetInstanceId(),
                    uint32(stageOrd), target->GetObjectGuid().GetRawValue());
            }
            m->prepDriver = driver->GetObjectGuid();
            m->prepTarget = target->GetObjectGuid();
            m->prepStage = stageOrd;
            m->prepMap = driver->GetMapId();
            m->prepInstance = driver->GetInstanceId();
            m->prepRequestedAt = now;
            if (!m->prepReadyAt || WorldTimer::getMSTimeDiff(m->prepReadyAt, now) >= 1000
                || member->HasGCD(nullptr))
                softWait(member, "fsm-pending");
            else if (prepMem)
                prepMem->prepBlockedAt.erase(member->GetGUIDLow());
        };
        request(driver);
        if (Group* group = driver->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (ref->getSource() != driver)
                    request(ref->getSource());
        auto resourceGate = [&](Player* member)
        {
            if (!member || !member->IsInWorld() || !member->IsInMap(driver) || !member->GetPlayerbotAI())
                return;
            BotMem* m = Mem(member->GetGUIDLow());
            if (m->prepDriver != driver->GetObjectGuid() || m->prepTarget != target->GetObjectGuid()
                || m->prepStage != stageOrd || m->prepMap != driver->GetMapId()
                || m->prepInstance != driver->GetInstanceId())
                return;
            m->prepResourcesReady = resourcesReady;
            if (!resourcesReady)
            {
                m->prepReadyAt = 0;
                m->prepWasReady = false;
            }
        };
        resourceGate(driver);
        if (Group* group = driver->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (ref->getSource() != driver)
                    resourceGate(ref->getSource());
        // A skipped member is reported so "who held the pull" is never invisible.
        if (prepSkipped && prepMem
            && (!prepMem->prepTimeoutLogAt
                || WorldTimer::getMSTimeDiff(prepMem->prepTimeoutLogAt, now) >= 10000))
        {
            prepMem->prepTimeoutLogAt = now;
            sLog.outError("[PB-PREP-TIMEOUT] driver=%u skipped=%u waited_ms=%u reason=%s members=%s",
                driver->GetGUIDLow(), prepSkipped, prepSkipWaited,
                prepSkipReason ? prepSkipReason : "", prepSkippedList.c_str());
        }
        BotMem* driverMem = Mem(driver->GetGUIDLow());
        if (!ready && (!driverMem->prepAdmissionLogAt
            || WorldTimer::getMSTimeDiff(driverMem->prepAdmissionLogAt, now) >= 10000))
        {
            driverMem->prepAdmissionLogAt = now;
            sLog.outError("[DPSFSM-PREP-WAIT] %s blocked_by=%s reason=%s map=%u inst=%u stage=%u target=" UI64FMTD,
                driver->GetName(), blockedBy.c_str(), blockedReason, driver->GetMapId(), driver->GetInstanceId(),
                uint32(stageOrd), target->GetObjectGuid().GetRawValue());
        }
        if (!ready)
            if (ai::PullStrategy* pull = ai::PullStrategy::Get(driverAi))
                pull->ReportPreparationWait(target, blockedReason, blockedBy);
        return TraceAdmissionDecision(driverAi, target, ready ? "prepare-ready" : blockedReason, ready);
    }

    // [2026-11-02 站长口径] **Upkeep 层**（战斗中）：与 Prep **同一张表**，只做"当前缺失/即将过期"的项。
    //   优先级（站长口径）：`救急 > 爆发 > Upkeep(形态/盾/图腾/宠物/圣印) > 常规循环`。
    //   这里用**上一 tick 的状态**做近似：Flee/Burst/Execute/Emergency/Survival/Dispel/Taunt/Pickup
    //   这些"救急/爆发"档位里**不插** Upkeep；其它档位（Maintain/Burn/Aoe/Approach/Instant/Prep/Idle）
    //   先补再输出 ⇒ Upkeep 排在填充技之前。最多滞后一个 tick，不影响语义。
    //   ⚠ 战斗中施法权始终在状态机（站长铁律）：Upkeep 自己放；失败只记日志、**绝不 Decline 死循环**，
    //     放不出就把这一手还给本专精的战斗图（Decline = 继续常规循环，不是交回引擎）。
    bool WaitingForPreparation(PlayerbotAI* ai, Unit* target)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap())
            return TraceAdmissionDecision(ai, target, "waiting-invalid-bot", false);
        BotMem* m = Mem(bot->GetGUIDLow());
        uint32 const now = WorldTimer::getMSTime();
        if (!FsmAdmissionEligible(bot, m))
            return TraceAdmissionDecision(ai, target, "waiting-unmanaged", false, -1, -1, -1, 0);
        // An existing fight takes precedence over admission for a fresh opening.
        if (PartyInCombat(bot))
            return TraceAdmissionDecision(ai, target, "waiting-existing-party-combat", false, -1, 1, -1, 1);
        Player* driver = bot->GetMap()->GetPlayer(m->prepDriver);
        PlayerbotAI* driverAi = driver ? driver->GetPlayerbotAI() : nullptr;
        bool prepActive = CombatPrepActive(bot, m, now ? now : 1);
        if (!prepActive)
        {
            // The 30 s window may have lapsed (or another path cleared it): re-arm
            // through the driver instead of parking this member forever, then re-check.
            uint32 const rearmNow = now ? now : 1;
            if (driverAi && m->prepTarget
                && (!m->prepRearmAt || WorldTimer::getMSTimeDiff(m->prepRearmAt, rearmNow) >= PrepRearmMs))
            {
                m->prepRearmAt = rearmNow;
                ++m->prepRearmCount;
                sLog.outError("[PB-PREP-REARM] driver=%u attempt=%u reason=waiting-window-expired",
                    driver ? driver->GetGUIDLow() : 0, m->prepRearmCount);
                if (Creature* rearmTarget = bot->GetMap()->GetCreature(m->prepTarget))
                {
                    PrepareForPull(driverAi, rearmTarget, m->prepStage);
                    prepActive = CombatPrepActive(bot, m, rearmNow);
                }
            }
        }
        if (!prepActive)
        {
            bool const gate = RouteAdmissionGate(bot, m);
            return TraceAdmissionDecision(ai, target, "waiting-no-active-prep", gate, int(gate), 0, 0, 1);
        }
        if (!target || target->GetObjectGuid() != m->prepTarget)
            return TraceAdmissionDecision(ai, target, "waiting-target-mismatch", true, -1, 0, 1, 1);
        if (!driverAi)
            return TraceAdmissionDecision(ai, target, "waiting-no-driver-ai", true, -1, 0, 1, 1);
        if (!PrepareForPull(driverAi, target, m->prepStage))
            return TraceAdmissionDecision(ai, target, "waiting-prep-pending", true, -1, 0, 1, 1);
        ai::PullStrategy* pull = ai::PullStrategy::Get(driverAi);
        // Readiness does not transfer the opening to a generic attack. Reserve an
        // applicable ranged pull for its controller, including the request/cast gap.
        // A genuinely inapplicable pull path may still use the route's melee fallback.
        bool const reserve = !encountertactics::IgnoresThreat(target)
            && pull && (pull->IsPullPendingToStart() || pull->CanDoPullAction(target));
        return TraceAdmissionDecision(ai, target, "waiting-prepared-pull-reservation", reserve, -1, 0, 1, 1);
    }

    bool CanRequestPreparedPull(PlayerbotAI* ai, Unit* target)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !target || !bot->IsInWorld() || !bot->GetMap())
            return TraceAdmissionDecision(ai, target, "request-invalid-input", false);
        BotMem* m = Mem(bot->GetGUIDLow());
        if (!RouteAdmissionGate(bot, m))
            return TraceAdmissionDecision(ai, target, "request-unmanaged", true, 0);
        if (PartyInCombat(bot))
            return TraceAdmissionDecision(ai, target, "request-existing-party-combat", true, 1, 1);
        uint32 const now = WorldTimer::getMSTime();
        if (!CombatPrepActive(bot, m, now ? now : 1))
        {
            // A manual pull after follow/reset has no autonomous route reservation.
            // Reserve its exact target now; spell execution still waits for the
            // same party preparation acknowledgments in CanExecutePreparedPull.
            PrepareForPull(ai, target, 0);
            if (!CombatPrepActive(bot, m, now ? now : 1))
                return TraceAdmissionDecision(ai, target, "request-no-active-prep", false, 1, 0, 0);
        }
        if (m->prepDriver != bot->GetObjectGuid())
            return TraceAdmissionDecision(ai, target, "request-driver-mismatch", false, 1, 0, 1);
        if (m->prepTarget != target->GetObjectGuid())
            return TraceAdmissionDecision(ai, target, "request-target-mismatch", false, 1, 0, 1);
        bool const ready = PrepareForPull(ai, target, m->prepStage);
        return TraceAdmissionDecision(ai, target, ready ? "request-prepared" : "request-prep-reserved", true, 1, 0, 1);
    }

    bool CanExecutePreparedPull(PlayerbotAI* ai, Unit* target)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !target || !bot->IsInWorld() || !bot->GetMap())
            return TraceAdmissionDecision(ai, target, "execute-invalid-input", false);
        BotMem* m = Mem(bot->GetGUIDLow());
        if (!RouteAdmissionGate(bot, m))
            return TraceAdmissionDecision(ai, target, "execute-unmanaged", true, 0);
        if (!bot->IsAlive() || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot))
            return TraceAdmissionDecision(ai, target, "execute-invalid-local-target", false, 1);
        ai::PullStrategy* pull = ai::PullStrategy::Get(ai);
        if (pull && pull->IsPullPendingToStart() && pull->GetTarget() == target && pull->IsPlayerRangedPullTarget(target))
            return TraceAdmissionDecision(ai, target, "execute-player-ranged-pull", true, 1);
        // Victim selection and engine state are not evidence of an existing fight.
        if (PartyInCombat(bot, false))
            return TraceAdmissionDecision(ai, target, "execute-existing-party-combat", true, 1, 1);
        uint32 const now = WorldTimer::getMSTime();
        if (!CombatPrepActive(bot,m,now ? now : 1) && pull
            && (pull->IsBossOpening(target) || pull->HasPendingManualPull()))
        {
            // Only the preparation of a pull that has not started begins a new plan;
            // a live fight keeps its plan even after the preparation window lapses.
            if (!bot->IsInCombat() && pull->IsPullPendingToStart())
                ai::spread::ResetPlan(bot);
            uint32 const rearmAt = now ? now : 1;
            if (!m->prepRearmAt || WorldTimer::getMSTimeDiff(m->prepRearmAt, rearmAt) >= PrepRearmMs)
            {
                m->prepRearmAt = rearmAt;
                ++m->prepRearmCount;
                sLog.outError("[PB-PREP-REARM] driver=%u attempt=%u reason=execute-window-expired",
                    bot->GetGUIDLow(), m->prepRearmCount);
                (void)PrepareForPull(ai,target,0);
            }
        }
        // [2026-11-23 站长口径] **手动 push 不受"战斗前准备窗口"限制**。
        //   `CombatPrepActive()` 要求 bot / 驱动者 / 目标**三者都不在战斗**，而 push 的语义
        //   本来就是"坦克带着队伍往前推"，实战几乎总发生在已经打起来的时候 ⇒ 旧判据让
        //   push 永久停在 `execute-no-active-prep`，坦克推不动下一波。
        //   只豁免玩家真下的手动 push（`HasPendingManualPull()`），自动 pull/开 Boss 仍走准备窗口。
        if (pull && pull->HasPendingManualPull() && !CombatPrepActive(bot, m, now ? now : 1))
            return TraceAdmissionDecision(ai, target, "execute-manual-push", true, 1, 0, 0);
        if (!CombatPrepActive(bot, m, now ? now : 1))
        if (m->prepDriver != bot->GetObjectGuid())
            return TraceAdmissionDecision(ai, target, "execute-driver-mismatch", false, 1, 0, 1);
        if (m->prepTarget != target->GetObjectGuid())
            return TraceAdmissionDecision(ai, target, "execute-target-mismatch", false, 1, 0, 1);
        if (!pull || !pull->IsPullPendingToStart() || pull->GetTarget() != target)
            return TraceAdmissionDecision(ai, target, "execute-pending-mismatch", false, 1, 0, 1);
        bool const closeBoss = pull->IsBossOpening(target);
        // Regroup behind the tank before planning combat routes: routes must start
        // from the positions the party actually reaches. BeginPull stays idempotent
        // for this pull (only a new request retries a failed solve) and is called
        // before the admitted fast path, so no tick is admitted without a live plan.
        bool const entryReady = !closeBoss || bossopening::EntryReady(ai,target);
        bool plannedReady = !closeBoss;
        if (closeBoss && entryReady && bot->GetGroup())
        {
            auto const profiles=ai::spread::Profiles();
            if(profiles.find({bot->GetMapId(),target->GetEntry()})!=profiles.end())
                plannedReady=ai::spread::BeginPull(bot,target,uint32(pull->GetPullStartTime()));
            else plannedReady=true; // No configured spread: nothing to prepare.
        }
        if (closeBoss && m->bossPullAdmitted == target->GetObjectGuid()
            && m->bossPullAdmittedRequest == pull->GetPullStartTime())
            return TraceAdmissionDecision(ai, target, "execute-close-prepared", true, 1, 0, 1);
        bool const ready = PrepareForPull(ai, target, m->prepStage) && entryReady && plannedReady;
        if (!ready && !entryReady)
            pull->ReportStatus("暂未起手：正在等待队伍完成 Boss 区域进场。");
        else if (!ready && !plannedReady)
            pull->ReportStatus("暂未起手：Boss 战站位方案尚未准备完成。");
        if (ready && closeBoss)
        {
            m->bossPullAdmitted=target->GetObjectGuid();
            m->bossPullAdmittedRequest=pull->GetPullStartTime();
        }
        return TraceAdmissionDecision(ai, target, ready ? "execute-prepared" : "execute-prep-pending", ready, 1, 0, 1);
    }

    float HealingTargetRange(Player* bot)
    {
        return bot ? float(TP(Mem(bot->GetGUIDLow()), "heal_range", 35.0)) : 0.0f;
    }

    bool HasPendingEmergencyHeal(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !PlayerbotAI::IsHeal(bot))
            return false;
        BotMem* m = Mem(bot->GetGUIDLow());
        Snapshot s;
        s.bot = bot;
        std::vector<HealTgt> list;
        HealCollectTargets(ai, m, s, list, true);
        float projectedPct;
        encountertactics::Rule rule;
        float const floor = encountertactics::Enemy(bot,&rule) ? rule.healFloor : 0.0f;
        return HealLowestProjected(list, projectedPct)
            && projectedPct < std::max(TP(m, "emergency_hp", 35.0),double(floor));
    }

    bool OwnsMaintenance(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsAlive() || !bot->IsInWorld())
            return false;
        return FsmAdmissionEligible(bot, Mem(bot->GetGUIDLow()));
    }

    bool DeferEngineFormAction(PlayerbotAI* ai, std::string const& name)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsAlive() || !bot->IsInWorld())
            return false;
        BotMem* m = Mem(bot->GetGUIDLow());
        if (m->insideFsm || !OwnsMaintenance(ai))
            return false;
        if (bot->getClass() == CLASS_WARRIOR)
            return name == "battle stance" || name == "defensive stance" || name == "berserker stance";
        if (bot->getClass() != CLASS_DRUID)
            return false;
        if (name == "bear form" || name == "dire bear form" || name == "cat form"
            || name == "moonkin form" || name == "tree of life")
            return true;
        // Native caster-form prerequisites must not strip a fighting tank.
        // Out-of-combat resurrection remains available; FSM recovery and
        // encounter support run insideFsm and can intentionally leave form.
        return bot->IsInCombat() && TankKindOf(ai, m) == TankKind::Bear
            && (name == "caster form" || name == "balance caster form"
                || name == "restoration caster form" || name == "balance or restoration caster form");
    }

    bool DeferEngineShortPreparation(PlayerbotAI* ai, uint32 spellId)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !spellId || !bot->IsAlive() || !bot->IsInWorld())
            return false;
        BotMem* m = Mem(bot->GetGUIDLow());
        if (m->insideFsm)
            return false; // This extra ownership gate applies only to native engine callers.
        // Persistent combat forms belong to FSM maintenance on every map and
        // in every combat state, including the caster window for drinks/buffs.
        for (char const* name : { "battle stance", "defensive stance", "berserker stance",
            "bear form", "dire bear form", "cat form", "moonkin form", "tree of life" })
            if (spellId == SpellId(ai, bot, m, name, false) && DeferEngineFormAction(ai, name))
                return true;
        if (!bot->GetMap()->IsDungeon() || bot->IsInCombat() || bot->GetVictim())
            return false;
        bool derived = false;
        if (ResolveMode(m, derived) != DecisionMode::Fsm || TP(m, "prep_enable", 1.0) < 1.0)
            return false;
        // Explicit preparation skills only: drinks, resource spells, healing,
        // resurrection and travel retain their existing engine paths.
        static char const* const names[] = {
            // These combat forms are also FSM prerequisites: the engine must not
            // re-shift while the preparation layer deliberately drinks/buffs in caster form.
            "bear form", "dire bear form", "cat form", "moonkin form", "tree of life",
            "battle stance", "defensive stance", "berserker stance", "lightning shield", "water shield",
            "battle shout", "commanding shout", "shield block", "holy shield", "stealth",
            "seal of righteousness", "seal of wisdom", "seal of command", "seal of blood",
            "seal of vengeance", "seal of the crusader", "seal of justice", "seal of light",
            "strength of earth totem", "stoneskin totem", "tremor totem", "totem of wrath",
            "windfury totem", "grace of air totem", "wrath of air totem",
            "searing totem", "magma totem", "fire nova totem", "fire elemental totem", "earth elemental totem"
        };
        uint32 const first = sSpellMgr.GetFirstSpellInChain(spellId);
        for (char const* name : names)
        {
            uint32 const id = SpellId(ai, bot, m, name, false);
            if (!id)
                continue;
            uint32 const root = sSpellMgr.GetFirstSpellInChain(id);
            if ((first ? first : spellId) == (root ? root : id))
            {
                // Shield choice belongs to the FSM even during recovery;
                // native water-shield overrides must not restart the overwrite loop.
                return true;
            }
        }
        return false;
    }

    ai::dpsfsm::TickResult TickUpkeep(PlayerbotAI* ai, BotMem* m, Snapshot& s, bool requiresTankForm)
    {
        using ai::dpsfsm::TickResult;
        if (!ai || !m || !s.bot)
            return TickResult::Decline;
        switch (m->state)
        {
            case State::Flee: case State::Burst: case State::Execute:
            case State::Emergency: case State::Survival:
            case State::Dispel: case State::Taunt: case State::Pickup:
                return TickResult::Decline;    // 救急/爆发档：这一手让给它们
            default:
                break;
        }
        uint32 const now = WorldTimer::getMSTime();
        if (!requiresTankForm && m->lastCombatUpkeepAt
            && WorldTimer::getMSTimeDiff(m->lastCombatUpkeepAt, now) < 4000)
            return TickResult::Decline;

        TickResult const result = TickPrepCore(ai, m, s, true);
        if (result == TickResult::Acted)
            m->lastCombatUpkeepAt = now ? now : 1;
        return result;
    }

    // Emergency skills formerly lived in unrelated legacy trigger queues or inside
    // rotations after the threat hold. The FSM now owns eligibility, ordering and
    // recovery; existing self actions retain native checks and vanish side effects.
    static bool EmergencyRecovery(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        if (m->emergencyFeignSpell)
        {
            uint32 const spell = m->emergencyFeignSpell;
            m->emergencyFeignSpell = 0;
            bool const present = bot->HasAura(spell);
            if (present) bot->RemoveAurasDueToSpell(spell);
            m->scanCacheValid = false;
            if (present)
            {
                m->state = State::Recover;
                m->holdThisTick = true;
                sLog.outError("[DPSFSM-EMERGENCY] bot=%s action=remove-feign-death spell=%u", bot->GetName(), spell);
                return true;
            }
        }
        bool protectedRecovery = false;
        if (m->emergencyVanished)
        {
            protectedRecovery = bot->HasStealthAura() && bot->GetHealthPercent() < sPlayerbotAIConfig.lowHealth;
            if (!protectedRecovery) m->emergencyVanished = false;
        }
        if (!m->emergencyBlindTarget.IsEmpty())
        {
            Unit* target = bot->GetMap()->GetUnit(m->emergencyBlindTarget);
            bool const blindRecovery = target && target->IsAlive() && target->GetSpellAuraHolder(SpellId(ai, bot, m, "blind", false))
                && bot->GetVictim() == target && bot->GetHealthPercent() < sPlayerbotAIConfig.lowHealth;
            protectedRecovery = protectedRecovery || blindRecovery;
            if (!blindRecovery) m->emergencyBlindTarget.Clear();
        }
        if (!protectedRecovery) return false;
        SuspendOffense(bot);
        m->state = State::Recover;
        HoldWait(m, "emergency-recovery");
        m->holdThisTick = true;
        return true;
    }

    static bool EmergencyBlindSafe(Player* bot, Unit* target)
    {
        if (!target || target->GetTypeId() != TYPEID_UNIT || target->GetVictim() != bot
            || !target->IsAlive() || !target->IsInMap(bot)
            || static_cast<Creature*>(target)->IsWorldBoss()
            || sObjectMgr.IsEncounter(target->GetEntry(), target->GetMapId()) || target->HasBreakableByDamageCrowdControlAura()
            || target->HasAuraType(SPELL_AURA_PERIODIC_DAMAGE) || target->HasAuraType(SPELL_AURA_PERIODIC_DAMAGE_PERCENT)
            || target->HasAuraType(SPELL_AURA_PERIODIC_LEECH)) return false;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInMap(bot)) continue;
                if (member != bot && member->GetVictim() == target) return false;
                if (Pet* pet = member->GetPet())
                    if (pet->GetVictim() == target) return false;
            }
        return true;
    }

    static bool ExecuteEmergencySelf(PlayerbotAI* ai, BotMem* m, Snapshot& s, char const* name)
    {
        uint32 const id = SpellId(ai, s.bot, m, name, false);
        if (ai->SkillIssuedThisTick() || !Ready(s.bot, id)) return false;
        Action* action = ai->GetAiObjectContext()->GetAction(name);
        if (!action || action->GetTarget() != s.bot || !action->isUseful() || !action->isPossible()) return false;
        Event event;
        if (!action->Execute(event) || !ai->SkillIssuedThisTick()) return false;
        ++m->castCount;
        m->lastCastId = id;
        m->lastOk[id] = time(nullptr);
        m->castThisTick = true;
        return true;
    }

    static bool TickEmergencySkills(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        using namespace ai::dpsfsm::policy;
        EmergencyInput in;
        switch (bot->getClass())
        {
            case CLASS_PRIEST:
                if (m->spec != Spec::Shadow) return false;
                in.role = EmergencyClass::Priest; break;
            case CLASS_WARLOCK: in.role = EmergencyClass::Warlock; break;
            case CLASS_HUNTER: in.role = EmergencyClass::Hunter; break;
            case CLASS_ROGUE: in.role = EmergencyClass::Rogue; break;
            default: return false;
        }
        if (in.role == EmergencyClass::Warlock && !bot->IsInCombat())
        {
            m->engagedAt = 0;
            m->shatterUsed = false;
        }
        if (PlayerbotAI::IsTank(bot) || !bot->IsInCombat() || ai->SkillIssuedThisTick()
            || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        in.inCombat = true;
        in.lowHealth = bot->GetHealthPercent() < sPlayerbotAIConfig.lowHealth;
        in.criticalHealth = bot->GetHealthPercent() < sPlayerbotAIConfig.criticalHealth;
        in.evasionActive = in.role == EmergencyClass::Rogue && ai->HasAura("evasion", bot);

        // Fresh emergency inputs: no 300ms rotation snapshot cache and no
        // assumption that the chosen DPS target is the enemy actually attacking us.
        std::vector<Player*> tanks;
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (member && member != bot && member->IsAlive() && member->IsInWorld()
                    && member->IsInMap(bot) && !member->IsBeingTeleported() && PlayerbotAI::IsTank(member))
                    tanks.push_back(member);
            }
        in.vanishAllowed = !tanks.empty();
        Unit* reliefTarget = nullptr;
        Unit* blindTarget = nullptr;
        float reliefRatio = 0.0f;
        bool reliefHigh = false;
        float reliefMine = 0.0f, reliefTank = 0.0f;
        auto observe = [&](Unit* enemy)
        {
            if (!enemy || !enemy->IsAlive() || !enemy->IsInWorld() || !enemy->IsInMap(bot) || !bot->CanAttack(enemy)) return;
            if (enemy->GetVictim() == bot)
            {
                in.underAttack = true;
                in.meleePressure = in.meleePressure || enemy->CanReachWithMeleeAttack(bot);
                if (in.role == EmergencyClass::Rogue && in.lowHealth && !blindTarget && EmergencyBlindSafe(bot, enemy)) blindTarget = enemy;
            }
            if (!AttackAction::ShouldControlThreat(ai, bot, enemy)) return;
            float tankThreat = 0.0f;
            for (Player* tank : tanks) tankThreat = std::max(tankThreat, enemy->getThreatManager().getThreat(tank));
            float const mine = enemy->getThreatManager().getThreat(bot);
            // Do not dump an unopened pack onto the healer before a tank has threat.
            if (tankThreat <= 0.0f || mine <= 0.0f) return;
            float const ratio = mine / tankThreat;
            bool const high = AttackAction::WaitingForTankThreat(ai, bot, enemy)
                || enemy->GetVictim() == bot || ratio >= float(TP(m, "threat_danger", 0.95));
            in.threatHigh = in.threatHigh || high;
            if (!reliefTarget || (high && !reliefHigh) || (high == reliefHigh && ratio > reliefRatio))
            {
                reliefTarget = enemy; reliefRatio = ratio; reliefHigh = high; reliefMine = mine; reliefTank = tankThreat;
            }
        };
        observe(bot->GetVictim());
        for (Unit* enemy : bot->getAttackers())
            if (enemy != bot->GetVictim()) observe(enemy);
        in.blindSafe = blindTarget != nullptr;
        in.threatRising = in.threatHigh || (reliefTarget && reliefRatio >= float(TP(m, "threat_throttle", 0.80)));
        if (in.role == EmergencyClass::Priest && TP(m, "fade_throttle", 1.0) < 1.0) in.threatRising = false;

        if (in.role == EmergencyClass::Warlock)
        {
            uint32 const now = WorldTimer::getMSTime();
            if (!m->engagedAt) m->engagedAt = now ? now : 1;
            uint32 const elapsed = WorldTimer::getMSTimeDiff(m->engagedAt, now ? now : 1);
            time_t const nowT = time(nullptr);
            bool const burstDue = nowT < m->burstUntil || nowT - m->lastBurst >= time_t(TP(m, "burst_interval", 120.0));
            in.predictiveShatter = !m->shatterUsed && burstDue
                && elapsed >= uint32(TP(m, "shatter_min_engage_ms", 20000.0))
                && ((reliefTarget && reliefMine + float(TP(m, "burst_threat_est", 3000.0)) > reliefTank)
                    || TP(m, "shatter_force", 0.0) >= 1.0);
            if (in.predictiveShatter)
            {
                Snapshot burst;
                BuildSnapshot(ai, m, burst);
                ThreatLevel const threat = EvalThreat(m, burst);
                State const next = (m->spec == Spec::Destruction)
                    ? EvalWarlock(ai, m, burst, threat) : EvalWarlockDots(ai, m, burst, threat);
                in.predictiveShatter = next == State::Burst;
            }
        }
        EmergencyPlan const plan = PlanEmergency(in);
        Snapshot s;
        s.bot = bot; s.target = reliefTarget ? reliefTarget : bot->GetVictim();
        s.selfHp = bot->GetHealthPercent();
        for (std::size_t i = 0; i < plan.count; ++i)
        {
            EmergencySkill const skill = plan.skills[i];
            char const* name = nullptr;
            bool acted = false;
            switch (skill)
            {
                case EmergencySkill::Evasion: name = "evasion"; break;
                case EmergencySkill::Vanish: name = "vanish"; break;
                case EmergencySkill::Fade: name = "fade"; break;
                case EmergencySkill::Soulshatter: name = "soulshatter"; break;
                case EmergencySkill::FeignDeath: name = "feign death"; break;
                // Feint's legacy buff action targets self; native TBC Feint must
                // instead receive the enemy whose threat is being reduced.
                case EmergencySkill::Feint:
                    name = "feint";
                    acted = reliefTarget && CastChecked(ai, m, s, name, reliefTarget);
                    break;
                case EmergencySkill::Blind:
                    name = "blind";
                    acted = blindTarget && CastChecked(ai, m, s, name, blindTarget);
                    break;
            }
            if (skill != EmergencySkill::Feint && skill != EmergencySkill::Blind)
                acted = ExecuteEmergencySelf(ai, m, s, name);
            if (!acted) continue;
            m->state = (skill == EmergencySkill::Evasion || skill == EmergencySkill::Vanish || skill == EmergencySkill::Blind)
                ? State::Survival : State::ThreatRelief;
            if (skill == EmergencySkill::Soulshatter) m->shatterUsed = true;
            if (skill == EmergencySkill::FeignDeath) m->emergencyFeignSpell = m->lastCastId;
            if (skill == EmergencySkill::Vanish) m->emergencyVanished = true;
            if (skill == EmergencySkill::Blind) m->emergencyBlindTarget = blindTarget->GetObjectGuid();
            if (skill == EmergencySkill::Vanish || skill == EmergencySkill::FeignDeath
                || (skill == EmergencySkill::Blind && bot->GetVictim() == blindTarget)) SuspendOffense(bot);
            m->scanCacheValid = false;
            sLog.outError("[DPSFSM-EMERGENCY] bot=%s state=%s action=%s spell=%u hp=%.0f threat=%.3f",
                bot->GetName(), StateName(m->state), name, m->lastCastId, s.selfHp, reliefRatio);
            return true;
        }
        return false;
    }

    // ==========================================================================
    // Necessary strategy behavior is arbitrated inside the FSM, before its rotation.
    // The engine admits mounted Boss rules and semantic support/interrupt candidates,
    // including movement prerequisites. It never admits an ordinary legacy rotation.
    // One real successful action consumes this tick, even when it is movement rather
    // than a spell; failure leaves the FSM rotation available. No SIM-specific policy.
    // ==========================================================================
    static bool RomuloJulianneFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        Unit* target = operalovers::Focus(bot);
        if (!target || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)
            || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
        Unit* previous = bot->GetVictim();
        if (previous != target)
        {
            dpsfsm::SuspendOffense(bot);
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(target, ai->IsMelee(bot));
            ai->GetAiObjectContext()->GetValue<ObjectGuid>("old target")->Set(
                previous ? previous->GetObjectGuid() : ObjectGuid());
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }

    static bool WizardOfOzFireFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        auto const fight = wizardofoz::Inspect(bot);
        Unit* straw = fight.straw;
        if (!fight.active || !straw || !straw->IsInCombat()
            || straw->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER)
            || !PossibleAttackTargetsValue::AllowsTarget(straw, bot)
            || wizardofoz::FireOwner(bot) != bot) return false;
        Unit* target = encountertactics::ManualFocus(bot);
        if (!target) target = straw;
        Unit* previous = bot->GetVictim();
        if (previous != target)
        {
            bot->InterruptNonMeleeSpells(false);
            if (previous) bot->MeleeAttackStop(previous);
            bot->Attack(target, false);
        }
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }

    static bool ReachWizardOfOzSpell(PlayerbotAI* ai, Unit* target, char const* spell)
    {
        Player* bot = ai->GetBot();
        float range = 0.0f;
        if (!ai->GetSpellRange(spell, &range) || range <= 0.0f
            || (bot->GetDistance(target) < range - 0.5f && bot->IsWithinLOSInMap(target, true))) return false;
        struct ReachMechanic : ReachSpellAction
        {
            using MovementAction::isPossible;
            Unit* target;
            ReachMechanic(PlayerbotAI* ai, Unit* target) : ReachSpellAction(ai), target(target) {}
            Unit* GetTarget() override { return target; }
            float GetApproachRange(Unit*) const override { return std::max(0.0f, range - 0.5f); }
        } reach(ai, target);
        reach.Qualify(std::string(spell) + "::current target");
        Event event;
        return reach.isPossible() && reach.isUseful() && reach.Execute(event);
    }

    static bool TryWizardOfOzSpells(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai->GetBot();
        auto const fight = wizardofoz::Inspect(bot);
        if (!fight.active) return false;
        Snapshot s;
        s.bot = bot;
        s.target = bot->GetVictim();
        if (wizardofoz::ControlLion(bot, fight) && wizardofoz::FearOwner(bot) == bot
            && fight.lion->IsInCombat() && PossibleAttackTargetsValue::AllowsTarget(fight.lion, bot))
        {
            uint32 const id = SpellId(ai, bot, m, "fear", false);
            SpellEntry const* fear = sServerFacade.LookupSpellInfo(id);
            int const renew = fear ? GetSpellCastTime(fear, bot) + 500 : 0;
            if (TargetAuraRemain(ai, bot, m, "fear", fight.lion) <= renew)
            {
                Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                if (cast && cast->m_spellInfo->Id != id && cast->m_targets.getUnitTarget()
                    && !bot->IsFriend(cast->m_targets.getUnitTarget())) bot->InterruptNonMeleeSpells(false);
                if (!bot->IsNonMeleeSpellCasted(false, false, true)
                    && (TryCast(ai, m, s, "fear", fight.lion)
                        || ReachWizardOfOzSpell(ai, fight.lion, "fear"))) return true;
            }
        }
        if (bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        Unit* manual = encountertactics::ManualFocus(bot);
        if (fight.straw && (!manual || manual == fight.straw)
            && fight.straw->IsInCombat() && wizardofoz::FireOwner(bot) == bot
            && PossibleAttackTargetsValue::AllowsTarget(fight.straw, bot)
            && !AttackAction::WaitingForTankThreat(ai, bot, fight.straw))
        {
            char const* spell = wizardofoz::FireSpell(bot);
            if (spell && (TryCast(ai, m, s, spell, fight.straw)
                || ReachWizardOfOzSpell(ai, fight.straw, spell))) return true;
        }
        return false;
    }

    static bool TryBossMechanicDecision(PlayerbotAI* ai, BotMem* m)
    {
        if (!ai || !m)
            return false;

        Player* bot = ai->GetBot();
        if (!bot || !bot->IsInWorld() || !bot->IsAlive())
            return false;

        // One production support/mechanic path, independent of SIM registration and map type.
        // Out-of-combat resurrection remains in the non-combat engine.
        if (!bot->IsInCombat())
            return false;

        if (TryWizardOfOzSpells(ai, m)) return true;

        // [2026-11-07 站长口径·机制预通道] 控制状态**不在这层一刀切**。
        //   上一版在这里 `STUNNED|FLEEING|CONFUSED|ROOT` 直接 return false，等于把"被恐惧时用
        //   will of the forsaken 自解"这条正例也挡死（而 boss_common 的恐惧自解/恐惧结界正是**被控时**
        //   才需要）。技能级准入交给动作自己：`Action::isPossible()` → `PlayerbotAI::CanCastSpell()`
        //   只放行"失控时仍可施放"的白名单（7744 will of the forsaken、战栗图腾等），其余技能在
        //   `UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL` 下被 `SPELL_FAILED_NOT_IN_CONTROL` 拒掉；
        //   ROOT 本身不禁止施法（生产掩码里不在 CAN_NOT_REACT_OR_LOST_CONTROL 内），更不该在机制层拦。
        //   本函数只负责"开窗"，放不放得出由引擎侧 isUseful/isPossible/Execute 决定。

        // The constrained engine executor owns candidate and ActionNode-chain validation.
        if (!ai->RunBossMechanicDecision())
            return false;

        // The bridge can execute movement/retargeting prerequisites as well as spells.
        // Reserve the tick without falsely reporting a spell cast; DidCastThisTick also
        // honors holdThisTick as the existing action-consumption gate.
        m->holdThisTick = true;
        return true;
    }

    // ==========================================================================
    // [2026-11-07 站长口径] **prio5 抢占**：`ThreatTier>=5` 的目标一出现，**下一 tick** 就转火。
    // --------------------------------------------------------------------------
    // 病根（本轮要修的就是它）：tier>=5 过去只影响两件事 ——
    //   ① `AttackAction::WaitingForTankThreat()` 里"非精英不用等坦克仇恨"；
    //   ② `EvalThreat()` 里"prio 高危不受仇恨档位限制"。
    //   但**没有任何代码把 victim 换成它**。状态机只看 `bot->GetVictim()`，而 victim 只在
    //   "当前目标死了 / 引擎周期重选"时才变 ⇒ 新召唤的 Arcatraz 21395 Protean Spawn 这类
    //   只能等前面的怪被打完才轮到，等于"优先级 5"名存实亡。
    //
    // 本函数是唯一入口，**不新造选目标逻辑**：
    //   · 发现：`CountHostilesNear()`（现成的 `possible targets` 过滤 + 实例级共享扫描）。
    //     刚召唤/刚刷出来的怪一旦进网格就能被扫到，不需要它先"进我的 AI 目标视野"；
    //   · 范围60码；未交战普通目标仍限近身15码，prio5激活引导装置按交战处理。
    //   · 骷髅始终最高集火；同档自动目标保持稳定，已抢占过的目标仍可重新接管。
    //   · 威胁口径：同档优先已交战目标，再取最近候选；
    //   · 仇恨门：**直接调 `AttackAction::WaitingForTankThreat()`**（与 AttackAction 同一份实现），
    //     所以"普通 prio5 不等坦克、精英 prio5 仍等坦克"这条口径天然一致，绕不过去；
    //   · 记账仅作诊断，防抖依靠当前最高目标保持，不以整场一次性抑制阻止恢复转火；
    //   · 换目标走 `bot->Attack()`（= 引擎/真人点"攻击"的那条路径），近战 `melee=true`、
    //     远程 `false`；并同步 `current target`/`old target` 两个 AI 值（`AttackAction::Attack()`
    //     同一份额账）—— 否则引擎下一拍会按它自己的旧值把 victim 换回去；
    //   · **不改施法锁、不改 FSM 独占语义、不写 `castThisTick`**：本函数只换 victim，
    //     这一 tick 的技能仍由后面的专精派发按原语义放（单 tick 一发不变）。
    //   · 抢占成功 ⇒ 按新目标重建快照（`BuildSnapshot`），后面的派发直接对新目标出手。
    // ==========================================================================
    static bool TryEncounterAddFocus(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot=ai->GetBot();
        m->encounterFocus.Clear();
        if (!bot->IsInCombat() || !bot->GetGroup() || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot))
            return false;
        Unit* boss = encounteradds::PolicyBoss(bot);
        if (!boss && bot->GetMapId() == 532)
        {
            auto& store = bot->GetMap()->GetObjectsStore();
            for (auto i = store.begin<Creature>(); i != store.end<Creature>(); ++i)
            {
                Creature* candidate = i->second;
                if (candidate && candidate->GetEntry() == 15688 && candidate->IsAlive() && candidate->IsInCombat()
                    && partypos::EngagedByParty(bot, candidate))
                {
                    boss = candidate;
                    break;
                }
            }
        }
        if (!boss) return false;
        static std::mutex mutex;
        static std::map<std::tuple<uint32,uint32,uint32,uint32>,ObjectGuid> focuses;
        Unit* pick=nullptr;
        uint32 priorityAdd=0;
        bool inRangeOnly=false;
        bool const aran = boss->GetMapId() == 532 && boss->GetEntry() == 16524;
        bool const melee = IsMeleeSpec(m->spec);
        size_t combatCount=0;
        auto const* combat=ai::spread::CombatRules(combatCount);
        for (size_t i=0;i<combatCount;++i)
            if (combat[i].mapId==bot->GetMapId() && combat[i].entry==boss->GetEntry()
                && combat[i].priorityAdd)
            {
                priorityAdd=combat[i].priorityAdd;
                inRangeOnly = combat[i].rangedAddsInRange && !melee;
            }
        float const attackRange = inRangeOnly ? partypos::RangedRotationRange(bot, 0.0f) : 0.0f;
        auto reachable = [&](Unit* add)
        {
            if (aran && melee)
                return bot->CanReachWithMeleeAttack(add) && bot->IsWithinLOSInMap(add,true);
            if (!inRangeOnly) return true;
            float const minimum = bot->getClass() == CLASS_HUNTER
                ? partypos::HunterMinimumShotCenterRange(bot, add) : 0.0f;
            return attackRange > 0.0f
                && bot->GetDistance(add, true, DIST_CALC_COMBAT_REACH) <= attackRange
                && bot->GetDistance(add, true, DIST_CALC_NONE) >= minimum * minimum
                && bot->IsWithinLOSInMap(add, true);
        };
        auto const key=std::make_tuple(bot->GetMapId(),bot->GetInstanceId(),bot->GetGroup()->GetId(),
            inRangeOnly ? bot->GetGUIDLow() : 0u);
        {
            std::lock_guard<std::mutex> lock(mutex);
            Unit* old=bot->GetMap()->GetUnit(focuses[key]);
            auto const oldRange=encounteradds::Inspect(old);
            if (oldRange.urgent && oldRange.anchor == boss && bot->CanAttack(old)
                && PossibleAttackTargetsValue::AllowsTarget(old, bot)
                && !PossibleAttackTargetsValue::IsImmuneToDamage(old, bot)
                && (!priorityAdd || old->GetEntry() == priorityAdd))
                pick = old;
            bool const oldReachable = pick && reachable(pick);
            // For Aran, rescore the current target alongside every valid elemental.
            if (aran || !oldReachable)
            {
                auto rank = [&](Unit* add, float distance)
                {
                    return std::make_tuple(!reachable(add), aran ? add->GetHealth() : 0u,
                        distance, add->GetObjectGuid());
                };
                auto best = pick ? rank(pick, oldRange.distance) : decltype(rank(pick, 0.0f)){};
                auto& store=bot->GetMap()->GetObjectsStore();
                for (auto i=store.begin<Creature>();i!=store.end<Creature>();++i)
                {
                    Unit* add=i->second;
                    auto const range=encounteradds::Inspect(add);
                    if (!range.urgent || range.anchor!=boss || !bot->CanAttack(add)
                        || PossibleAttackTargetsValue::IsImmuneToDamage(add,bot)
                        || (priorityAdd && add->GetEntry()!=priorityAdd)
                        || !PossibleAttackTargetsValue::AllowsTarget(add, bot)) continue;
                    auto const candidate = rank(add, range.distance);
                    if (!pick || candidate < best)
                    {
                        pick = add;
                        best = candidate;
                    }
                }
                focuses[key]=pick ? pick->GetObjectGuid() : ObjectGuid();
            }
        }
        // Return to the boss when all eligible encounter adds are gone.
        if (!pick) pick = boss;
        if (pick == boss && !aran && boss->GetEntry() != 15688)
            if (Unit* marked = encountertactics::ManualFocus(bot))
                if (!PossibleAttackTargetsValue::IsImmuneToDamage(marked, bot))
                    pick = marked;
        if (!pick->IsAlive() || !bot->CanAttack(pick)) return true;
        m->encounterFocus = pick->GetObjectGuid();
        Unit* previous=bot->GetVictim();
        if (previous!=pick)
        {
            if (AttackAction::WaitingForTankThreat(ai,bot,pick)) return true;
            // Preserve friendly support casts; only an offensive cast needs cancellation.
            bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL})
                if (Spell* cast=bot->GetCurrentSpell(type))
                    if (cast->m_spellInfo && !IsPositiveSpell(cast->m_spellInfo)) bot->InterruptSpell(type,false);
            auto const movement=bot->GetMotionMaster()->GetCurrentMovementGeneratorType();
            if (movement==CHASE_MOTION_TYPE || movement==FOLLOW_MOTION_TYPE)
            { bot->GetMotionMaster()->Clear(false); ai->StopMoving(); }
            behavoraudit::Note(bot, behavoraudit::Kind::Target, "add-focus", "encounter-add", "");
            if (!bot->Attack(pick,melee))
            {
                bot->AttackStop();
                if (!bot->Attack(pick,melee)) return true;
            }
            m->lastDecisionMs=0;
            sLog.outError("[ENCOUNTER-FOCUS] bot=%s map=%u inst=%u guid=%u entry=%u boss=%u from=%u",
                bot->GetName(),bot->GetMapId(),bot->GetInstanceId(),pick->GetGUIDLow(),pick->GetEntry(),boss->GetGUIDLow(),previous?previous->GetGUIDLow():0);
        }
        bot->SetSelectionGuid(pick->GetObjectGuid());
        ::AiSetValue<ObjectGuid>(ai->GetAiObjectContext(),"current target",pick->GetObjectGuid());
        ::AiSetValue<ObjectGuid>(ai->GetAiObjectContext(),"attack target",pick->GetObjectGuid());
        return true;
    }

    static bool TryEncounterAddAoe(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!s.target || !s.bot->IsInCombat()) return false;
        size_t ruleCount = 0;
        auto const* rules = spread::CombatRules(ruleCount);
        for (size_t i = 0; i < ruleCount; ++i)
        {
            auto const& rule = rules[i];
            if (!rule.aoeAdd || rule.mapId != s.bot->GetMapId()) continue;
            if (!ai->HasStrategy("aoe", BotState::BOT_STATE_COMBAT)) return false;

            Unit* boss = s.target;
            if (boss->GetEntry() != rule.entry)
                boss = encounteradds::Inspect(s.target).anchor;
            if (!boss || boss->GetEntry() != rule.entry || !partypos::EngagedByParty(s.bot, boss))
                return false;
            Group* group = s.bot->GetGroup();
            if (!group) return false;

            struct CleaveState
            {
                bool active = false;
                uint32 checkedAt = 0;
                uint32 lastCast = 0;
            };
            static std::mutex mutex;
            static std::map<std::tuple<uint32, uint32, ObjectGuid>, CleaveState> groups;
            auto const key = std::make_tuple(s.bot->GetInstanceId(), group->GetId(), boss->GetObjectGuid());
            std::lock_guard<std::mutex> lock(mutex);
            CleaveState& state = groups[key];
            uint32 const now = WorldTimer::getMSTime();
            if (!state.checkedAt || WorldTimer::getMSTimeDiff(state.checkedAt, now) >= 250)
            {
                state.checkedAt = now ? now : 1;
                uint32 imps = 0;
                auto& objects = boss->GetMap()->GetObjectsStore();
                for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
                {
                    Creature* imp = it->second;
                    if (imp && imp->GetEntry() == rule.aoeAdd
                        && imp->IsAlive() && imp->IsInWorld() && imp->IsInCombat()
                        && boss->IsWithinDistInMap(imp, 8.0f) && s.bot->CanAttack(imp)
                        && PossibleAttackTargetsValue::AllowsTarget(imp, s.bot))
                        ++imps;
                }
                state.active = state.active ? imps >= rule.aoeStopBelow : imps > rule.aoeStartAbove;
            }

            // Track the pack during chains, but only cleave while attacking the boss.
            if (!state.active || s.target != boss || s.casting || s.gcd
                || (state.lastCast && WorldTimer::getMSTimeDiff(state.lastCast, now) < 8000))
                return false;
            auto const ground = [&](char const* spell)
            {
                return !s.moving && TryCastAt(ai, m, s, spell,
                    boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ());
            };
            auto const tryCleave = [&]()
            {
                switch (s.bot->getClass())
                {
                    case CLASS_MAGE: return ground("blizzard");
                    case CLASS_HUNTER: return ground("volley");
                    case CLASS_WARLOCK:
                    {
                        if (!s.moving && TryCast(ai, m, s, "seed of corruption", boss)) return true;
                        return ground("rain of fire");
                    }
                    case CLASS_SHAMAN: return !s.moving && TryCast(ai, m, s, "chain lightning", boss);
                    case CLASS_ROGUE: return s.bot->CanReachWithMeleeAttack(boss) && TryCastSelf(ai, m, s, "blade flurry");
                    case CLASS_WARRIOR: return TryCast(ai, m, s, "whirlwind", boss);
                    case CLASS_PALADIN: return CastSelfCentered(ai, m, s, "consecration");
                    case CLASS_PRIEST: return CastSelfCentered(ai, m, s, "holy nova");
                    case CLASS_DRUID: return ground("hurricane");
                    default: return false;
                }
            };
            bool const cast = tryCleave();
            if (cast) state.lastCast = now ? now : 1;
            return cast;
        }
        return false;
    }


    static bool TryPriorityPreempt(PlayerbotAI* ai, BotMem* m, Snapshot& s)
    {
        if (!ai || !m)
            return false;

        Player* bot = ai->GetBot();
        if (!bot || !bot->IsInWorld() || !bot->IsAlive())
            return false;

        // 只在 mode=5（Fsm）生效：Legacy / Value / Table 一个字节都不改。
        if (m->mode != int(DecisionMode::Fsm))
            return false;

        // 只对**真实副本/团本战斗**开：假人仿真场景（SimScenario 登记 ⇒ SkipEngine）不是副本战斗。
        if (!bot->GetMap() || (!bot->GetMap()->IsDungeon() && !bot->GetMap()->IsRaid()))
            return false;
        if (SkipEngine(bot->GetGUIDLow()))
            return false;

        // 非战斗（脱战/只是准备/拉怪窗口）：不抢。顺手把上一场的记账清掉。
        if (!bot->IsInCombat())
        {
            m->priorityPreempted.clear();
            return false;
        }

        // 发现半径 / 近身豁免：常量，**不新增配置键**（与 pack30、nearby_range 默认值同量级）。
        float const kScanRange = 60.0f;
        float const kNearRange = 15.0f;

        Unit* victim = bot->GetVictim();
        if (victim && !victim->IsAlive())
            victim = nullptr;

        std::vector<Unit*> cands;
        CountHostilesNear(ai, bot, kScanRange, &cands);

        Unit* pick = nullptr;
        int pickTier = 0;
        float pickDist = 0.0f;
        bool pickEngaged = false;

        for (Unit* u : cands)
        {
            if (!u || u == victim || !u->IsInWorld() || !u->IsAlive())
                continue;
            if (!sServerFacade.IsHostileTo(bot, u))
                continue;

            ObjectGuid const guid = u->GetObjectGuid();

            float const dist = bot->GetDistance(u);
            if (dist > kScanRange)
                continue;

            bool const mandatory = PossibleAttackTargetsValue::ThreatTier(u, bot) > 0;
            bool const engaged = IsEngagedHostile(u)
                || (mandatory && u->IsNonMeleeSpellCasted(false, false, true))
                || PossibleAttackTargetsValue::IsEngagedFocusSummon(u, bot);
            auto const addRange=encounteradds::Inspect(u);
            bool const encounterUrgent=addRange.urgent && partypos::EngagedByParty(bot,addRange.anchor);
            if (!engaged && dist > kNearRange && !encounterUrgent)
                continue;
            if (!bot->CanAttack(u)) continue;

            int const tier = PossibleAttackTargetsValue::ThreatTier(u, bot);
            bool const skull = PossibleAttackTargetsValue::IsSkullMarked(u, bot);
            bool const currentSkull = victim && PossibleAttackTargetsValue::IsSkullMarked(victim, bot);
            int const currentTier = victim ? PossibleAttackTargetsValue::ThreatTier(victim, bot) : -1;
            if (tier < 0 || (tier == 0 && !skull) || tier < currentTier
                || (tier == currentTier && (!skull || currentSkull)))
                continue;

            // 仇恨门：与 AttackAction 完全同一份实现（高优先级目标仍需通过仇恨门）。
            if (AttackAction::WaitingForTankThreat(ai, bot, u))
                continue;

            // 排序：先"已经在打人/被我们打"的（即时威胁），同档取最近的。
            bool const pickSkull = pick && PossibleAttackTargetsValue::IsSkullMarked(pick, bot);
            bool const better = !pick || tier > pickTier
                || (tier == pickTier && (skull != pickSkull ? skull
                    : engaged != pickEngaged ? engaged : dist < pickDist));
            if (better)
            {
                pick = u;
                pickTier = tier;
                pickDist = dist;
                pickEngaged = engaged;
            }
        }

        // [2026-11-08 站长口径] **队伍级集火**：优先跟随坦克发布的集火目标。
        //   注意：这里**不做任何仇恨豁免** —— 集火只决定"打谁"，能不能打仍由仇恨门判定。
        {
            uint32 const nowFocus = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            Unit* const focus = GetGroupFocus(bot->GetMap(), nowFocus, 3000);
            if (!pick && focus && focus->IsAlive() && focus->IsInWorld() && bot->CanAttack(focus)
                && focus != bot->GetVictim()
                && PossibleAttackTargetsValue::ThreatTier(focus, bot) > 0
                && (!victim || PossibleAttackTargetsValue::ThreatTier(focus, bot) > PossibleAttackTargetsValue::ThreatTier(victim, bot))
                && bot->GetDistance(focus) <= kScanRange
                && !AttackAction::WaitingForTankThreat(ai, bot, focus))
            {
                pick = focus;
                pickTier = PossibleAttackTargetsValue::ThreatTier(focus, bot);
                pickDist = bot->GetDistance(focus);
                pickEngaged = IsEngagedHostile(focus);
            }
        }

        if (!pick)
        {
            if (victim && PossibleAttackTargetsValue::ThreatTier(victim, bot) > 0)
                ::AiSetValue<ObjectGuid>(ai->GetAiObjectContext(), "current target", victim->GetObjectGuid());
            return false;
        }

        bot->InterruptNonMeleeSpells(false);
        bot->clearUnitState(UNIT_STAT_FOLLOW | UNIT_STAT_CHASE);
        ai->StopMoving();
        m->lastDecisionMs = 0;

        // 骑乘状态 `Unit::Attack()` 直接返回 false（与 EngageScenarioTarget 同一处置）。
        if (bot->IsMounted())
            bot->Unmount();

        bool const melee = IsMeleeSpec(m->spec);
        behavoraudit::Note(bot, behavoraudit::Kind::Target, "prio", "priority-preempt", "");
        bool ok = bot->Attack(pick, melee);
        if (!ok || bot->GetVictim() != pick)
        {
            // `Unit::Attack()` 在本核心里有个不对称：bot 还挂在旧目标的 `m_attackers` 里、
            // 但自己的 `m_attacking` 已经空了 ⇒ `_addAttacker()` 返回 false、Attack 直接失败。
            // 先 AttackStop 把自己从旧目标摘掉再咬一次 —— **不** CombatStop：
            // 那会清仇恨/脱战，等于把 boss 战重置。
            bot->AttackStop();
            ok = bot->Attack(pick, melee);
        }
        if (!ok || bot->GetVictim() != pick)
        {
            // 失败不记账（下一 tick 还会再试：可能只是这一拍被 evade/免疫拦住）。
            uint32 const nowSafe = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            if (!m->prio5FailLogAt || WorldTimer::getMSTimeDiff(m->prio5FailLogAt, nowSafe) >= 10000)
            {
                m->prio5FailLogAt = nowSafe;
                sLog.outError("[PRIO5-PREEMPT] %s 转火失败：目标 %s(entry %u) tier=%d dist=%.1f engaged=%d "
                              "victim=%s mounted=%d",
                    bot->GetName(), pick->GetName(), pick->GetEntry(), pickTier, pickDist,
                    pickEngaged ? 1 : 0, bot->GetVictim() ? bot->GetVictim()->GetName() : "-",
                    bot->IsMounted() ? 1 : 0);
            }
            return false;
        }

        // 照现有语义记账：AI 值跟着走（AttackAction::Attack() 里同一组赋值），
        // 否则引擎下一拍会按它自己的旧 `current target` 把 victim 换回去。
        if (victim)
            ::AiSetValue<ObjectGuid>(ai->GetAiObjectContext(), "old target", victim->GetObjectGuid());
        bot->SetSelectionGuid(pick->GetObjectGuid());
        ::AiSetValue<ObjectGuid>(ai->GetAiObjectContext(), "current target", pick->GetObjectGuid());

        m->priorityPreempted.insert(pick->GetObjectGuid());
        ++m->prio5Preempts;

        // 每个目标一条（抢占本身是离散事件，数量 = 本轮副本里 tier>=5 的怪数；不按 tick 刷）。
        sLog.outError("[PRIO5-PREEMPT] %s 转火 %s(entry %u) tier=%d dist=%.1f engaged=%d from=%s preempts=%u",
            bot->GetName(), pick->GetName(), pick->GetEntry(), pickTier, pickDist,
            pickEngaged ? 1 : 0, victim ? victim->GetName() : "-", m->prio5Preempts);

        // 同一 tick 立刻按新目标重建快照：后面的专精派发照原语义出手（不改 castThisTick）。
        BuildSnapshot(ai, m, s);
        CommandPetAttack(s);
        return true;
    }

    // ==========================================================================
    // [2026-11-08] 治疗派发从"三道门 + 全局 casting/GCD + 脱战 prep"之后**上移**。
    //   原顺序：全局门 → 准备窗口/脱战 prep → 治疗派发 ⇒ 治疗在开怪前/读条中根本
    //   轮不到；而 opening 预读的取消又必须在 `s.casting` 早退之前跑。
    //   现在：治疗有活（战斗 / opening / 脱战病人）就先跑 HealCore；没有活的治疗
    //   才落回原来的 prep/门。
    // ==========================================================================
    static bool HealAnyPatientHurt(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        (void)ai;
        if (!bot || !bot->IsInWorld() || !bot->GetMap())
            return false;
        float const range = float(TP(m, "heal_range", 35.0));
        float const threshold = float(TP(m, "heal_target", 80.0));
        auto hurt = [&](Unit* p) -> bool
        {
            if (!p || !p->IsAlive() || !p->IsInWorld() || p->GetMap() != bot->GetMap())
                return false;
            float const maxHp = float(p->GetMaxHealth() ? p->GetMaxHealth() : 1);
            if (100.0f * float(p->GetHealth()) / maxHp >= threshold)
                return false;
            if (p == bot)
                return true;
            return bot->IsWithinDistInMap(p, range) && bot->IsWithinLOSInMap(p, true);
        };
        if (hurt(bot))
            return true;
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (hurt(ref->getSource()))
                    return true;
        }
        for (ObjectGuid guid : ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest npcs")->Get())
        {
            Unit* escort = ai->GetUnit(guid);
            if (ai::IsPartyEscort(bot, escort) && hurt(escort)
                && escort->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_HEALING_PCT) > -100)
                return true;
        }
        return false;
    }

    static bool HealNeedsDispatch(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        if (!ai || !m || !bot)
            return false;
        if (m->healPending.active)
            return true;
        if (bot->IsInCombat() || bot->GetVictim())
            return true;
        if (PartyInCombat(bot, false))
            return true;
        if (HealOpeningActive(ai, m, bot))
            return true;
        return HealAnyPatientHurt(ai, m, bot);
    }

    // 返回 true = 本 tick 由 HealCore 接管（包括 Decline：治疗者也要占住施法闸）。
    static bool CorrectHealerWorkingPosition(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Combat);
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
        if (!bot->GetGroup() || !ai->CanMove() || bot->HasAura(29768)
            || partypos::MechanicOwnsPosition(bot)
            || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
        uint32 const now = WorldTimer::getMSTime();
        if (!bot->IsInCombat() && !CombatPrepActive(bot, m, now ? now : 1)
            && !PartyInCombat(bot, false)) return false;
        Player* tank = nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member != bot && member->IsAlive() && member->IsInWorld()
                && member->IsInMap(bot) && PlayerbotAI::IsTank(member))
            { tank = member; break; }
        }
        if (!tank) return false;
        float const range = partypos::UsableCombatRange(bot, tank, partypos::ROLE_HEALER);
        float const dx = bot->GetPositionX() - tank->GetPositionX();
        float const dy = bot->GetPositionY() - tank->GetPositionY();
        float const dz = bot->GetPositionZ() - tank->GetPositionZ();
        if (dx * dx + dy * dy + dz * dz <= range * range
            && !partypos::MeleeFrontUnsafe(bot, tank->GetVictim(), bot->GetPositionX(), bot->GetPositionY())
            && bot->IsWithinLOSInMap(tank, true)) return false;
        if (m->hunterRangeMoveAt && WorldTimer::getMSTimeDiff(m->hunterRangeMoveAt, now) < 750)
            return bot->IsMoving();
        m->hunterRangeMoveAt = now ? now : 1;
        float x, y, z;
        if (!partypos::FindNearestCombatPosition(bot, tank, 0.0f, range, x, y, z, false, true)) return false;
        float const mx = x-bot->GetPositionX(), my = y-bot->GetPositionY(), mz = z-bot->GetPositionZ();
        if (mx*mx + my*my + mz*mz <= 0.0001f) return false;
        float const tx = x - tank->GetPositionX(), ty = y - tank->GetPositionY(), tz = z - tank->GetPositionZ();
        if (tx * tx + ty * ty + tz * tz > range * range) return false;

        if (!ai::pullback::MoveAllowed(bot, x, y, z)) return false;
        bot->GetMotionMaster()->MovePoint(0, x, y, z, FORCED_MOVEMENT_RUN);
        return true;
    }

    static bool DispatchHealFsm(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        if (!ai || !m || !bot)
            return false;
        bool derived = false;
        DecisionMode const healMode = ResolveMode(m, derived);
        if (healMode != DecisionMode::Fsm)
            return false;

        // Opening 预读的取消/结算要每 tick 服务；其余治疗沿用 100ms 决策节流。
        bool const openingCast = m->healPending.active && m->healPending.opening;
        uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        if (!openingCast)
        {
            uint32 const throttleMs = uint32(TP(m, "decision_throttle_ms", 100.0));
            if (throttleMs && m->lastDecisionMs
                && WorldTimer::getMSTimeDiff(m->lastDecisionMs, now) < throttleMs)
                return false;
            m->lastDecisionMs = now;
        }

        m->mode = int(healMode);
        if (!m->modeLogged)
        {
            m->modeLogged = true;
            HealCfg const* healCfgHit = HealCfgFor(bot->getClass(), m->spec);
            sLog.outError("[DPSFSM-MODE] %s spec=%s mode=%d(%s) heal=1 cfg=%s",
                bot->GetName(), SpecName(m->spec), int(healMode), DecisionModeName(healMode),
                healCfgHit ? healCfgHit->tag : "-");
        }
        if (!bot->IsStandState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);
        ++m->tickCount;
        Snapshot hs;
        BuildSnapshot(ai, m, hs);
        ai::dpsfsm::TickResult const hr = TickHealFsm(ai, m, hs);
        ManaLogTick(m, bot);
        switch (hr)
        {
            case ai::dpsfsm::TickResult::Acted:
                return true;
            case ai::dpsfsm::TickResult::Hold:
                m->holdThisTick = true;
                return true;
            case ai::dpsfsm::TickResult::Decline:
            default:
                // 治疗者的 Decline 也报"本 tick 由我接管"（理由见旧派发处注释）：
                //   副本里 SkipEngine() 恒假，这里只影响施法权归属，走位/追击仍归引擎。
                return true;
        }
    }

    static bool TickSurvivalInstants(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        if (bot->getClass() != CLASS_SHAMAN || !bot->IsInCombat() || healingpause::Active(ai)) return false;
        // The outer survival hook is still an FSM decision. Keep its instant
        // protection on the same native cast/budget path without releasing movement.
        bool const previous = m->insideFsm;
        m->insideFsm = true;
        struct Restore { BotMem* mem; bool previous; ~Restore() { mem->insideFsm = previous; } } restore{m, previous};
        Snapshot support;
        support.bot = bot;
        support.target = bot->GetVictim();
        uint32 const now = WorldTimer::getMSTime();
        if (ShTickEncounterPoison(ai, m, support, now ? now : 1)) return true;
        return ShTickGroundingProtection(ai, m, support, now ? now : 1);
    }

    static bool TrackedConePathSafe(Player* bot, Unit* boss, Movement::PointsArray const& path, encounterstrategy::Rule const& rule)
    {
        if (path.size() < 2) return false;
        G3D::Vector3 current(bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ());
        size_t next = 1;
        float nearest = std::numeric_limits<float>::max();
        for (size_t i = 1; i < path.size(); ++i)
        {
            G3D::Vector3 const delta = path[i]-path[i-1];
            float const length = delta.squaredLength();
            float const t = length > 0 ? std::max(0.0f,std::min(1.0f,(current-path[i-1]).dot(delta)/length)) : 0.0f;
            float const distance = (current-(path[i-1]+delta*t)).squaredLength();
            if (distance < nearest) { nearest = distance; next = i; }
        }
        Spell* channel = partypos::TrackedConeChannel(boss, rule);
        bool const selected = channel && channel->m_targets.getUnitTarget() == bot;
        float const bx = boss->GetPositionX(), by = boss->GetPositionY();
        float const bearing = atan2f(current.y-by,current.x-bx);
        bool reachedSafe = !partypos::TrackedConeUnsafe(bot,boss,current.x,current.y,current.z,rule);
        for (size_t i = next; i < path.size(); ++i)
        {
            G3D::Vector3 const end = path[i];
            if (selected && !quagmirran::RadialSegment(current.x-bx,current.y-by,end.x-bx,end.y-by,bearing,rule.radialDegrees * float(M_PI) / 180.0f)) return false;
            uint32 const samples = std::max(1u,uint32(ceilf((end-current).length()/0.5f)));
            for (uint32 sample = 1; sample <= samples; ++sample)
            {
                G3D::Vector3 const point = current+(end-current)*(float(sample)/float(samples));
                bool const unsafe = partypos::TrackedConeUnsafe(bot,boss,point.x,point.y,point.z,rule);
                if (reachedSafe && unsafe) return false;
                reachedSafe = reachedSafe || !unsafe;
            }
            current = end;
        }
        auto const idle = partypos::ScanHostiles(bot,80.0f);
        return reachedSafe && castavoid::RemainingPathSafe(bot,path,nullptr,&idle);
    }

    // [2026-11-17] 新模式（锥容量 / 点名临时跑位）的执行器：局部持位 + spline 所有权。
    //
    // 背景（DESIGN.md §7 最高风险）：临时安全点到达后，日常追击/射程修正把它夺走，
    //   随后 tracked_cone 的无条件 cancel（StopMoving + Clear，不验所有权）又抢回来，
    //   于是一个 channel 里反复 cancel/重建。这里把"停"和"换"拆开：
    //     · 只有记录的 spline == 当前 spline 才允许 StopMoving/Clear；
    //     · 别人的 spline 只清自己的记录，绝不越权停止；
    //     · 替换路线先算完再原子替换，算不出来就保留现有逃跑路线；
    //     · 主动接管（preempt）只在"逃命"阶段显式记录，不靠 cancel 暗中接管。
    static bool TickTrackedConePositionOwned(PlayerbotAI* ai, Player* bot, Unit* boss,
        encounterstrategy::Rule const& rule, uint64 generation)
    {
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::TrackedCone);
        using Owned = BotTrackedMovement;
        Owned& state = ai->TrackedMovement();
        uint32 const splineNow = bot->movespline ? bot->movespline->GetId() : 0;
        bool const moving = bot->movespline && !bot->movespline->Finalized();
        bool const ownsNow = state.spline && state.spline == splineNow && moving
            && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::TrackedCone);
        auto release = [&](char const* reason) -> bool
        {
            if (ownsNow)
            {
                behavoraudit::Note(bot, behavoraudit::Kind::Move, "tracked-cone", reason, "release-owned");
                partypos::TcCounterAdd(bot, partypos::TC_CTR_CANCEL);
                ai->StopMoving();
                bot->GetMotionMaster()->Clear(false);
                sLog.outError("[TRACKED-CONE] event=motion cancel bot=%s guid=%u reason=%s owned=1 spline=%u",
                    bot->GetName(), bot->GetGUIDLow(), reason, splineNow);
            }
            else if (state.spline)
            {
                // spline 已被别的 owner 接管：只清自己的记录，不再 StopMoving
                behavoraudit::Note(bot, behavoraudit::Kind::Move, "tracked-cone", "release-foreign", reason);
                sLog.outError("[TRACKED-CONE] event=motion cancel bot=%s guid=%u reason=%s owned=0 "
                    "recorded=%u current=%u", bot->GetName(), bot->GetGUIDLow(), reason,
                    state.spline, splineNow);
            }
            state.spline = 0;
            state.hasPath = false;
            state.path.clear();
            return false;
        };
        auto decision = [&](char const* name, char const* detail = "")
        {
            uint32 hash = 1469598103u;
            for (char const* c = name; *c; ++c) hash = (hash ^ uint32(uint8(*c))) * 16777619u;
            uint32 const now = WorldTimer::getMSTime();
            // 决策变化立即报；同样的决策按 bot 每秒汇总一次（DESIGN §6.1）。
            bool const changed = hash != state.lastDecision;
            if (!changed && state.lastDecisionLog
                && WorldTimer::getMSTimeDiff(state.lastDecisionLog, now) < 1000) return;
            state.lastDecision = hash;
            state.lastDecisionLog = now ? now : 1;
            sLog.outError("[TRACKED-CONE] event=decision decision=%s bot=%s guid=%u detail=%s "
                "pos=%.2f,%.2f,%.2f spline=%u", name, bot->GetName(), bot->GetGUIDLow(), detail,
                bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), splineNow);
        };
        if (!boss)
        {
            // 绑定关闭/目标消失：只释放自己的 spline，清掉本 bot 的临时槽记录
            if (state.spline) release("binding-closed");
            state = Owned();
            partypos::TcReleaseBot(bot);
            return false;
        }
        Spell* channel = partypos::TrackedConeChannel(boss, rule);
        partypos::TcReconcile(bot, boss, rule, channel, generation);
        partypos::ComputeTrackedCone(bot, boss, rule, generation);
        partypos::TcCounterAdd(bot, partypos::TC_CTR_EVALUATED);
        partypos::TcGroup group;
        partypos::TcBot snapshot = partypos::TcBotState(bot, &group);
        bool const react = rule.coneReactOnTarget;
        partypos::Slot slot;
        char const* slotReason = "ok";
        if (!partypos::SlotFor(bot, slot, &slotReason))
        {
            partypos::TcNoteSlotMissing(bot, true);
            // DESIGN §6.1：分配缺失 / lookup 拒绝 / 不可移动必须分开计数，不能都算容量不足。
            if (!std::strcmp(slotReason, "generation") || !std::strcmp(slotReason, "map")
                || !std::strcmp(slotReason, "stale") || !std::strcmp(slotReason, "no_plan"))
                partypos::TcCounterAdd(bot, partypos::TC_CTR_LOOKUP_DENIED);
            else if (!std::strcmp(slotReason, "missing"))
                partypos::TcCounterAdd(bot, partypos::TC_CTR_NO_SLOT);
            else
                partypos::TcCounterAdd(bot, partypos::TC_CTR_BLOCKED);
            decision("no_slot", slotReason);
            // 逃命阶段：分配短暂缺失（lookup 拒绝/计划未发布）时，只要自己的在途路线
            // 仍安全就继续跑 —— 不要因为"这一 tick 没拿到槽"把已经跑了一半的逃生路线停掉。
            if (react && ownsNow && TrackedConePathSafe(bot, boss, state.path, rule))
                return true;
            return release("no-slot");
        }
        partypos::TcNoteSlotMissing(bot, false);
        float const dx = slot.x - bot->GetPositionX();
        float const dy = slot.y - bot->GetPositionY();
        float const dz = slot.z - bot->GetPositionZ();
        bool const atSlot = dx*dx + dy*dy + dz*dz <= 0.0625f;
        bool const slotSafe = !partypos::TrackedConeUnsafe(bot, boss, slot.x, slot.y, slot.z, rule);
        // 在途路线将穿锥：不能只看"当前位置安全"（DESIGN §5.1/§5.2）。先停自己的路线，
        // 再由下一版计划按当前位置给出跨锥侧向外的临时点。
        if (react && ownsNow && state.hasPath && !TrackedConePathSafe(bot, boss, state.path, rule))
        {
            decision("path_will_cross");
            release("path-will-cross");
        }
        // At a safe slot, explicitly hold through admission. Higher-priority
        // escape motion is preserved; obsolete lower-priority motion cannot leave it.
        if (atSlot && slotSafe)
        {
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::TrackedCone);
            if (react && snapshot.phase != partypos::TC_SAFE_HOLD)
                partypos::TcBotStateSet(bot, partypos::TC_SAFE_HOLD, true, slot.x, slot.y, slot.z, true);
            if (state.hasPath) release("arrived");
            decision(snapshot.alreadySafe ? "already_safe" : "safe_hold");
            return false;   // 治疗/输出照常继续
        }
        if (!slotSafe)
        {
            // 槽位本身变危险（boss 移动/转向）：自己的在途路线仍安全就继续跑完，
            // 否则释放，等下一次分配（DESIGN §5.3 "每 tick 仍可验证已有路线"）。
            if (react && ownsNow && TrackedConePathSafe(bot, boss, state.path, rule))
                return true;
            return release("slot-unsafe");
        }
        // 在途且终点一致、剩余路线仍安全 ⇒ 继续，不重建
        if (moving && state.hasPath && state.spline == splineNow)
        {
            G3D::Vector3 const end = bot->movespline->FinalDestination();
            float const ex = end.x - slot.x, ey = end.y - slot.y, ez = end.z - slot.z;
            if (ex*ex + ey*ey + ez*ez <= 0.0625f && TrackedConePathSafe(bot, boss, state.path, rule))
            {
                decision("continue");
                return true;
            }
        }
        // 先算新路线，成功才替换 —— 失败时保留现有逃跑路线（DESIGN §5.4）
        PathFinder pf(bot);
        if (!pf.calculate(slot.x, slot.y, slot.z) || (pf.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)))
        {
            partypos::TcCounterAdd(bot, partypos::TC_CTR_PATH_FAIL);
            decision("path_reject", "pathfind");
            return state.hasPath && moving && state.spline == splineNow;
        }
        Movement::PointsArray path = pf.getPath();
        if (path.size() < 2 || (path.back() - G3D::Vector3(slot.x, slot.y, slot.z)).squaredLength() > 0.25f
            || !TrackedConePathSafe(bot, boss, path, rule))
        {
            partypos::TcCounterAdd(bot, partypos::TC_CTR_PATH_FAIL);
            decision("path_reject", "unsafe");
            return state.hasPath && moving && state.spline == splineNow;
        }
        if (!bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::TrackedCone)) return false;
        bool const foreign = moving && state.spline != splineNow;
        if (foreign)
        {
            // 逃命（引导中）才允许主动接管；其它情形只等自己的 spline 结束
            if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
            behavoraudit::Note(bot, behavoraudit::Kind::Move, "tracked-cone", "preempt-escape", "evade");
            partypos::TcCounterAdd(bot, partypos::TC_CTR_PREEMPT);
            sLog.outError("[TRACKED-CONE] event=motion preempt bot=%s guid=%u recorded=%u current=%u "
                "to=%.2f,%.2f,%.2f", bot->GetName(), bot->GetGUIDLow(), state.spline, splineNow,
                slot.x, slot.y, slot.z);
        }
        behavoraudit::Note(bot, behavoraudit::Kind::Move, "tracked-cone", "cone-slot", "");
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
        bot->InterruptNonMeleeSpells(false);
        bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
        if (!bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::TrackedCone)) return false;
        state.path = path;
        state.spline = bot->movespline->GetId();
        state.hasPath = true;
        state.issuedAt = WorldTimer::getMSTime();
        if (channel)
        {
            partypos::TcCounterAdd(bot, partypos::TC_CTR_EVADE_ISSUED);
            if (react)
                partypos::TcBotStateSet(bot, snapshot.phase == partypos::TC_SELECTED_HOLD
                    ? partypos::TC_SELECTED_HOLD : partypos::TC_EVADE, true, slot.x, slot.y, slot.z,
                    snapshot.alreadySafe);
        }
        // 关联键齐全：mode/cap/epoch/revision/plan_version 都能对回 plan 行
        // 同一终点 0.5 码内且 1 秒内的重复发令只打一次（生命周期事件本身不采样，
        // 但"plan_ms 重算导致终点微动"不应把同一件事刷成每秒 7 条）。
        {
            float const mx = slot.x - state.issuedX, my = slot.y - state.issuedY, mz = slot.z - state.issuedZ;
            bool const sameEndpoint = mx*mx + my*my + mz*mz <= 0.25f;
            uint32 const now = WorldTimer::getMSTime();
            bool const logNow = !sameEndpoint || !state.lastIssuedLog
                || WorldTimer::getMSTimeDiff(state.lastIssuedLog, now) >= 1000;
            state.issuedX = slot.x; state.issuedY = slot.y; state.issuedZ = slot.z;
            if (logNow)
            {
                state.lastIssuedLog = now ? now : 1;
                sLog.outError("[TRACKED-CONE] event=motion issued bot=%s guid=%u react=%u cap=%u "
                    "channel_epoch=%u target_revision=%u plan_version=%u from=%.2f,%.2f,%.2f to=%.2f,%.2f,%.2f "
                    "spline=%u latency_ms=%u", bot->GetName(), bot->GetGUIDLow(), uint32(react), group.capacity,
                    group.channelEpoch, group.targetRevision, group.planVersion,
                    bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), slot.x, slot.y, slot.z,
                    state.spline, snapshot.latencyMs);
            }
        }
        return true;
    }

    static bool TickTrackedConePosition(PlayerbotAI* ai, Player* bot, Unit* boss, encounterstrategy::Rule const& rule, uint64 generation)
    {
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::TrackedCone);
        // Both rule branches use bot-local path state and the same movement arbiter.
        if (rule.coneReactOnTarget || rule.coneMaxTargets)
            return TickTrackedConePositionOwned(ai, bot, boss, rule, generation);

        using PathState = BotTrackedMovement;
        PathState& state = ai->TrackedMovement(true);
        auto cancel = [&]() -> bool
        {
            if (state.spline && state.spline == bot->movespline->GetId()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::TrackedCone))
            {
                ai->StopMoving();
                bot->GetMotionMaster()->Clear(false);
            }
            state = PathState();
            return false;
        };
        if (!boss)
        {
            // A removed/disabled binding releases only this executor's spline.
            if (state.spline && state.spline == bot->movespline->GetId()) cancel();
            state = PathState();
            return false;
        }
        partypos::ComputeTrackedCone(bot, boss, rule, generation);
        partypos::Slot slot;
        if (!partypos::SlotFor(bot, slot)) return cancel();
        float const dx = slot.x - bot->GetPositionX(), dy = slot.y - bot->GetPositionY(), dz = slot.z - bot->GetPositionZ();
        if (dx*dx+dy*dy+dz*dz <= 0.0625f
            && !partypos::TrackedConeUnsafe(bot,boss,bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),rule))
        {
            cancel();
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::TrackedCone);
            return false; // Hold position while healing/DPS continues.
        }
        if (partypos::TrackedConeUnsafe(bot, boss, slot.x, slot.y, slot.z, rule)) return cancel();
        if (!bot->movespline->Finalized())
        {
            G3D::Vector3 const end = bot->movespline->FinalDestination();
            float const ex = end.x-slot.x, ey = end.y-slot.y, ez = end.z-slot.z;
            if (ex*ex+ey*ey+ez*ez <= 0.0625f && state.spline == bot->movespline->GetId()
                && TrackedConePathSafe(bot,boss,state.path,rule)) return true;
            cancel();
        }
        PathFinder pf(bot);
        if (!pf.calculate(slot.x, slot.y, slot.z) || (pf.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE))) return cancel();
        Movement::PointsArray path = pf.getPath();
        if (path.size() < 2 || (path.back()-G3D::Vector3(slot.x,slot.y,slot.z)).squaredLength() > 0.25f
            || !TrackedConePathSafe(bot,boss,path,rule)) return cancel();
        behavoraudit::Note(bot, behavoraudit::Kind::Move, "tracked-cone", "cone-slot", "");
        if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
        bot->InterruptNonMeleeSpells(false);
        bot->GetMotionMaster()->MovePath(path, FORCED_MOVEMENT_RUN, false, false);
        if (!bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::TrackedCone)) return false;
        state.path = path; state.spline = bot->movespline->GetId();
        sLog.outError("[TRACKED-CONE] bot=%s map=%u inst=%u channel=%u selected=%u from=%.2f,%.2f,%.2f to=%.2f,%.2f,%.2f radius=%.2f reach=%.2f",
            bot->GetName(),bot->GetMapId(),bot->GetInstanceId(),uint32(partypos::TrackedConeChannel(boss, rule)!=nullptr),
            uint32(partypos::TrackedConeChannel(boss, rule) && partypos::TrackedConeChannel(boss, rule)->m_targets.getUnitTarget()==bot),
            bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),slot.x,slot.y,slot.z,
            partypos::TrackedConeRadius(boss, rule),bot->GetCombatReach());
        return true;
    }

    // The named player leaves the party. Unnamed members are constraints only.
    static bool TickAuraSeparation(PlayerbotAI* ai, Player* bot)
    {
        MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::AuraSeparation);
        struct Escape { uint32 spline = 0, aura = 0, lastLog = 0; Movement::PointsArray path; };
        static std::mutex escapeMutex;
        static std::map<uint32, std::shared_ptr<Escape>> escapes;
        std::shared_ptr<Escape> shared;
        {
            std::lock_guard<std::mutex> lock(escapeMutex);
            auto& entry = escapes[bot->GetGUIDLow()];
            if (!entry) entry = std::make_shared<Escape>();
            shared = entry;
        }
        // Map updates are serial for this bot, but successive updates may run on
        // different workers. Lock only lookup/creation, never pathfinding/movement.
        Escape& state = *shared;
        auto stopOwn = [&]()
        {
            if (state.spline && state.spline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::AuraSeparation))
            {
                ai->StopMoving();
                bot->GetMotionMaster()->Clear(false);
            }
            state.spline = 0; state.path.clear();
        };
        aurahazard::Rule rule;
        if (!aurahazard::Active(bot, &rule))
        {
            stopOwn();
            std::lock_guard<std::mutex> lock(escapeMutex);
            auto const it = escapes.find(bot->GetGUIDLow());
            if (it != escapes.end() && it->second == shared) escapes.erase(it);
            return false;
        }
        if (!bot->GetMotionMaster()->CanChangeMovement()
            || bot->IsFalling() || ai->IsJumping() || bot->hasUnitState(UNIT_STAT_PROPELLED)) return false;
        if (state.aura && state.aura != rule.aura) stopOwn();
        state.aura = rule.aura;
        // A normal chase must not continue after the player becomes the bomb.
        auto const motion = bot->GetMotionMaster()->GetCurrentMovementGeneratorType();
        if (motion == CHASE_MOTION_TYPE || motion == FOLLOW_MOTION_TYPE)
        {
            ai->StopMoving(); bot->GetMotionMaster()->Clear(false);
        }
        std::vector<Player*> peers;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* peer = ref->getSource();
            if (peer && peer != bot && peer->IsAlive() && peer->IsInWorld() && peer->IsInMap(bot)) peers.push_back(peer);
        }
        // [统一危险模型 2026-11-20] 点名光环 = kind.PlayerAura：每个队友是一个"危险圆"，
        //   半径 = rule.radius + 队友 combat reach + rule.margin，3D 距离 —— 逐条等价于原实现。
        auto separated = [&](float x, float y, float z)
        {
            return hazard::AuraSeparationSafe(bot, rule.aura, rule.radius, rule.margin, x, y, z);
        };
        std::vector<castavoid::Threat> casts;
        auto const castRules = castavoid::Rules(bot->GetMapId());
        std::set<ObjectGuid> seen;
        auto addCaster = [&](Unit* enemy)
        {
            if (!enemy || !enemy->IsAlive() || !enemy->IsInMap(bot) || !enemy->IsInCombat()
                || !seen.insert(enemy->GetObjectGuid()).second) return;
            Spell* spell = enemy->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!spell) spell = enemy->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            if (!spell) return;
            for (auto const& r : castRules)
                if (r.spell == spell->m_spellInfo->Id) casts.push_back({enemy,r});
        };
        addCaster(bot->GetVictim());
        for (Unit* enemy : bot->getAttackers()) addCaster(enemy);
        for (Player* peer : peers)
        {
            addCaster(peer->GetVictim());
            for (Unit* enemy : peer->getAttackers()) addCaster(enemy);
        }
        auto const idle = partypos::ScanHostiles(bot,80.0f);
        auto safeEnd = [&](float x, float y, float z)
        {
            return separated(x,y,z) && castavoid::SafeAt(bot,casts,x,y,z)
                && partypos::SafeFromHazards(bot,x,y)
                && partypos::SafeFromIdleHostiles(bot,x,y,idle);
        };
        float const cx=bot->GetPositionX(), cy=bot->GetPositionY(), cz=bot->GetPositionZ();
        if (safeEnd(cx,cy,cz))
        {
            stopOwn();
            bot->GetMotionMaster()->HoldBotPosition(MovementOwner::AuraSeparation);
            return false; // Safely isolated: keep ordinary healing/DPS available.
        }
        auto pathSafe = [&](Movement::PointsArray const& path)
        {
            if (path.size()<2 || !castavoid::RemainingPathSafe(bot,path,nullptr,&idle)) return false;
            auto const& end=path.back();
            if (!safeEnd(end.x,end.y,end.z)) return false;
            // Leaving an active source-area cast may start unsafe; do not re-enter
            // after reaching safety. Party proximity itself is a delayed explosion,
            // so crossing closer before it detonates is not continuous damage.
            G3D::Vector3 from(cx,cy,cz);
            bool outside=castavoid::SafeAt(bot,casts,cx,cy,cz);
            size_t next=1;
            float nearest=std::numeric_limits<float>::max();
            for (size_t i=1;i<path.size();++i)
            {
                G3D::Vector3 const delta=path[i]-path[i-1];
                float const length=delta.squaredLength();
                float const t=length>0 ? std::max(0.0f,std::min(1.0f,(from-path[i-1]).dot(delta)/length)) : 0;
                float const distance=(from-(path[i-1]+delta*t)).squaredLength();
                if (distance<nearest) { nearest=distance; next=i; }
            }
            for (size_t i=next;i<path.size();++i)
            {
                auto const& to=path[i];
                uint32 const samples=std::max(1u,uint32(ceilf((to-from).length()/0.5f)));
                for (uint32 n=1;n<=samples;++n)
                {
                    G3D::Vector3 const p=from+(to-from)*(float(n)/float(samples));
                    bool const safe=castavoid::SafeAt(bot,casts,p.x,p.y,p.z);
                    if (outside && !safe) return false;
                    outside=outside || safe;
                }
                from=to;
            }
            return true;
        };
        uint32 const expectedSpline = state.spline;
        uint32 const actualSpline = bot->movespline->GetId();
        bool const previousFinished = bot->movespline->Finalized();
        if (state.spline && state.spline==actualSpline && !previousFinished
            && pathSafe(state.path)) return true;
        stopOwn();
        Movement::PointsArray best;
        float bestLength=std::numeric_limits<float>::max();
        float const maxSearch=std::min(80.0f,rule.radius*2.0f+20.0f);
        for (float distance=0.75f;distance<=maxSearch && distance<=bestLength+0.1f;distance+=0.75f)
            for (uint32 direction=0;direction<48;++direction)
            {
                float const angle=float(direction)*2.0f*float(M_PI)/48.0f;
                float const x=cx+distance*cosf(angle), y=cy+distance*sinf(angle);
                float z;
                if (!partypos::TerrainOK(bot->GetMap(),cz,x,y,z) || !safeEnd(x,y,z)) continue;
                PathFinder finder(bot);
                if (!finder.calculate(x,y,z) || (finder.getPathType()&(PATHFIND_NOPATH|PATHFIND_INCOMPLETE))) continue;
                auto path=finder.getPath();
                if (path.size()<2 || (path.back()-G3D::Vector3(x,y,z)).squaredLength()>0.25f || !pathSafe(path)) continue;
                float length=0;
                for (size_t i=1;i<path.size();++i) length+=(path[i]-path[i-1]).length();
                if (length<bestLength) { bestLength=length; best=std::move(path); }
            }
        uint32 const now=WorldTimer::getMSTime();
        if (!state.lastLog || WorldTimer::getMSTimeDiff(state.lastLog,now)>=1000)
        {
            state.lastLog=now ? now : 1;
            SpellAuraHolder const* holder=bot->GetSpellAuraHolder(rule.aura);
            sLog.outError("[AURA-SEPARATION] bot=%s map=%u inst=%u aura=%u remainingMs=%d peers=%u found=%u path=%.2f radius=%.2f state=%p expectedSpline=%u actualSpline=%u finished=%u motion=%u from=%.2f,%.2f,%.2f",
                bot->GetName(),bot->GetMapId(),bot->GetInstanceId(),rule.aura,holder ? holder->GetAuraDuration() : 0,
                uint32(peers.size()),uint32(!best.empty()),best.empty()?0.0f:bestLength,rule.radius,
                static_cast<void*>(&state),expectedSpline,actualSpline,uint32(previousFinished),uint32(motion),cx,cy,cz);
        }
        if (best.empty()) return false;
        bot->InterruptNonMeleeSpells(false);
        bot->GetMotionMaster()->MovePath(best,FORCED_MOVEMENT_RUN,false,false);
        if (!bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::AuraSeparation)) return false;
        state.spline=bot->movespline->GetId(); state.path=std::move(best);
        return !bot->movespline->Finalized();
    }

    static bool TickTankSidestep(BotMem* m, Player* bot)
    {
        if (!PlayerbotAI::IsTank(bot) || !bot->IsInCombat() || bot->GetTransport()
            || bot->IsNonMeleeSpellCasted(false, false, true))
            return false;

        auto& motion = *bot->GetMotionMaster();
        if (m->tankSidestepSpline && m->tankSidestepSpline == bot->movespline->GetId()
            && !bot->movespline->Finalized() && motion.OwnsBotMovement(MovementOwner::Combat))
            return true;

        uint32 const now = WorldTimer::getMSTime();
        if (m->tankSidestepAt && WorldTimer::getMSTimeDiff(m->tankSidestepAt, now) < 1000)
            return false;

        MotionMaster::MovementScope movementOwner(motion, MovementOwner::Combat);
        if (!motion.CanChangeMovement())
            return false;

        std::vector<Unit*> attackers;
        Unit* front = nullptr;
        Unit* rear = nullptr;
        size_t frontCount = 0;
        Unit* victim = bot->GetVictim();
        for (Unit* enemy : bot->getAttackers())
        {
            if (!ai::dpsfsm::IsMeleeThreatToTank(bot, enemy))
                continue;
            attackers.push_back(enemy);
            if (bot->HasInArc(enemy))
            {
                ++frontCount;
                if (!front || enemy == victim)
                    front = enemy;
            }
            else if (!rear || bot->GetDistance(enemy) < bot->GetDistance(rear))
                rear = enemy;
        }
        if (!front || !rear)
            return false;
        m->tankSidestepAt = now ? now : 1;

        spread::Point const origin = spread::At(bot);
        float const facing = bot->GetOrientation();
        Movement::PointsArray bestPath;
        float bestFacing = facing;
        size_t bestCount = frontCount;
        float bestSeparation = -1.0f;
        for (float side : { 1.0f, -1.0f })
        {
            spread::Point goal = origin;
            goal.x -= side * 2.0f * std::sin(facing);
            goal.y += side * 2.0f * std::cos(facing);
            if (!partypos::TerrainOK(bot->GetMap(), origin.z, goal.x, goal.y, goal.z))
                continue;

            Movement::PointsArray path;
            float length = 0.0f;
            if (!spread::Route(bot, goal, path, length, 0.25f) || length > 2.5f)
                continue;
            auto const& at = path.back();
            float const frontAngle = std::atan2(front->GetPositionY() - at.y, front->GetPositionX() - at.x);
            float const rearAngle = std::atan2(rear->GetPositionY() - at.y, rear->GetPositionX() - at.x);
            float const difference = std::remainder(rearAngle - frontAngle, 2.0f * M_PI_F);
            float const separation = std::cos(difference);
            if (separation <= -0.9999f)
                continue;
            float const orientation = frontAngle + difference * 0.5f;

            size_t const covered = std::count_if(attackers.begin(), attackers.end(), [&](Unit* enemy)
            {
                return bot->HasInArcAt(at.x, at.y, orientation, enemy);
            });
            if (covered <= frontCount || covered < bestCount
                || (covered == bestCount && separation <= bestSeparation))
                continue;

            std::vector<ai::pullback::Point> checkedPath;
            for (auto const& point : path)
                checkedPath.push_back({point.x, point.y, point.z});
            if (!ai::pullback::PathAllowed(bot, checkedPath))
                continue;
            bestPath = std::move(path);
            bestFacing = orientation;
            bestCount = covered;
            bestSeparation = separation;
        }
        if (bestPath.empty())
            return false;

        motion.Clear(false, true);
        motion.MoveIdle();
        bot->clearUnitState(UNIT_STAT_CHASE | UNIT_STAT_FOLLOW | UNIT_STAT_CHASE_MOVE | UNIT_STAT_FOLLOW_MOVE);
        Movement::MoveSplineInit movement(*bot);
        movement.MovebyPath(bestPath);
        movement.SetFacing(bestFacing);
        movement.SetWalk(false);
        if (!movement.Launch())
            return false;
        motion.AdoptBotSpline();
        m->tankSidestepSpline = bot->movespline->GetId();
        return true;
    }

    bool TickSurvival(PlayerbotAI* ai)
    {
        if (!OwnsMaintenance(ai)) return false;
        Player* bot = ai->GetBot();
        if (healingpause::Active(ai)) bot->InterruptNonMeleeSpells(false);
        if (!ai->CanMove()) return false;
        BotMem* m = Mem(bot->GetGUIDLow());
        // Escape is a combat decision, not ordinary formation maintenance.
        // Run before rotations/cast gates so melee cannot chase back into a
        // live aura hazard, and a cast cannot freeze a bot inside it.
        if (bot->IsInCombat())
        {
            HostileAoeValue::RegisterHostileAoeHazards(ai, true);
            MoveAwayFromHazard escape(ai);
            escape.StopObsoleteAuraEscape();
            if (!partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
            {
                escape.SetReaction(true);
                Event escapeEvent;
                if (escape.isPossible() && escape.Execute(escapeEvent))
                {
                    bot->InterruptNonMeleeSpells(false);
                    TickSurvivalInstants(ai, m, bot);
                    m->holdThisTick = true;
                    return true;
                }
                // If rooted or no safe route exists, retain defensive/healing
                // decisions. Approach/get-behind independently reject hazards.
            }
        }

        if (TickAuraSeparation(ai, bot))
        {
            TickSurvivalInstants(ai, m, bot);
            m->holdThisTick = true;
            return true;
        }

        encounterstrategy::Rule encounterRule;
        uint64 encounterGeneration = 0;
        if (Unit* enemy = partypos::TrackedConeEnemy(bot, &encounterRule, &encounterGeneration))
        {
            bool const moving = TickTrackedConePosition(ai, bot, enemy, encounterRule, encounterGeneration);
            bool const protection = TickSurvivalInstants(ai, m, bot);
            if (moving || protection)
            {
                m->holdThisTick = true;
                return true;
            }
        }
        else
            TickTrackedConePosition(ai, bot, nullptr, encounterRule, 0);

        // Configured source-area casts own movement until the cast ends:
        // escape a radius or reach genuine LOS cover, then stop without re-chasing.
        if (castavoid::Tick(ai))
        {
            TickSurvivalInstants(ai, m, bot);
            m->holdThisTick = true;
            return true;
        }

        partypos::ComputeIfLeader(bot);
        bool const tacticalSpread = partypos::TacticalSpreadAssigned(bot);
        bool const preserveHealing = tacticalSpread && PlayerbotAI::IsHeal(bot)
            && (HasPendingEmergencyHeal(ai) || (m->healPending.active && bot->IsNonMeleeSpellCasted(false,false,true)));
        if (preserveHealing && bot->IsMoving() && !bot->hasUnitState(UNIT_STAT_PROPELLED)
            && !bot->movespline->IsFalling() && !ai->IsJumping())
        {
            MotionMaster::MovementScope formationOwner(*bot->GetMotionMaster(), MovementOwner::Formation);
            partypos::Slot slot;
            if (partypos::SlotFor(bot,slot)
                && (bot->movespline->FinalDestination()-G3D::Vector3(slot.x,slot.y,slot.z)).squaredLength() <= 0.0625f)
                ai->StopMoving();
        }
        if (partypos::TankWallAssigned(bot) || (tacticalSpread && !preserveHealing))
        {
            MotionMaster::MovementScope formationOwner(*bot->GetMotionMaster(), MovementOwner::Formation);
            bot->GetMotionMaster()->ReserveBotMovement(MovementOwner::Formation);
            partypos::Slot wall;
            if (partypos::SlotFor(bot, wall))
            {
                MoveToPartySlotAction position(ai);
                position.SetReaction(true);
                Event positionEvent;
                if (position.isPossible() && position.Execute(positionEvent))
                {
                    if (partypos::TacticalSpreadAssigned(bot))
                    {
                        bot->InterruptNonMeleeSpells(false);
                        Snapshot opening;
                        opening.bot=bot; opening.target=bot->GetVictim(); opening.casting=false;
                        if (!PlayerbotAI::IsHeal(bot) || !HasPendingEmergencyHeal(ai))
                            (void)TickEncounterOpening(ai,m,opening);
                    }
                    TickSurvivalInstants(ai, m, bot);
                    m->holdThisTick = true;
                    return true;
                }
                if (std::sqrt(bot->GetDistance(wall.x, wall.y, wall.z, DIST_CALC_NONE)) <= 0.25f
                    && bot->IsMoving() && !bot->hasUnitState(UNIT_STAT_PROPELLED)
                    && !bot->movespline->IsFalling() && !ai->IsJumping())
                    ai->StopMoving();
                // At the wall, continue ranged taunts and mitigation. Ordinary
                // chase and rescue charge independently respect wall ownership.
            }
        }

        if (!partypos::TankWallAssigned(bot) && !partypos::TacticalSpreadAssigned(bot)
            && !aurahazard::Active(bot) && !partypos::CastCoverActive(bot) && ai::pullback::Tick(ai))
        {
            TickSurvivalInstants(ai, m, bot);
            m->holdThisTick = true;
            return true;
        }

        if (TickTankSidestep(m, bot))
        {
            TickSurvivalInstants(ai, m, bot);
            m->holdThisTick = true;
            return true;
        }

        // Epoch Hunter's cone is not a ground hazard. Resolve explicit
        // facing safety before spell/GCD gates, including healers mid-cast.
        if (bot->IsInCombat() && !PlayerbotAI::IsTank(bot) && bot->GetGroup())
        {
            Unit* breathBoss = nullptr;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref && !breathBoss; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInMap(bot)) continue;
                for (Unit* attacker : member->getAttackers())
                    if (attacker && attacker->IsAlive()
                        && (attacker->GetEntry() == 18096 || attacker->GetEntry() == 20531))
                    { breathBoss = attacker; break; }
            }
            if (breathBoss)
            {
                if (partypos::EpochBreathUnsafe(breathBoss, bot->GetPositionX(), bot->GetPositionY())
                    && partypos::Compute(bot))
                {
                    MoveToPartySlotAction evade(ai);
                    evade.SetReaction(true);
                    Event evadeEvent;
                    if (evade.isPossible() && evade.Execute(evadeEvent))
                    {
                        bot->InterruptNonMeleeSpells(false);
                        m->holdThisTick = true;
                        return true;
                    }
                }
            }
        }

        return false;
    }

    static bool TryOpeningMisdirection(PlayerbotAI* ai, BotMem* m, Player* bot)
    {
        Group* group = bot->GetGroup();
        if (bot->getClass() != CLASS_HUNTER || !group || !bot->GetMap()->IsDungeon()) return false;

        bool const inCombat = bot->IsInCombat();
        if (!RangedOpeningWindow(bot, WorldTimer::getMSTime()) && inCombat)
            return false;
        if (!inCombat)
            m->openingMisdirectionCast = false;

        uint32 constexpr misdirection = 34477;
        if (m->openingMisdirectionCast || bot->HasAura(misdirection)
            || ai->SkillIssuedThisTick() || bot->IsNonMeleeSpellCasted(false, false, true)
            || !Ready(bot, misdirection))
            return false;

        Player* pulling = nullptr;
        Player* engaged = nullptr;
        Unit* enemy = bot->GetVictim();
        Player* currentTank = enemy ? dynamic_cast<Player*>(enemy->GetVictim()) : nullptr;
        if (currentTank && currentTank->GetGroup() == group && PlayerbotAI::IsTank(currentTank))
            engaged = currentTank;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(bot) || !PlayerbotAI::IsTank(member))
                continue;
            if (member->IsInCombat() && (!engaged || (!currentTank && member->GetObjectGuid() == group->GetMainTankGuid())))
                engaged = member;
            if (PlayerbotAI* tankAi = member->GetPlayerbotAI())
                if (PullStrategy* pull = PullStrategy::Get(tankAi))
                    if ((pull->IsPullPendingToStart() || pull->HasPullStarted())
                        && pull->GetTarget() && pull->GetTarget()->IsAlive())
                        pulling = member;
        }
        Player* tank = inCombat && engaged ? engaged : pulling;
        if (!tank) return false;

        Snapshot opening;
        opening.bot = bot;
        if (!TryCast(ai, m, opening, "misdirection", tank))
            return false;
        m->openingMisdirectionCast = true;
        return true;
    }

    // ==========================================================================
    // [2026-11-23 站长口径] **打断 / 控制 / 引导重判三切片进 FSM**
    // --------------------------------------------------------------------------
    // 病根：mode=5 下 `PlayerbotAI::UpdateAIInternal()` 在引擎跑的那一 tick 合上
    //   `m_fsmCastLock`，引擎层 `CastCounterspellAction`/`CcCastAction`/`WindShear…`
    //   这些施法动作全部发不出去，而 FSM 里没有对等实现 ⇒ 法师/萨满整场不打断、
    //   控制只剩"星星"一条（`MaintainStar`）、引导读满都不重判。
    //   三个切片都排在 `MaintainStar()` 之后、专精派发之前：谁先抢到算这一手。
    //   名字按法术书解析（`SpellId()`），没学会/等级不到⇒解析成 0 自动跳过。
    //   TBC 口径：萨满的打断是**大地震击**（wind shear 是 WotLK），
    //   猎人/牧师/术士没有自身打断（术士靠宠物法术封锁、走宠物自动施法）。
    // ==========================================================================
    std::vector<char const*> InterruptSpellNames(Player* bot)
    {
        switch (bot->getClass())
        {
            case CLASS_WARRIOR: return {"pummel", "shield bash"};
            case CLASS_ROGUE:   return {"kick"};
            case CLASS_MAGE:    return {"counterspell"};
            case CLASS_SHAMAN:  return {"earth shock"};
            case CLASS_PALADIN: return {"hammer of justice"};
            case CLASS_DRUID:   return {"bash", "feral charge"};
            default:            return {};
        }
    }

    // 硬控（不靠伤害打破的）：变羊/闷棍/冰冻陷阱/束缚亡灵/放逐/休眠。
    //   恐惧/魅惑不进表：会把怪拉出阵型、还会被平砍打破（那是 `MaintainStar` 的活）。
    std::vector<char const*> HardCcSpellNames(Player* bot)
    {
        switch (bot->getClass())
        {
            case CLASS_MAGE:    return {"polymorph"};
            case CLASS_ROGUE:   return {"sap"};
            case CLASS_HUNTER:  return {"freezing trap"};
            case CLASS_PRIEST:  return {"shackle undead"};
            case CLASS_WARLOCK: return {"banish"};
            case CLASS_DRUID:   return {"hibernate"};
            default:            return {};
        }
    }

    // ① 打断：消费引擎已有的 `enemy casting interruptible target`（30 码 + 可打断 + 波次准入）。
    static bool TickInterrupt(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai->GetBot();
        if (bot->IsNonMeleeSpellCasted(false, false, true) || bot->HasGCD(nullptr))
            return false;
        ObjectGuid const guid = ai->GetAiObjectContext()->GetValue<ObjectGuid>("enemy casting interruptible target")->Get();
        Unit* caster = ai->GetUnit(guid);
        if (!caster || !caster->IsAlive() || !caster->IsInWorld() || !caster->IsInMap(bot)
            || !bot->CanAttack(caster) || !bot->IsWithinLOSInMap(caster, true)
            || !caster->IsNonMeleeSpellCasted(true) || !caster->IsInterruptible())
            return false;
        Snapshot s;
        s.bot = bot;
        s.target = caster;
        for (char const* name : InterruptSpellNames(bot))
        {
            if (!CastChecked(ai, m, s, name, caster))
                continue;
            m->kickAt = WorldTimer::getMSTime();
            sLog.outError("[DPSFSM-KICK] %s spell=%s target=%s(entry=%u) dist=%.1f",
                bot->GetName(), name, caster->GetName(), caster->GetEntry(), bot->GetDistance(caster));
            return true;
        }
        return false;
    }

    // ② 控制：消费引擎已有的 `cc target`（星星 / `rti cc` / 优先级 4 的目标，选中逻辑一处不重写）。
    //   只做"还没被控就补一手"，已在控制状态的目标不再重复交（递减/免疫）。
    static bool TickCrowdControl(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai->GetBot();
        if (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot))
            return false;
        if (bot->IsNonMeleeSpellCasted(false, false, true) || bot->HasGCD(nullptr))
            return false;
        uint32 const now = WorldTimer::getMSTime();
        uint32 const safeNow = now ? now : 1;
        if (m->ccCastAt && WorldTimer::getMSTimeDiff(m->ccCastAt, safeNow) < 500)
            return false;

        Unit* target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("cc target")->Get());
        if (!target || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
            || !bot->CanAttack(target))
            return false;
        if (target->IsCrowdControlled() || target->HasBreakableByDamageCrowdControlAura())
            return false;
        // 当前击杀目标不拿来控：那是 DPS 的活（`cc target` 里已经排掉 rti target，这里再兜一层）
        Unit* kill = bot->GetVictim();
        if (!kill)
            kill = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (target == kill)
            return false;
        // 队友已经在读条控它 ⇒ 不抢
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || member == bot || !member->IsInWorld() || !member->IsInMap(target))
                    continue;
                Spell* cur = member->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                if (cur && cur->m_targets.getUnitTarget() == target && cur->getState() == SPELL_STATE_CASTING)
                    return false;
            }

        Snapshot s;
        s.bot = bot;
        s.target = target;
        for (char const* name : HardCcSpellNames(bot))
        {
            if (!CastChecked(ai, m, s, name, target))
                continue;
            m->ccCastAt = safeNow;
            sLog.outError("[DPSFSM-CC] %s spell=%s target=%s(entry=%u) dist=%.1f",
                bot->GetName(), name, target->GetName(), target->GetEntry(), bot->GetDistance(target));
            return true;
        }
        return false;
    }

    // ③ 引导重判：每秒一次。判据只认"这一发还有没有意义"：
    //   目标没了 / 站在伤害区里 / 治疗有更急的病人 / 敌对引导已经撞上仇恨门。
    static bool TickChannelReeval(PlayerbotAI* ai, BotMem* m)
    {
        Player* bot = ai->GetBot();
        Spell* ch = bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        if (!ch || !ch->m_spellInfo || ch->getState() != SPELL_STATE_CASTING)
            return false;
        uint32 const now = WorldTimer::getMSTime();
        uint32 const safeNow = now ? now : 1;
        if (m->channelCheckAt && WorldTimer::getMSTimeDiff(m->channelCheckAt, safeNow) < 1000)
            return false;
        m->channelCheckAt = safeNow;

        Unit* tgt = ch->m_targets.getUnitTarget();
        char const* why = nullptr;
        if (tgt && (!tgt->IsAlive() || !tgt->IsInWorld() || !tgt->IsInMap(bot)))
            why = "target-gone";
        else if (aurahazard::Active(bot) || partypos::CastCoverActive(bot))
            why = "in-hazard";
        else if (PlayerbotAI::IsHeal(bot) && HasPendingEmergencyHeal(ai))
            why = "emergency-heal";
        else if (tgt && tgt != bot && bot->CanAttack(tgt) && AttackAction::WaitingForTankThreat(ai, bot, tgt))
            why = "threat-gate";
        if (!why)
            return false;

        // 先把日志要用的值抓下来：InterruptSpell 之后 `ch` 可能已被释放。
        uint32 const spellId = ch->m_spellInfo->Id;
        char const* targetName = (tgt && tgt->GetName()[0]) ? tgt->GetName() : "-";
        bot->InterruptSpell(CURRENT_CHANNELED_SPELL, false);
        sLog.outError("[DPSFSM-CHANNEL] %s break reason=%s spell=%u target=%s",
            bot->GetName(), why, spellId, targetName);
        return true;
    }

    static bool TickInner(PlayerbotAI* ai)
        {
            if (!ai || !ai->GetBot())
                return false;

            Player* bot = ai->GetBot();
            MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Combat, true);
            // [2026-11-08] 按身份撤销超过1.5秒未刷新的宠物动作限制，反应状态不变。
            RefreshOffenseSuspension(bot);
            if (!bot->IsInWorld() || !bot->IsAlive())
            {
                ClearCombatPrep(Mem(bot->GetGUIDLow()));
                NoteBail(bot, !bot->IsInWorld() ? "not-in-world" : "dead");
                return false;
            }
            // Runtime rule changes must revoke old attacks and pet chase before
            // casting/GCD early returns, then let normal selection find a new target.
            if (Unit* victim = bot->GetVictim())
                if (!PossibleAttackTargetsValue::AllowsTarget(victim, bot) || wizardofoz::ReservedLion(bot, victim))
                {
                    bot->AttackStop();
                    bot->SetSelectionGuid(ObjectGuid());
                    ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(ObjectGuid());
                    bot->InterruptSpell(CURRENT_GENERIC_SPELL, false);
                    auto& motion = *bot->GetMotionMaster();
                    motion.StopOwnedBotMovement(MovementOwner::Combat);
                    if (motion.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE && motion.CanChangeMovement())
                    {
                        bot->InterruptMoving(true);
                        motion.Clear(false, true);
                        motion.MoveIdle();
                    }
                }
            if (Pet* pet = bot->GetPet())
                if (Unit* victim = pet->GetVictim())
                    if (!PossibleAttackTargetsValue::AllowsTarget(victim, bot) || wizardofoz::ReservedLion(bot, victim))
                    {
                        pet->AttackStop();
                        pet->GetMotionMaster()->MoveFollow(bot, PET_FOLLOW_DIST, PET_FOLLOW_ANGLE);
                    }
            // The FSM is the single production decision path; no per-bot test bypass.
            BotMem* m = Mem(bot->GetGUIDLow());
            m->castThisTick = false;
            // [2026-10-31 站长口径] Hold 只活一个 tick：本 tick 重新决定。
            //   上一 tick 的标记要一直留到引擎读（引擎的让位判断发生在 Tick 返回之后），所以在这里清、不在返回前清。
            m->holdThisTick = false;
            m->openingHoldThisTick = false;
            // [2026-11-01 站长口径] "有意空着"的登记也每 tick 重来：`HoldWait()` 只对本 tick 有效，
            //   Tick() 的兜底读它（见派发处"Hold 的通用兜底"）。
            m->holdIntent = nullptr;
            m->decisionThisTick = false;    // [2026-11-02 PERF] 度量：本 tick 是否真的做出了决策

            // [2026-11-01 站长口径] A. **per-spell 伤害账本**（每 tick 结算一次，10 秒出一次账）：
            //   放在所有早退门之前 —— 脱战/坐地/没目标时也可能有 DoT 在跳，账不能漏。
            //   只读 `botDamageDealt`/`botMeleeHits`/`botSpellCounts` 三个已有计数，不改任何决策。
            DmgSync(m, bot);
            DmgLogTick(m, bot);

            uint32 const hbNow = WorldTimer::getMSTime();
            // [2026-11-02 PERF] 心跳从 10s 改 **30s**：250 bot 时 10s 一条 = 25 行/秒的 I/O，
            //   而且这行要拼 victim 名字/光环表大小，全在**世界线程**里做。
            bool const hbDue = (!m->hbLast || WorldTimer::getMSTimeDiff(m->hbLast, hbNow ? hbNow : 1) >= 30000);
            if (hbDue)
                m->hbLast = hbNow ? hbNow : 1;

            // [2026-11-01 站长口径] **专精判定上移到所有"必须进战斗"的门之前**。
            //   治疗派发现在排在全球 casting/GCD 门之前，所以 spec 也必须先解析。
            {
                time_t const nowT = time(nullptr);
                if (m->spec == Spec::Unknown || !m->specCheckedAt || nowT - m->specCheckedAt >= 5)
                {
                    m->specCheckedAt = nowT;
                    m->spec = DetectSpec(ai);
                }
            }
            bool const healSpec =
                (bot->getClass() == CLASS_PRIEST && m->spec == Spec::Holy)
                || (bot->getClass() == CLASS_PRIEST && m->spec == Spec::Discipline)
                || (bot->getClass() == CLASS_PALADIN && m->spec == Spec::Holy)
                || (bot->getClass() == CLASS_SHAMAN && m->spec == Spec::Restoration)
                || (bot->getClass() == CLASS_DRUID && m->spec == Spec::Restoration);

            // Initialize ownership before any early return (also on the first DPS tick).
            m->mode = int(DecisionMode::Fsm);
            if (bot->GetVictim() && !PossibleAttackTargetsValue::AllowsTarget(bot->GetVictim(), bot))
            {
                dpsfsm::SuspendOffense(bot);
                bot->AttackStop();
            }
            if (PossibleAttackTargetsValue::MaintainStar(ai))
            {
                m->holdThisTick = true;
                return true;
            }

            // [2026-11-23 站长口径] 打断 / 控制 / 引导重判：三个切片排在所有专精派发之前。
            //   顺序：先按"这一发还有没有意义"掐引导，再抢打断（读条窗口短），最后补控制。
            if (TickChannelReeval(ai, m))
                return true;
            if (TickInterrupt(ai, m))
                return true;
            if (TickCrowdControl(ai, m))
                return true;

            bool const curatorFight = TryCuratorFocus(ai, m);
            Unit* curatorTarget = CuratorFocusTarget(bot);
            bool const curatorBurnPhase = ai::bossburst::CuratorBurnPhase(bot, curatorTarget);
            bool const curatorSeat = curatorFight && spread::OwnsPosition(bot);
            if (curatorFight && (curatorBurnPhase || !curatorSeat))
                bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Seat);
            if (curatorSeat && !curatorBurnPhase && !PlayerbotAI::IsTank(bot))
            {
                auto& motion = *bot->GetMotionMaster();
                MotionMaster::MovementScope position(motion, MovementOwner::Seat);
                if (motion.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE && motion.CanChangeMovement())
                {
                    bot->InterruptMoving(true);
                    motion.Clear(false, true);
                    motion.MoveIdle();
                }
                if (motion.OwnsBotMovement(MovementOwner::Seat))
                    motion.ReserveBotMovement(MovementOwner::Seat);
                else
                    motion.HoldBotPosition(MovementOwner::Seat);
            }
            bool const ozFire = WizardOfOzFireFocus(ai);
            bool const loversFight = RomuloJulianneFocus(ai);
            bool const emergencyRecovering = EmergencyRecovery(ai, m, bot);
            if (!healSpec && !PlayerbotAI::IsTank(bot) && !emergencyRecovering)
            {
                Snapshot priority;
                priority.bot = bot;
                priority.target = bot->GetVictim();
                if (!curatorFight && !ozFire && !loversFight && !TrySoaringEagleFocus(ai) && !encounteradds::PolicyBoss(bot))
                    (void)TryPriorityPreempt(ai, m, priority);
            }

            // Stop offensive casts/pets before arbitration, but do not suppress a rescue
            // or defensive mechanic together with offense. The executor rechecks harmful
            // candidates against the same production threat admission.
            if (!healSpec && bot->GetVictim()
                && AttackAction::WaitingForTankThreat(ai, bot, bot->GetVictim()))
                dpsfsm::SuspendOffense(bot);

            if (bot->getClass() == CLASS_MAGE)
            {
                for (CurrentSpellTypes const type : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
                {
                    Spell* cast = bot->GetCurrentSpell(type);
                    if (!cast) continue;
                    float x = bot->GetPositionX(), y = bot->GetPositionY(), z = bot->GetPositionZ();
                    if (cast->m_targets.m_targetMask & TARGET_FLAG_DEST_LOCATION)
                        cast->m_targets.getDestination(x, y, z);
                    if (!MageAreaSafe(ai, bot, cast->m_spellInfo->Id, x, y, z, false))
                        bot->InterruptSpell(type, false);
                }
            }
            if (bossopening::MoveEntry(ai))
            { m->holdThisTick=true; m->openingHoldThisTick=true; return true; }
            if (ai::PullStrategy* opening=ai::PullStrategy::Get(ai))
            {
                Unit* target=opening->GetTarget();
                if (opening->GetManualPullFailure())
                {
                    Event event("manual pull expired");
                    ai->DoSpecificAction("pull end", event, true);
                }
                else if (opening->GetOpeningMode() == PullStrategy::OpeningMode::Ranged
                    && opening->HasPullStarted() && !opening->IsPullPendingToStart())
                {
                    PullEndTrigger end(ai);
                    if (end.IsActive())
                    {
                        Event event("ranged opening complete");
                        ai->DoSpecificAction("pull end", event, true);
                    }
                    else
                    {
                        m->holdThisTick = true;
                        m->openingHoldThisTick = true;
                        return true;
                    }
                }
                else if (opening->IsPullPendingToStart() && target
                    && (opening->IsBossOpening(target) || opening->HasPendingManualPull()))
                {
                    if (ai::IsTankCombatPickup(ai))
                        (void)ai::ExecuteTankCombatPickup(ai,target);
                    else
                    {
                        // Preparation and wall entry may exceed the old ranged-pull
                        // timeout. No combat has started; keep this exact reservation live.
                        if (m->bossPullAdmitted!=target->GetObjectGuid()
                            && time(nullptr)-opening->GetPullStartTime()>1)
                            opening->RequestPull(target,true);
                        m->holdThisTick=true;
                        m->openingHoldThisTick=true;
                        if (CanExecutePreparedPull(ai,target))
                        {
                            std::string const pre=opening->GetPreActionName();
                            Event event("boss opening");
                            Action* prerequisite=pre.empty()?nullptr:ai->GetAiObjectContext()->GetAction(pre);
                            bool const preUseful=prerequisite && prerequisite->isUseful();
                            std::string const action=preUseful?pre:"pull action";
                            bool const acted=ai->DoSpecificAction(action,event,true);
                            uint32 const pumpNow=WorldTimer::getMSTime();
                            if (!m->bossPullPumpLogAt || WorldTimer::getMSTimeDiff(m->bossPullPumpLogAt,pumpNow)>=1000)
                            {
                                m->bossPullPumpLogAt=pumpNow?pumpNow:1;
                                sLog.outError("[BOSS-OPEN-PUMP] bot=%u inst=%u pre=%s preUseful=%u aura=%u action=%s result=%u distance=%.2f moving=%u",bot->GetGUIDLow(),bot->GetInstanceId(),pre.c_str(),uint32(preUseful),uint32(!pre.empty()&&ai->HasAura(pre,bot)),action.c_str(),uint32(acted),bot->GetDistance(target),uint32(bot->IsMoving()));
                            }
                            return true;
                        }
                    }
                }
                else {m->bossPullAdmitted.Clear();m->bossPullAdmittedRequest=0;}
            }
            ai::encounterposition::EnsureMechanicProviders();
            ObserveEncounterOpening(m,bot);
            if (TickSurvival(ai)) return true;
            if (emergencyRecovering) return true;
            if (TryOpeningMisdirection(ai, m, bot)) return true;
            if (!curatorFight && !ozFire && !loversFight && !healSpec && !PlayerbotAI::IsTank(bot))
                (void)TryEncounterAddFocus(ai, m);
            bool const healingThreatHold = healSpec && healingpause::Active(ai);
            if (healingThreatHold) bot->InterruptNonMeleeSpells(false);

            // Necessary strategy behavior precedes rotations, healing, offensive threat hold
            // and rotation throttling. The constrained engine executor admits mechanics and
            // support only; spell-level isPossible owns GCD/CC checks, not this global gate.
            if (SeparateOverload(ai, m, bot))
            {
                m->holdThisTick = true;
                return true;
            }
            // After immediate escape, reserve a ready protection totem before
            // ordinary mechanism prerequisites can consume every update.
            if (bot->getClass() == CLASS_SHAMAN && bot->IsInCombat())
            {
                Snapshot support;
                support.bot = bot;
                support.target = bot->GetVictim();
                uint32 const totemNow = WorldTimer::getMSTime();
                if (ShTickFearProtection(ai, m, support, totemNow ? totemNow : 1)
                    || ShTickGroundingProtection(ai, m, support, totemNow ? totemNow : 1)) return true;
            }

            if (TickEmergencySkills(ai, m, bot))
                return true;

            // Encounter positioning goes through the generic execute layer only. A
            // temporary mechanic may own the member's position without spending the
            // tick, or report that it consumed this tick's movement/rotation; either
            // way the FSM must not run a second positioning decision. The current
            // Maiden wake mechanic owns the slot but never consumes the tick.
            ai::encounterposition::Result const mechanic = ai::encounterposition::TickMechanic(ai);
            if (mechanic.consumesTick)
            {
                m->holdThisTick = true;
                return true;
            }
            // 机制槽位统一走 MoveToPartySlotAction（单一执行器）；Maiden 带路仍由机制自己移动。
            if ((!mechanic.ownsPosition || mechanic.allowsSupport) && partypos::MechanicActiveProvider()
                && partypos::MechanicActiveProvider()(bot))
            {
                MoveToPartySlotAction mechanicPosition(ai);
                Event mechanicPositionEvent;
                if (mechanicPosition.isPossible() && mechanicPosition.Execute(mechanicPositionEvent))
                {
                    m->holdThisTick = true;
                    return true;
                }
            }
            // [2026-11-19] 座位槽位（Maiden/Curator 等）**不在这段执行**：它统一走
            //   MoveToPartySlotAction，但执行位置回到老版 ApplyEncounterSpread() 的位置
            //   —— 本段（机制决策）与紧急治疗抢占之后、基础分散之前，见下方座位块。
            if ((!mechanic.ownsPosition || mechanic.allowsSupport) && TryBossMechanicDecision(ai, m))
                return true;

            // Ordinary spread correction must not starve a reachable emergency heal.
            // Immediate mechanism escape has already had priority. A declined heal
            // does not suppress movement; only an actual cast reserves this tick.
            if (!mechanic.ownsPosition && healSpec && !healingThreatHold
                && partypos::SafeFromHazards(bot,bot->GetPositionX(),bot->GetPositionY())
                && HasPendingEmergencyHeal(ai))
            {
                (void)DispatchHealFsm(ai,m,bot);
                if (m->castThisTick || bot->IsNonMeleeSpellCasted(false,false,true)) return true;
            }
            // ==============================================================
            // [2026-11-19] **座位执行块回到老版位置**：
            //   老版座位移动在 ApplyEncounterSpread()，位于 TryBossMechanicDecision()
            //   与紧急治疗抢占**之后**、TickBase() 的基础分散之前。上一版把它放在两者
            //   之前，于是治疗的每个 tick 都先去站位并 holdThisTick ⇒ 不给救人
            //   （少女 kara01 333 s → 134 s 的主要怀疑项）。
            //   计算/容差/读条门都不在这里，仍由 encounterposition::ExecuteSeatMove()
            //   判定（与老 Spread() 逐条等价）；holdThisTick 语义不变。
            // ==============================================================
            if (!mechanic.ownsPosition && partypos::SeatActiveProvider()
                && partypos::SeatActiveProvider()(bot))
            {
                MoveToPartySlotAction seatPosition(ai);
                Event seatPositionEvent;
                if (seatPosition.isPossible() && seatPosition.Execute(seatPositionEvent))
                {
                    TickSurvivalInstants(ai, m, bot);
                    m->holdThisTick = true;
                    return true;
                }
            }
            bool spreadAssigned = mechanic.ownsPosition;
            if (!mechanic.ownsPosition && !curatorBurnPhase)
            {
                ai::encounterposition::Result const base =
                    ai::encounterposition::TickBase(ai, m->spreadAdjustAt, m->spreadLogAt);
                spreadAssigned = base.ownsPosition;
                if (base.consumesTick)
                {
                    m->holdThisTick = true;
                    return true;
                }
            }

            if (!spreadAssigned && !encounteradds::PolicyBoss(bot) && PlayerbotAI::IsTank(bot) && !partypos::TankWallAssigned(bot) && bot->GetHealthPercent() > 35.0f && TickPlayerPullback(ai))
            {
                m->holdThisTick = true;
                return true;
            }

            if (!spreadAssigned && bot->IsInCombat() && !PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot))
            {
                Unit* target = ActiveEncounterFocusTarget(bot);
                if (!target) target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
                if (!target) target = bot->GetVictim();
                if (CorrectOffensivePosition(ai, m, bot, target))
                {
                    m->holdThisTick = true;
                    return true;
                }
            }

            if (!spreadAssigned && bot->getClass() == CLASS_HUNTER && bot->IsInCombat())
            {
                Unit* rangedTarget = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
                if (!rangedTarget) rangedTarget = bot->GetVictim();
                if (HunterCorrectRange(ai, m, bot, rangedTarget))
                {
                    bot->InterruptNonMeleeSpells(false);
                    m->holdThisTick = true;
                    return true;
                }
            }

            // ==================================================================
            // [2026-11-08] **治疗派发上移**：治疗有活就先跑 HealCore。
            //   旧位置在三道门 + prep 之后，导致开怪第一波前治疗没有动作；opening
            //   预读的「落地前取消」也必须在下面的 `s.casting` 早退之前执行。
            // ==================================================================
            // Give reachable emergency patients a real HealCore attempt first.
            // Dispatch's Decline also returns true, so only actual work may preempt movement.
            if (healingThreatHold)
            {
                HoldWait(m, "heal-boss-threat");
                m->holdThisTick = true;
                return true;
            }
            bool healDispatched = false;
            if (healSpec && HasPendingEmergencyHeal(ai))
            {
                healDispatched = DispatchHealFsm(ai, m, bot);
                if (m->castThisTick || bot->IsNonMeleeSpellCasted(false, false, true)) return true;
            }
            if (!spreadAssigned && healSpec && CorrectHealerWorkingPosition(ai, m, bot))
            {
                m->holdThisTick = true;
                return true;
            }
            if (TryPrinceBurst(ai, m, true)) return true;
            if (healDispatched) return true;
            if (healSpec && HealNeedsDispatch(ai, m, bot))
            {
                if (DispatchHealFsm(ai, m, bot))
                    return true;
            }

            // Native non-combat resurrection owns this recovery window. In particular,
            // do not reapply shadowform/buffs between the engine's remove-form
            // prerequisite and its resurrection cast. Urgent living-patient healing
            // above remains first; no alternate resurrection decision loop is added.
            if (!bot->IsInCombat() && !bot->GetVictim() && bot->GetGroup()
                && !PartyInCombat(bot, false))
            {
                // [2026-11-23 站长口径] 脱战复活交还引擎（原生链路）。职业表补上德鲁伊
                //   `revive`：以前漏了这一条 ⇒ 德鲁伊治疗在"队友躺着"的时候不还位，
                //   引擎的复活动作永远排不上（站长实测：治疗脱战既不喝也不救）。
                char const* rez = bot->getClass() == CLASS_PRIEST ? "resurrection"
                    : bot->getClass() == CLASS_PALADIN ? "redemption"
                    : bot->getClass() == CLASS_SHAMAN ? "ancestral spirit"
                    : bot->getClass() == CLASS_DRUID ? "revive" : nullptr;
                if (rez && SpellId(ai, bot, m, rez, false))
                {
                    ObjectGuid const guid = ai->GetAiObjectContext()->GetValue<ObjectGuid>("party member to resurrect")->Get();
                    Unit* corpse = ai->GetUnit(guid);
                    if (corpse && corpse->IsInWorld() && corpse->IsInMap(bot) && corpse->GetDeathState() == CORPSE)
                        return false;
                }
            }

            // ==================================================================
            // [2026-11-08] **早期收手门（有效 Hold）**：把仇恨门移到 casting/GCD
            //   早退之前 —— 否则读条中的 DPS 永远不会被停，等门轮到已经晚了一手。
            //   `WaitingForTankThreat()` 只限制有坦克在场的 DPS；`SuspendOffense()`
            //   只停挥砍/宠物/敌对读条，保留 victim，且不会碰治疗友方动作。
            // ==================================================================
            if (!healSpec && !dpsfsm::SkipEngine(bot->GetGUIDLow()) && bot->GetVictim()
                && AttackAction::WaitingForTankThreat(ai, bot, bot->GetVictim()))
            {
                dpsfsm::SuspendOffense(bot);
                NoteBail(bot, "threat-hold-early");
                return true;
            }

            if (!healSpec && bot->IsInCombat())
            {
                Snapshot opening;
                opening.bot = bot; opening.target = bot->GetVictim();
                opening.casting = bot->IsNonMeleeSpellCasted(false,false,true);
                if (TickEncounterOpening(ai,m,opening)) return true;
            }

            // ==================================================================
            // [2026-11-02 PERF] **闸门 A + B：所有专精共用的唯一入口**
            // ------------------------------------------------------------------
            // 病根：每个专精的派发各建一次 `BuildSnapshot()`，而快照里最贵的是敌对扫描
            //   （老路径 = 每 tick 4 次全网格遍历）。读条中和 GCD 里**什么技能都插不进去**，
            //   所以这两类 tick 连快照都不该建。
            //   A. `casting || HasGCD(nullptr)` ⇒ 立即返回：
            //      ⚠ 这是"占住施法闸门 + 立即返回"，**不是** Hold：返回 false 后，
            //   FSM combat ownership is fixed; mechanism actions use the same engine execution window.
            //      引擎照样不许施法，但走位/平追/喝水照旧归引擎。
            //   B. 100ms 节流：即使 GCD 空着，决策也不必比真人手速更快。
            //      `lastDecisionMs` 只在**真的做决策**时推进（读条/GCD 那两类不推进），
            //      所以 GCD 一转好第一 tick 立刻就能决策，不会白等。
            //   `decision_throttle_ms=0` / `gate_gcd=0` 可分别回滚这两道闸（A/B 用）。
            // ==================================================================
            // [2026-11-08 撤掉位置错误的早期收手门] 这里原本是
            //     `if (GetVictim() && WaitingForTankThreat(...)) { bot->AttackStop(false, true); ... return false; }`
            //   三个问题（站长本轮点名）：
            //     ① 位置在**治疗/坦克派发之前** ⇒ 一旦命中，整 tick 连治疗者/坦克都被直接 return 掉；
            //     ② `AttackStop(..., true)` 会 `InterruptNonMeleeSpells`（无差别）⇒ 会砍掉治疗读条；
            //     ③ `AttackStop` 把 `m_attacking` 清空 ⇒ `GetVictim()` 变 nullptr，下面的真门
            //        （本函数末尾那份 `WaitingForTankThreat`）再也查不到目标，引擎又会按旧值重新 Attack。
            //   正确的收手点是**专精派发之后那一份门**（同一份 `WaitingForTankThreat` 实现），
            //   并且用 `SuspendOffense()`（保留目标、只停挥砍/宠物、只打断敌对读条）。
            if (m->mode == int(DecisionMode::Fsm))
            {
                bool const gateGcd = TP(m, "gate_gcd", 1.0) >= 1.0;
                if (gateGcd)
                {
                    bool const castingNow = bot->IsNonMeleeSpellCasted(false, false, true);
                    bool const gcdNow = bot->HasGCD(nullptr);
                    // Tank pickup and interception must still observe party danger
                    // during an ordinary threat skill's GCD. Each cast keeps its own
                    // native readiness check; this does not bypass spell cooldowns.
                    bool const tankPickupTick = gcdNow && TankKindOf(ai, m) != TankKind::None;
                    if (castingNow || (gcdNow && !tankPickupTick))
                    {
                        // [2026-11-02 PERF] 猎人平射观测**不能**跟着快照一起跳过（见
                        //   HunterObserveAutoShot 的注释：观测窗口拉长会把 autoRemainMs 算错）。
                        if (IsHunterSpec(m->spec))
                            HunterObserveAutoShot(bot, m);
                        // 这里**不调 NoteBail**：读条/GCD 是每 tick 的常态，而 NoteBail 按"原因变化
                        // 且 5 秒内没打过"才输出 ⇒ 三个原因来回切会变成刷屏（250 bot × 世界线程）。
                        return false;
                    }
                }
                uint32 const gateNowMs = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
                uint32 const throttleMs = uint32(TP(m, "decision_throttle_ms", 100.0));
                if (throttleMs && m->lastDecisionMs
                    && WorldTimer::getMSTimeDiff(m->lastDecisionMs, gateNowMs) < throttleMs)
                {
                    // 同上：节流是常态，不调 NoteBail（否则与 gate-casting 交替刷屏）
                    return false;
                }
                m->lastDecisionMs = gateNowMs;
                m->decisionThisTick = true;          // 度量：[DPSFSM-PERF] 只统"真决策"
            }

            // ==================================================================
            // [2026-11-01 站长口径] A. **准备窗口（`prep_seconds`，假人场景专用）**
            //   站长口径：图腾属于**准备阶段**（脱战插满四槽），战斗中只在"到期 / 走远 / 换组"
            //   时补。SimScenario 的假人场景一 spawn 就接战 ⇒ 图腾只能在战斗里补，开打前
            //   4 个 GCD 全花在插图腾上。这里给一个"开局先脱战"的窗口：
            //     · 窗口内**不接战**（不跑 EngageScenarioTarget、不跑战斗图），只跑 Prep；
            //     · 到点由 SimScenario 清掉窗口、重置基线并开始正式计时（这几秒不算 dps）。
            //   只在 mode=5 且 SimScenario 登记过窗口时生效：副本/其它模式一个字节不变。
            // ==================================================================
            {
                uint32 prepUntil = 0;
                if (ai::dpsfsm::InScenarioPrep(bot->GetGUIDLow(), prepUntil))
                {
                    uint32 const prepNowMs = WorldTimer::getMSTime();
                    uint32 const prepSafeNow = prepNowMs ? prepNowMs : 1;
                    if (PartyInCombat(bot, false) || (prepUntil && prepSafeNow >= prepUntil))
                        ai::dpsfsm::ClearScenarioPrep(bot->GetGUIDLow());
                    else
                    {
                        bool prepDerived = false;
                        if (ResolveMode(m, prepDerived) == DecisionMode::Fsm)
                        {
                            m->mode = int(DecisionMode::Fsm);
                            if (!bot->IsStandState())
                                bot->SetStandState(UNIT_STAND_STATE_STAND);
                            Snapshot ps;
                            BuildSnapshot(ai, m, ps);
                            // [2026-11-02 站长口径] **全职业准备**：窗口内按 `TickPrep()` 的专精表补
                            //   （萨满的四槽图腾只是这张表的第一项，复用 `ShTickTotemsPrep()`）。
                            //   每个 tick 只做一个动作；到点没补完也没关系 —— 窗口只负责"少花 GCD"，
                            //   补不完的项开打后由各专精自己的战斗逻辑兜底。
                            if (TickPrep(ai, m, ps, true) == ai::dpsfsm::TickResult::Acted)
                                return true;
                        }
                        NoteBail(bot, "scenario-prep");
                        return false;
                    }
                }
            }

            // Preparation is common to DPS, tanks and healers, before role dispatch.
            // A route intent opens the short-buff window without installing a victim
            // or pull pending flag. A same-target native reservation is still preparation;
            // real party combat must release recovery/preparation immediately for rescue.
            uint32 const reservationNow = WorldTimer::getMSTime();
            bool const nativeReservation = NativePullReservation(bot, m, reservationNow ? reservationNow : 1);
            if (!bot->IsInCombat() && ai->IsTank(bot) && TankKindOf(ai, m) != TankKind::None)
            {
                PullStrategy* pull = PullStrategy::Get(ai);
                if (!pull || !pull->HasPendingManualPull())
                {
                    Snapshot opening;
                    opening.bot = bot;
                    opening.target = bot->GetVictim();
                    if (TryTankSkullApproach(ai, m, opening))
                    {
                        m->holdThisTick = true;
                        return true;
                    }
                }
            }
            // A teammate's real combat releases preparation on every map, not only
            // verified dungeon routes. Target discovery/AttackAction still owns engage;
            // do not manufacture a victim or set the core combat flag here.
            if (PartyInCombat(bot, false) || (bot->GetVictim() && !nativeReservation))
            {
                ClearCombatPrep(m);
                m->prepRecovering = false;
            }
            else
            {
                m->lastCombatUpkeepAt = 0;
                bool prepDerived = false;
                if (ResolveMode(m, prepDerived) == DecisionMode::Fsm)
                {
                    uint32 const rawNow = WorldTimer::getMSTime();
                    uint32 const prepNow = rawNow ? rawNow : 1;
                    bool const prepIntent = CombatPrepActive(bot, m, prepNow);
                    bool const combatWindow = prepIntent && m->prepResourcesReady;
                    m->prepReadyAt = 0;
                    if (PreparationNeedsRecovery(bot, m))
                    {
                        m->prepWasReady = false;
                        // [2026-11-05 修复] 德鲁伊回蓝必须人形：喝水/用物品在形态里做不了
                        //   （`DrinkAction` 与核心都不会替我们脱形态）⇒ 需要喝水时先把形态摘掉。
                        //   原形态记在 prepOrigForm/prepRole 里，喝到 85% 后由准备层按**熊角色**
                        //   回巨熊 —— 不会因为此刻 FORM_NONE 被误判成猫（见 `DrResolveRole()`）。
                        //   只在“真有水可喝”时才脱（BOT_CHEATS=item 走作弊饮水），否则保持形态。
                        if (bot->getClass() == CLASS_DRUID && bot->GetShapeshiftForm() != FORM_NONE
                            && (ai->HasCheat(BotCheatMask::item) || DrHasDrink(ai)))
                        {
                            ShapeshiftForm const want = DrWantedForm(ai, m);
                            // 只脱**角色形态**：旅行/水栖/飞行形态是引擎为走位挂的，不抢
                            //   （抢会变成“引擎上形态 → 我们每 tick 脱形态”的来回）。
                            if (DrInRoleForm(want, bot->GetShapeshiftForm()))
                            {
                                m->prepOrigForm = uint8(want != FORM_NONE ? want : bot->GetShapeshiftForm());
                                bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
                                return true;    // native 动作不是施法 ⇒ 不写 castThisTick
                            }
                        }
                        // Deliberately leave the engine available when no drink can be used.
                        // DrinkAction owns item selection and its normal action duration.
                        if (ai->CanDoSpecificAction("drink", true, true))
                        {
                            Event recovery("preparation");
                            if (ai->DoSpecificAction("drink", recovery, true))
                                return true;
                        }
                        return false;
                    }
                    Snapshot ps;
                    ps.bot = bot;
                    ps.casting = bot->IsNonMeleeSpellCasted(false, false, true);
                    ps.gcd = bot->HasGCD(nullptr);
                    ps.power = bot->GetPowerPercent();
                    bool pending = false;
                    if (TickPrepCore(ai, m, ps, false, combatWindow, &pending) == TickResult::Acted)
                    {
                        m->prepWasReady = false;
                        return true;
                    }
                    // [2026-11-05 修复] 德鲁伊的回执必须等**角色形态回位**：为补 MotW / 喝水
                    //   主动脱掉的形态还在补时，这一 tick 不能报 ready —— 否则队伍会在坦克
                    //   “光着身子/猫形态”时开拉。形态技能没学会时 want=FORM_NONE ⇒ 不拦。
                    bool formReady = true;
                    if (bot->getClass() == CLASS_DRUID)
                    {
                        ShapeshiftForm const wantDruid = DrWantedForm(ai, m);
                        ShapeshiftForm const curDruid = bot->GetShapeshiftForm();
                        // 熊的两种形态都算“回位”（巨熊/熊）；技能没学会时 want=NONE ⇒ 不拦。
                        formReady = (wantDruid == FORM_NONE)
                            || (wantDruid == FORM_DIREBEAR
                                && (curDruid == FORM_DIREBEAR || curDruid == FORM_BEAR))
                            || curDruid == wantDruid;
                    }
                    if (combatWindow && !pending && !ps.casting && !ps.gcd && formReady)
                    {
                        m->prepReadyAt = prepNow;
                        if (!m->prepWasReady)
                            sLog.outError("[DPSFSM-PREP-WINDOW] %s phase=ready map=%u inst=%u stage=%u target=" UI64FMTD,
                                bot->GetName(), m->prepMap, m->prepInstance, uint32(m->prepStage),
                                m->prepTarget.GetRawValue());
                        m->prepWasReady = true;
                    }
                    else
                    {
                        m->prepWasReady = false;
                        // [2026-11-08] 诊断：为什么没写准备回执。10 秒节流，只打一次原因组合，
                        //   用于定位"坦克等自己的 fsm-pending"到底卡在哪一项。
                        if (!m->prepWaitLogAt
                            || WorldTimer::getMSTimeDiff(m->prepWaitLogAt, prepNow) >= 10000)
                        {
                            m->prepWaitLogAt = prepNow;
                            sLog.outError("[DPSFSM-PREP-ACK] %s no-ack map=%u inst=%u stage=%u "
                                "combatWindow=%d intent=%d resources=%d pending=%d casting=%d gcd=%d formReady=%d",
                                bot->GetName(), bot->GetMapId(), bot->GetInstanceId(), uint32(m->prepStage),
                                int(combatWindow), int(prepIntent), int(m->prepResourcesReady), int(pending),
                                int(ps.casting), int(ps.gcd), int(formReady));
                        }
                    }
                    // Tank combat discovery must not start a pull while admission is waiting.
                    if (prepIntent || ai->IsTank(bot))
                        return false;
                }
            }

            // [2026-11-08] 治疗派发已上移到全局 casting/GCD 门之前（见 TickInner 前段
            //   `HealNeedsDispatch()` / `DispatchHealFsm()`）。这里不再重复派发，
            //   否则同一 tick 会跑两次 HealCore，把刚起的 opening 预读顶掉。

            // ==================================================================
            // [2026-11-01 站长口径] **坦克派发（mode=5 · 防护战 / 熊德 / 防护骑 · 第 1 层）**
            //   放在三道门**之前**，理由与治疗派发同一组：
            //     ① `no-victim`：坦克常常在开打前就要补姿态/变熊/补正义之怒（Prep），加怪接管也要在
            //        "自己没有 victim" 时先嘲讽/远程拉（Pickup）；
            //     ② `stunned/rooted`：被控时核心自己处理，坦克的保命/嘲讽没有额外语义；
            //     ③ `坦/奶让位`：那道门本来就把所有坦克挡在 DPS 状态机外 —— 坦克图必须排在它之前。
            //   [2026-11-01 站长口径] **防护骑接进来了**：`CLASS_PALADIN && Spec::Protection`
            //   与惩戒骑的 `Spec::Retribution`（走 TickRetFsm）**并存但不混** —— 这里按
            //   "职业 + 专精"这一对判，`TankKindOf()` 再兜一次（Spec::Protection 战士/圣骑士同值）。
            //   mode != 5 ⇒ 原样落回 legacy（`TickPaladin` 对非惩戒直接返回 false）。
            // ==================================================================
            if ((bot->getClass() == CLASS_WARRIOR && m->spec == Spec::Protection)
                || (bot->getClass() == CLASS_DRUID && m->spec == Spec::Feral)
                || (bot->getClass() == CLASS_PALADIN && m->spec == Spec::Protection))
            {
                TankKind const tk = TankKindOf(ai, m);
                if (tk != TankKind::None)
                {
                    bool tankDerived = false;
                    DecisionMode const tankMode = ResolveMode(m, tankDerived);
                    if (tankMode == DecisionMode::Fsm)
                    {
                        m->mode = int(tankMode);
                        if (!m->modeLogged)
                        {
                            m->modeLogged = true;
                            sLog.outError("[DPSFSM-MODE] %s spec=%s mode=%d(%s) tank=1",
                                bot->GetName(), SpecName(m->spec), int(tankMode), DecisionModeName(tankMode));
                        }
                        // 坐姿兜底（与 DPS 侧同一条）：上一轮结束会坐下，而核心 CheckCast 第一关就是
                        //   SPELL_FAILED_NOT_STANDING。变熊/姿态切换本身不占 GCD，放这里无条件。
                        if (!bot->IsStandState())
                            bot->SetStandState(UNIT_STAND_STATE_STAND);
                        // 没有 victim：假人场景自己咬上去（与 DPS 侧**同一个入口**，不另造选目标逻辑）
                        if (!bot->GetVictim())
                            EngageScenarioTarget(ai);
                        ++m->tickCount;
                        Snapshot ts;
                        BuildSnapshot(ai, m, ts);
                        ai::dpsfsm::TickResult const tr = TickTankFsm(ai, m, ts);
                        ManaLogTick(m, bot);
                        switch (tr)
                        {
                            case ai::dpsfsm::TickResult::Acted:
                                return true;
                            case ai::dpsfsm::TickResult::Hold:
                                m->holdThisTick = true;
                                return true;
                            case ai::dpsfsm::TickResult::Decline:
                            default:
                                return false;
                        }
                    }
                }
            }

            // Detached preparation is serviced above role dispatch for every class.

            // [2026-10-29 诊断结论] 原来只认 IsInCombat()：本核心里"有目标但还没造成/受到伤害"不算战斗，
            //   于是远程 bot 永远不挥刀 -> 不进战斗 -> 状态机拒绝运行 -> 死锁（实测整场 incombat=0）。
            //   只要有可攻击目标就进来，由状态机自己放出第一发伤害技能来起战斗。
            // 假人场景：没有 victim 就自己咬上去（否则远程 bot 永远不造成伤害 ⇒ 不进战斗 ⇒ 死锁）
            //   [2026-11-01 站长口径·A] 再加一道"目标对不对"的守卫：引擎在 Decline 的 tick 里
            //   会把 victim 换成同场的另一只仿真 bot，一旦换错就再也回不来（实测 arcane 整轮 dps 326.8）。
            EnforceScenarioVictim(ai);
            if (!bot->GetVictim())
                EngageScenarioTarget(ai);

            if (!bot->IsInCombat() && !bot->GetVictim())
            {
                if (m->state != State::Idle)
                    m->state = State::Idle;
                NoteBail(bot, "no-victim");
                return false;
            }

            // 被控�?被打断到不能自己行动时，交回引擎（解控、逃跑、驱散都更重要）
            if (bot->hasUnitState(UNIT_STAT_STUNNED | UNIT_STAT_FLEEING | UNIT_STAT_CONFUSED))
            {
                NoteBail(bot, "stunned/rooted");
                return false;
            }

            // Tank and healer roles always remain on their production responsibility paths.
            if (PlayerbotAI::IsHeal(bot) || ai->IsTank(bot))
            {
                NoteBail(bot, PlayerbotAI::IsHeal(bot) ? "healer-role" : "tank-role");
                return false;
            }

            // 专精每 5 秒重判一次（**已在上面上移**，见"专精判定上移"注释：治疗分支必须排在门之前）

            // [2026-10-29 站长口径] 之前做的仇恨门不能因为状态机被绕过：
            //   门禁与 AttackAction 完全同一份实现（WaitingForTankThreat），不复制判断。
            // [2026-10-31 修] 假人场景**必须绕过**这道门：假人没有仇恨，`WaitingForTankThreat`
            //   会一直为真 ⇒ 状态机 return false、引擎的 AttackAction 也在等 ⇒ **互相推诿的死锁**。
            //   实测表现：bot 有目标、canattack=1、站 17.4 码，但 40 秒 0 施法 0 伤害（约 1/3 轮次）。
            // [2026-11-08 站长口径·收手] 门命中时**要真的停手**：停已有的本体挥砍 + 宠物攻击 +
            //   敌对读条，但**保留目标**（`SuspendOffense()`，见函数注释）；治疗/坦克/无坦克
            //   在 `WaitingForTankThreat()` 里已经排除，所以这里不会打断治疗友方动作。
            if (!dpsfsm::SkipEngine(bot->GetGUIDLow())
                && AttackAction::WaitingForTankThreat(ai, bot, bot->GetVictim()))
            {
                dpsfsm::SuspendOffense(bot);
                return false;
            }

            // [2026-11-19] Curator no-flare burst sits after the role/threat gates
            // and before the rotation: healers/tanks have already left, the tank
            // threat hold has already won, and flares (if any) kept the normal
            // flare target selection. When it fires this tick, the class rotation
            // simply gets the next available GCD.
            if (!healSpec && (TryCuratorBurst(ai, m) || TryPrinceBurst(ai, m, false)))
                return true;

            ++m->tickCount;
            if (bot->IsMoving())
                ++m->movTicks;

            // [2026-10-30] 覆盖率断言：一次运行里每只 bot 打一条"表外候选"日志（漏配立刻可见）
            if (dpspolicy::PPolicy const* covPol = dpspolicy::PolicyFor(bot->getClass(), m->spec))
                dpspolicy::LogCoverage(ai, m, bot, covPol);

            if (!m->modeLogged)
            {
                m->modeLogged = true;
                sLog.outError("[DPSFSM-MODE] %s spec=%s mode=fsm",
                    bot->GetName(), SpecName(m->spec));
            }

            if (hbDue)
            {
                // [2026-10-30] 心跳，10 秒一条；pol/eng/mov/melee 用于定位"白字平砍变少"。
                //   [2026-10-31 S1] pol 改为"这一轮是否走策略表"（mode=1/2/3）——原先是读 policy 布尔，
                //   现在只是 DecisionMode 的一个投影；字段名保持不变，避免打断既有解析脚本。
                sLog.outError("[DPSFSM-HB] %s spec=%s state=%s pol=%d incombat=%d target=%s hp=%.0f res=%.0f auras=%u dup=%u ticks=%u casts=%u eng=%u mov=%u melee=%u",
                    bot->GetName(), SpecName(m->spec), StateName(m->state),
                    0, bot->IsInCombat() ? 1 : 0,
                    bot->GetVictim() ? bot->GetVictim()->GetName() : "-", bot->GetHealthPercent(), bot->GetPowerPercent(),
                    bot->GetVictim() ? uint32(bot->GetVictim()->GetSpellAuraHolderMap().size()) : 0u,
                    m->dupDebuff, m->tickCount, m->castCount, m->engRuns, m->movTicks, bot->botMeleeHits);
            }

            // The production FSM is the sole decision engine; no mode-selected fallbacks.

            // [2026-11-02 站长口径] **战斗中维护（Upkeep）**：与脱战 Prep **同一张表**
            //   （`TickPrepCore(..., inCombat=true)`），只补"当前缺失/即将到期"的形态/盾/图腾/
            //   宠物/圣印/buff。优先级 = `救急 > 爆发 > Upkeep > 常规循环`（见 TickUpkeep 的注释）；
            //   放在**专精战斗图之前** ⇒ 先补再输出，且补不出来就 Decline 继续常规循环（绝不死循环）。
            //   战斗中施法权始终在状态机：这里放出来的技能本身就是状态机放的，不交回引擎。
            {
                // [2026-11-02 PERF] Upkeep 只需要 `bot/target/casting`，**不建完整快照**
                //   （BuildSnapshot 里最贵的是敌对扫描；这里每 tick 都跑，不能翻倍）。
                Snapshot us;
                us.bot = bot;
                us.target = bot->GetVictim();
                us.casting = bot->IsNonMeleeSpellCasted(false, false, true);
                us.gcd = bot->HasGCD(nullptr);
                ai::dpsfsm::TickResult const ur = TickUpkeep(ai, m, us);
                if (ur == ai::dpsfsm::TickResult::Acted)
                {
                    ManaLogTick(m, bot);
                    return true;
                }
            }

            // [2026-10-31 S2] mode=5：显式状态图。冰法（试点）+ 猎人三系（兽王/射击/生存）
            //   + [2026-10-31 站长口径] 奥法（蓝量驱动 + 3+3）
            //   + [2026-10-31 站长口径] 战士两系（武器/狂暴）+ 盗贼三系（刺杀/战斗/敏锐）。
            //   **防护战不在名单里**（防御另有职责，继续走 legacy 的空转早退路径）。
            //   其它专精还没有图 ⇒ 继续往下走手写处理器，行为与 legacy 相同。
            bool const warriorFsm = (m->spec == Spec::Arms || m->spec == Spec::Fury);
            bool const rogueFsm = (m->spec == Spec::Combat || m->spec == Spec::Assassination
                || m->spec == Spec::Subtlety);
            // [2026-11-01 站长口径] 术士**三系全部进图**：毁灭 → TickWarlockFsm()，
            //   痛苦 / 恶魔 → TickWarlockDotsFsm()（共用 TickWarlockFsmCore 的骨架）。
            //   mode=0/1/2/3/4 与 legacy `TickWarlock` **一个字节都不动**。
            bool const warlockFsm = (m->spec == Spec::Destruction
                || m->spec == Spec::Affliction || m->spec == Spec::Demonology);
            // [2026-11-01 站长口径] 火法接进 mode=5（第六张职业图）：`TickFireFsm`。
            //   mode=0/1/2/3/4 的火法照旧走 legacy `TickMage`，这条判断只影响 mode=5。
            bool const mageFsm = (m->spec == Spec::Frost || m->spec == Spec::Arcane
                || m->spec == Spec::Fire);
            // [2026-11-01 站长口径] 惩戒骑接进 mode=5（第七张职业图）：`TickRetFsm`。
            //   **只接 Retribution**：Protection 已经在**上面的坦克派发**里接管（防骑）、
            //   Holy 走治疗派发（神圣骑），这里都不碰；mode=0/1/2/3/4 的惩戒照旧走
            //   legacy `TickPaladin`，行为不变。
            bool const retFsm = (m->spec == Spec::Retribution);
            // [2026-11-01 站长口径] 萨满接进 mode=5（第八张职业图）：`TickShamanFsm`。
            //   **元素 / 增强**进图；**恢复（Restoration）不做 DPS**（治疗以后单独做）⇒ 不进图，
            //   继续走 legacy `TickShaman`（在那里保持原有行为）。mode=0/1/2/3/4 的萨满也不变。
            bool const shamanFsm = (m->spec == Spec::Elemental || m->spec == Spec::Enhancement);
            // [2026-11-01 站长口径] 暗牧接进 mode=5（第九张职业图）：`TickShadowFsm`。
            //   **只接 Shadow**：戒律/神圣是治疗，mode=5 时已经在**上面的治疗派发**里被
            //   `healSpec` 拦下并走 `TickHealFsm`（戒律牧自 2026-11-05 起有自己的
            //   `kHealPriestDisc`），根本到不了这里；只有 mode≠5 时才落回 legacy `TickPriest`。
            //   这张图不是优先级表，是 GCD 时间轮（详见 TickShadowFsm 上面的注释）。
            bool const priestFsm = (m->spec == Spec::Shadow);
            // [2026-11-01 站长口径] 德鲁伊接进 mode=5（第十张职业图）：野性 + 平衡。
            //   恢复（Restoration）**也选进来**，但 `TickDruidFsm` 第一行就 Decline ——
            //   这样 mode=5 的恢复德不会被 legacy `TickDruid` 的平衡循环误接管；
            //   mode=0/1/2/3/4 的德鲁伊照旧走 legacy，一个字节不动。
            bool const druidFsm = (m->spec == Spec::Feral || m->spec == Spec::Balance
                || m->spec == Spec::Restoration);
            if ((mageFsm || IsHunterSpec(m->spec) || warriorFsm || rogueFsm || warlockFsm || retFsm
                    || shamanFsm || priestFsm || druidFsm))
            {
                // [2026-11-01 站长口径] **坐姿是通用事故，不是某个专精的私事**：
                //   假人连跑时上一轮结束 bot 会坐下回蓝/休息，而 SimScenario 只重置血/蓝/能量、
                //   不管站姿 ⇒ 下一轮核心 `Spell::CheckCast` 第一条就判
                //   `SPELL_FAILED_NOT_STANDING(65)` ⇒ **整轮 0 施法 0 伤害**（实测 balance 每批
                //   第 2 轮必现，诊断行里 `res=65`）。德鲁伊两条路径上原来各补过一次，现在提到这里，
                //   进各专精之前统一做（站姿/躺姿才调，站着不调 —— 不产生多余的 SetStandState）。
                //   站起来不是施法、不占 GCD，所以放在 BuildSnapshot 之前，无条件。
                if (!bot->IsStandState())
                    bot->SetStandState(UNIT_STAND_STATE_STAND);

                Snapshot s;
                BuildSnapshot(ai, m, s);
                // [2026-11-02 PERF] ④ **快速返回**：扫描已经拿到结论（附近一个活着的敌对都没有、
                //   自己也没有 victim）⇒ 立刻 Decline，不再往每个专精的候选表里逐项做
                //   射程/冷却/资源检查（那些检查每 tick 要做几十次 SpellId + HasGCD 查询）。
                //   只在这个"确定没事可做"的局面下早退，任何有目标的局面行为不变。
                if (!s.target && s.pack30 <= 0)
                {
                    NoteBail(bot, "no-hostiles");
                    return false;
                }
                if (TryEncounterAddAoe(ai, m, s))
                {
                    ManaLogTick(m, bot);
                    return true;
                }
                if (curatorBurnPhase || (s.target && s.target->GetMapId() == 532
                    && (s.target->GetEntry() == 15688 || s.target->GetEntry() == 17248)))
                    s.pack10 = s.pack30 = s.engaged10 = s.engaged30 = 1;
                // Priority target arbitration already ran before casting/GCD gates.
                // [2026-10-31 站长口径] 三态返回：Acted=我出手了；Hold=我有意空着（引擎也别插）；
                //   Decline=我不处理，交回引擎（走位/追击/开怪/喝水）。
                //   改成 if/else 链而不是嵌套三元：专精越加越多，三元的括号已经很难数
                //   （行为与原来的三元完全一致，逐个专精对应不变）。
                ai::dpsfsm::TickResult fsmResult = ai::dpsfsm::TickResult::Decline;
                if (m->spec == Spec::Frost)
                    fsmResult = TickFrostFsm(ai, m, s);
                else if (m->spec == Spec::Arcane)
                    fsmResult = TickArcaneFsm(ai, m, s);
                else if (m->spec == Spec::Fire)
                    fsmResult = TickFireFsm(ai, m, s);
                else if (IsHunterSpec(m->spec))
                    fsmResult = TickHunterFsm(ai, m, s);
                else if (warriorFsm)
                    fsmResult = TickWarriorFsm(ai, m, s);
                else if (rogueFsm)
                    fsmResult = TickRogueFsm(ai, m, s);
                else if (retFsm)
                    fsmResult = TickRetFsm(ai, m, s);
                else if (shamanFsm)
                    fsmResult = TickShamanFsm(ai, m, s);
                else if (priestFsm)
                    fsmResult = TickShadowFsm(ai, m, s);
                else if (druidFsm)
                    fsmResult = TickDruidFsm(ai, m, s);
                else
                    fsmResult = (m->spec == Spec::Destruction)
                        ? TickWarlockFsm(ai, m, s) : TickWarlockDotsFsm(ai, m, s);
                // [2026-10-31 站长口径] 状态机本 tick 结束时结一次耗蓝账（10 秒节流，不每 tick 刷屏）
                ManaLogTick(m, bot);
                // [2026-11-01 站长口径] **Hold 的通用兜底（在派发层统一做，不再指望每个专精自己判）**：
                //   只有 GCD 真被锁（`s.casting` 或 GCD 未转好）或专精**显式登记**了"有意等"
                //   （`HoldWait()`）时 Hold 才成立；其余一律降级 Decline —— 让引擎继续走位/喝水/魔杖。
                //   病根：一拍什么都放不出就 Hold ⇒ 引擎整 tick 被挡死（`skipEngine = fsmOwns &&
                //   DidCastThisTick`，Hold 也算"占了这一手"）⇒ 实测暗牧/平衡出现整轮 45 秒
                //   0 施法 0 伤害，而 victim/距离/蓝量全部正常。
                //   `hold_strict=0` 可回滚到旧行为（A/B 用，默认 1）。
                if (fsmResult == ai::dpsfsm::TickResult::Hold && !GcdLocked(s) && !m->holdIntent
                    && TP(m, "hold_strict", 1.0) >= 1.0)
                    fsmResult = ai::dpsfsm::TickResult::Decline;
                switch (fsmResult)
                {
                    case ai::dpsfsm::TickResult::Acted:
                        return true;
                    case ai::dpsfsm::TickResult::Hold:
                        m->holdThisTick = true;
                        return true;
                    case ai::dpsfsm::TickResult::Decline:
                    default:
                        return false;
                }
            }

            if (m->flags.insert("unimplemented logged").second)
                sLog.outError("[DPSFSM] %s 职业/专精 %s 无 FSM 派发，交回通用引擎",
                    bot->GetName(), SpecName(m->spec));
            return false;
        }

    // [2026-11-01 站长口径] Tick() 的对外语义（见本函数上面的长注释）：
    //   返回值 = "这一 tick 谁占着**施法闸门**"，不等于"我放了技能"（后者是 DidCastThisTick）。
    // [2026-11-02 站长口径] 最近 2 秒内有没有 bot 处于战斗：给"战斗内更密更新"用。O(1)。
    bool RecentCombatBot()
    {
        uint32 const last = s_lastCombatMs.load();
        if (!last)
            return false;
        uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
        return WorldTimer::getMSTimeDiff(last, now) < 2000;
    }

    bool Tick(PlayerbotAI* ai)
    {
        // [2026-11-02 PERF] **调度间隔**：先记"上一次被调用到现在过了多久"，
        //   这是并发下的真实延迟（世界线程轮不到你时，这里会立刻变大）。
        {
            uint32 const callNow = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            Player* cb = (ai ? ai->GetBot() : nullptr);
            BotMem* gm = cb ? Mem(cb->GetGUIDLow()) : nullptr;
            if (gm)
            {
                if (gm->perfLastCallMs)
                {
                    uint32 const gap = WorldTimer::getMSTimeDiff(gm->perfLastCallMs, callNow);
                    gm->perfGapSum += gap;
                    if (gap > gm->perfGapMax)
                        gm->perfGapMax = gap;
                    ++gm->perfGapCount;
                }
                gm->perfLastCallMs = callNow;
            }
        }
        // [2026-11-02 PERF] 决策耗时用 steady_clock（毫秒级 getMSTime 量不出微秒口径）
        auto const perfT0 = std::chrono::steady_clock::now();
        bool const handled = [&]()
        {
            BotMem* origin = ai && ai->GetBot() ? Mem(ai->GetBot()->GetGUIDLow()) : nullptr;
            bool const previous = origin && origin->insideFsm;
            if (origin) origin->insideFsm = true;
            struct RestoreOrigin
            {
                BotMem* mem;
                bool previous;
                ~RestoreOrigin() { if (mem) mem->insideFsm = previous; }
            } restore{origin, previous};
            return TickInner(ai);
        }();
        if (!ai || !ai->GetBot())
            return handled;

        Player* bot = ai->GetBot();
        uint32 const guid = bot->GetGUIDLow();
        BotMem* m = Mem(guid);

        // ---- [2026-11-02 PERF] 度量：每个 bot 每 30 秒一条 ----
        //   `avg_us` 只统计**过了闸门**的真决策（读条/GCD/节流早退不计，否则会被稀释成个位数）；
        //   `scans` = 这只 bot 实际发动的扫描次数（= 抢到共享刷新权 + 回退自扫），
        //   用它和 `decisions` 的比值直接看出"共享扫描有没有真的把扫描摊薄"。
        if (m->decisionThisTick)
        {
            long long const us = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - perfT0).count();
            m->perfSumUs += uint64(us);
            if (uint32(us) > m->perfMaxUs)
                m->perfMaxUs = uint32(us);
            ++m->perfDecisions;
            m->decisionThisTick = false;
        }
        {
            uint32 const perfNow = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            if (!m->perfLogAt)
                m->perfLogAt = perfNow;
            else if (WorldTimer::getMSTimeDiff(m->perfLogAt, perfNow) >= 30000)
            {
                uint32 const avg = m->perfDecisions ? uint32(m->perfSumUs / m->perfDecisions) : 0;
                uint32 const gapAvg = m->perfGapCount ? uint32(m->perfGapSum / m->perfGapCount) : 0;
                sLog.outError("[DPSFSM-PERF] %s avg_us=%u max_us=%u scans=%u decisions=%u gap_avg_ms=%u gap_max_ms=%u",
                    bot->GetName(), avg, m->perfMaxUs, m->perfScans, m->perfDecisions, gapAvg, m->perfGapMax);
                m->perfLogAt = perfNow;
                m->perfSumUs = 0;
                m->perfMaxUs = 0;
                m->perfDecisions = 0;
                m->perfScans = 0;
                m->perfGapSum = 0;
                m->perfGapMax = 0;
                m->perfGapCount = 0;
            }
        }

        bool derived = false;
        DecisionMode const mode = ResolveMode(m, derived);
        m->mode = int(mode);

        bool const inCombat = bot->IsInCombat() || bot->GetVictim();
        if (inCombat)
            s_lastCombatMs.store(WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1);
        bool const fsmCast = DidCastThisTick(guid);
        bool const scenario = SkipEngine(guid);

        bool owns = false;
        if (mode == DecisionMode::Fsm)
        {
            // 死/不在世界/被关掉的 bot：状态机自己都不跑，闸门必须放开（否则引擎也动不了）
            bool const eligible = bot->IsInWorld() && bot->IsAlive();
            if (eligible && (inCombat || m->emergencyVanished || m->emergencyFeignSpell
                || !m->emergencyBlindTarget.IsEmpty()))
                owns = true;
            else
                owns = (handled && scenario) || (eligible && m->openingHoldThisTick);
        }
        else
        {
            // mode=0~4：与 dd09509d 之前完全一致（副本里 SkipEngine 恒假 ⇒ 引擎全权）
            owns = handled && scenario;
        }

        // [2026-11-03] 诊断 mode=5 在副本战斗中是否无条件压过通用策略引擎。
        if (mode == DecisionMode::Fsm && inCombat)
        {
            uint32 const ownNow = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            if (!m->lastOwnDiag || WorldTimer::getMSTimeDiff(m->lastOwnDiag, ownNow) >= 10000)
            {
                m->lastOwnDiag = ownNow;
            sLog.outError("[DPSFSM-OWN] %s map=%u dungeon=%d handled=%d fsmCast=%d scenario=%d owns=%d fixedCombatGate=1 victim=%s",
                    bot->GetName(), bot->GetMapId(), bot->GetMap() && bot->GetMap()->IsDungeon() ? 1 : 0,
                    handled ? 1 : 0, fsmCast ? 1 : 0, scenario ? 1 : 0, owns ? 1 : 0,
                    bot->GetVictim() ? bot->GetVictim()->GetName() : "-");
            }
        }

        // [FSM-CAST] 只给 mode=5 出账：mode=0~4 与 legacy 连日志都不许多一条
        if (mode == DecisionMode::Fsm)
            NoteOwnCastTick(ai, m, owns, fsmCast, inCombat);
        return owns;
    }
    }
}
