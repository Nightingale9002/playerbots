#include "playerbot/BossOpening.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/TargetRulePolicy.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/encounters/vexallus/vexallus.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"

#include "playerbot/playerbot.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "PossibleAttackTargetsValue.h"
#include "playerbot/strategy/DpsFsmPolicy.h"
#include "playerbot/EncounterAddRange.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/PartyControl.h"
#include "playerbot/EncounterSpread.h"
#include "PossibleTargetsValue.h"

#include "playerbot/ServerFacade.h"
#include "playerbot/WorldPosition.h"
#include "playerbot/CombatControl.h"
#include "AI/BaseAI/UnitAI.h"
#include "playerbot/strategy/actions/MovementActions.h"
#include "Spells/SpellMgr.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "AttackersValue.h"
#include "RtiTargetValue.h"
#include "CcTargetValue.h"
#include "EnemyPlayerValue.h"
#include "ThreatValues.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace ai;
using namespace MaNGOS;

// ===========================================================================
// **人工优先级表**（数据优先于一切启发式）。
//
// 表：`tbccharacters.ai_playerbot_priority_target`
//   entry / priority / source / reason / ignore_mode
//
// [2026-12-11 站长口径] **prio 只是手动标注的参数，和怪有什么技能没有关系**：
//   · 它是"优先级 + 标识符"：数字越大，击杀顺位越靠前（与 `ThreatTier()` 同序）；
//     同时标记这只怪归哪一类处理 —— 控制资格
//     （`PossibleAttackTargetsValue::IsControlEligible()`：priority 3/4 = 可开控）也读它。
//   · 0 = 不在表里，走默认启发式。旧的"1..5 各代表哪种战术"档位表已删除（追溯看 git 历史）。
//   · **不从怪物技能、模板或运行期观察反推 prio**；要改就人工改表（`.bot prio` 或 SQL）。
//
//
// 刷新：每 kPriorityRefreshSeconds 秒重读一次 ⇒ 改数据不用重启（与 BossStrategyHook 同范式）。
//   多地图线程会同时调到这里 ⇒ 用 mutex；读路径走 thread_local 缓存，避免每 tick 抢锁。
// 缺表 / 查询失败：保留最后成功快照；首次没有快照时按默认规则。旧库缺列按 0 读取。
// ===========================================================================
namespace
{
    const uint32 kPriorityRefreshSeconds = 300;

    std::mutex priorityMutex;
    std::map<uint32, int32> priorityByEntry;   // entry -> 表里的 priority（越大越靠前）
    std::map<uint32, targetpolicy::IgnoreMode> ignoreByEntry;
    time_t priorityLoadedAt = 0;
    bool priorityLoadTried = false;

    // 怪名只用于 [PRIO-CHANGE] 日志。
    std::string PriorityCreatureName(uint32 entry)
    {
        CreatureInfo const* info = ObjectMgr::GetCreatureTemplate(entry);
        if (!info || !info->Name || !info->Name[0])
            return "?";
        return info->Name;
    }

    void LoadPriorityTargets()
    {
        // 调用方已判过"该刷新了"；这里只保证串行执行
        std::scoped_lock lock(priorityMutex);

        time_t const now = time(nullptr);
        if (priorityLoadTried && now - priorityLoadedAt < time_t(kPriorityRefreshSeconds)) return;
        priorityLoadedAt = now;
        priorityLoadTried = true;

        // Aggregate always returns a row: distinguish missing/legacy schema from query failure.
        // [2026-12-06 站长口径] 旧的 `no_threat_wait` / `attack_unengaged` 列已并入 `ignore_mode`
        //   的 Threat(4) / Combat(8) 位（见 `20261206_ignore_threat_unify.sql`），代码不再读取旧列。
        auto schema = CharacterDatabase.Query(
            "SELECT COUNT(*),COALESCE(SUM(column_name='ignore_mode'),0) "
            "FROM information_schema.columns WHERE table_schema=DATABASE() "
            "AND table_name='ai_playerbot_priority_target'");
        if (!schema || !schema->Fetch()[0].GetUInt32()) return; // retain the last good snapshot
        std::string sql = "SELECT entry,priority,";
        sql += schema->Fetch()[1].GetUInt32() ? "ignore_mode" : "0";
        sql += " FROM ai_playerbot_priority_target UNION ALL SELECT 0,0,0";
        auto results = CharacterDatabase.Query(sql.c_str());
        if (!results)
            return;

        std::map<uint32, int32> loaded;
        std::map<uint32, targetpolicy::IgnoreMode> loadedIgnore;
        do
        {
            Field* fields = results->Fetch();
            uint32 entry = fields[0].GetUInt32();
            int32 priority = fields[1].GetInt32();
            if (priority == 6) priority = 5;   // retired rank, kept as rank 5
            if (!entry) continue; // successful empty table sentinel
            uint32 ignore = fields[2].GetUInt32();
            // Keep the old admission on databases awaiting migration.
            if (priority == -1 || priority == -2)
                ignore = std::max(ignore, uint32(-priority));
            if ((!targetpolicy::ValidPriority(priority) && priority != -1 && priority != -2)
                || !targetpolicy::ValidIgnore(ignore))
            {
                sLog.outError("[PRIO-DB] invalid rule entry=%u; keeping previous snapshot", entry);
                return;
            }
            loaded[entry] = std::max(0, priority);
            if (ignore)
                loadedIgnore[entry] = targetpolicy::FromStorage(ignore);
        } while (results->NextRow());

        // [站长口径 2026-10-18] "应该给每个变化加日志"：人工表每次增 / 改 / 删都单独记一行
        //   （首次加载会把整张表当"0 -> 新值"记一遍，之后只有真变了才记）。
        for (std::map<uint32, int32>::const_iterator i = loaded.begin(); i != loaded.end(); ++i)
        {
            int32 old = 0;
            auto prev = priorityByEntry.find(i->first);
            if (prev != priorityByEntry.end())
                old = prev->second;

            if (old != i->second)
                sLog.outString("[PRIO-CHANGE] entry=%u name=%s old=%d -> new=%d source=table",
                    i->first, PriorityCreatureName(i->first).c_str(), old, i->second);
        }

        for (std::map<uint32, int32>::const_iterator i = priorityByEntry.begin(); i != priorityByEntry.end(); ++i)
        {
            if (loaded.find(i->first) == loaded.end())
                sLog.outString("[PRIO-CHANGE] entry=%u name=%s old=%d -> new=0 source=table(removed)",
                    i->first, PriorityCreatureName(i->first).c_str(), i->second);
        }

        for (auto const& rule : loadedIgnore)
            if (ignoreByEntry.find(rule.first) == ignoreByEntry.end() || ignoreByEntry[rule.first] != rule.second)
                sLog.outString("[PRIO-IGNORE] entry=%u mask=%u", rule.first, unsigned(rule.second));
        for (auto const& rule : ignoreByEntry)
            if (loadedIgnore.find(rule.first) == loadedIgnore.end())
                sLog.outString("[PRIO-IGNORE] entry=%u mask=0 source=table(removed)", rule.first);
        priorityByEntry.swap(loaded);
        ignoreByEntry.swap(loadedIgnore);
        sLog.outError("[priority] loaded %u entries", (uint32)priorityByEntry.size());
    }

    // A target without a configured kill priority has rank 0.
    int32 PriorityTargetRank(Unit* target)
    {
        if (!target)
            return 0;

        Creature* creature = dynamic_cast<Creature*>(target);
        if (!creature || !creature->GetCreatureInfo())
            return 0;

        const uint32 entry = creature->GetEntry();

        LoadPriorityTargets();
        std::scoped_lock lock(priorityMutex);
        auto found = priorityByEntry.find(entry);
        return found == priorityByEntry.end() ? 0 : found->second;
    }

    bool HasMigratedPriority(uint32 entry)
    {
        // An edit must not erase an old negative rule if the refresh failed
        // or the database has only just been migrated.
        auto result = CharacterDatabase.PQuery(
            "SELECT COALESCE(MIN(priority),0) FROM ai_playerbot_priority_target WHERE entry=%u", entry);
        return result && result->Fetch()[0].GetInt32() >= 0;
    }
}

// Publish target-rule edits only after the character DB accepts them.
bool PossibleAttackTargetsValue::SetPriorityRank(uint32 entry, int32 priority, char const* source)
{
    if (!entry || !targetpolicy::ValidPriority(priority))
        return false;

    char const* src = (source && *source) ? source : "gm";

    LoadPriorityTargets();
    std::scoped_lock lock(priorityMutex);
    auto const found = priorityByEntry.find(entry);
    int32 const oldPriority = found == priorityByEntry.end() ? 0 : found->second;
    if (!HasMigratedPriority(entry))
    {
        sLog.outError("[PRIO-DB] ignore_mode migration required before changing legacy entry=%u", entry);
        return false;
    }
    std::string escapedSource = src;
    CharacterDatabase.escape_string(escapedSource);
    bool const persisted = priority == 0
        ? CharacterDatabase.DirectPExecute("UPDATE ai_playerbot_priority_target SET priority=0 WHERE entry=%u", entry)
        : CharacterDatabase.DirectPExecute(
            "INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason) "
            "VALUES (%u,%d,'%s','GM .bot prio') ON DUPLICATE KEY UPDATE priority=VALUES(priority),source=VALUES(source)",
            entry,priority,escapedSource.c_str());
    if (!persisted) return false;

    if (priority)
        priorityByEntry[entry] = priority;
    else
        priorityByEntry.erase(entry);

    sLog.outString("[PRIO-CHANGE] entry=%u name=%s old=%d -> new=%d source=%s",
        entry, PriorityCreatureName(entry).c_str(), oldPriority, priority, src);

    return true;
}

bool PossibleAttackTargetsValue::SetIgnoreMode(uint32 entry, targetpolicy::IgnoreMode ignore)
{
    if (!entry || !targetpolicy::ValidIgnore(unsigned(ignore)))
        return false;

    LoadPriorityTargets();
    std::scoped_lock lock(priorityMutex);
    if (!HasMigratedPriority(entry))
        return false;
    bool const persisted = CharacterDatabase.DirectPExecute(
        "INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode) "
        "VALUES (%u,0,'gm','GM .bot ignore',%u) ON DUPLICATE KEY UPDATE "
        "ignore_mode=VALUES(ignore_mode)", entry, targetpolicy::ToStorage(ignore));
    if (!persisted)
        return false;

    if (ignore == targetpolicy::IgnoreMode::None)
        ignoreByEntry.erase(entry);
    else
        ignoreByEntry[entry] = ignore;
    return true;
}

std::list<ObjectGuid> PossibleAttackTargetsValue::Calculate()
{
    std::list<ObjectGuid> result;
    if (ai->AllowActivity(ALL_ACTIVITY))
    {
        if (bot->IsInWorld() && !bot->IsBeingTeleported())
        {
            // Check if we only need one possible attack target
            bool getOne = false;
            if (!qualifier.empty())
            {
                getOne = stoi(qualifier);
            }

            if (getOne)
            {
                // Try to get one possible attack target
                result = AI_VALUE2(std::list<ObjectGuid>, "attackers", 1);
                RemoveNonThreating(result, getOne);
            }

            // If the one possible attack target failed, retry with multiple attackers
            if (result.empty())
            {
                result = AI_VALUE(std::list<ObjectGuid>, "attackers");
                RemoveNonThreating(result, getOne);

                // [aggro 2026-10-17 站长口径] 排序放在**迭代结束之后**，用快照排序。
                //   为什么不能在 RemoveNonThreating 里边选边算：那两个判据里 IsHealerCaster() 依赖
                //   "此刻在读什么条"，在迭代过程中调用会改变它自己的判定条件（读同一个值有副作用）；
                //   而且 AttackersValue 内部用的是 `std::set<Unit*>`（**按指针地址排序**），
                //   候选顺序本来就跟威胁无关 —— 所以"同优先级"其实是随机顺序。
                RankCandidates(result);
            }

            // [2026-12-04] 副本自动推进废弃：不再按路线波次过滤目标。
        }
    }

	return result;
}

// [aggro 2026-10-17 站长口径] 候选排序：骷髅标记 > 高威胁技能怪 > 正在交战 > 可打断施法者 > 治疗施法中.
//   同级再按 近战怪 > 距离近 > 仇恨高。残血**不作为主判据**（站长指出的"一直残血优先"问题），
//   只在最后一级、且同级条件全部相同时才用。
void PossibleAttackTargetsValue::RankCandidates(std::list<ObjectGuid>& targets)
{
    if (targets.size() < 2)
        return;

    std::vector<Unit*> units;
    units.reserve(targets.size());

    for (const ObjectGuid& guid : targets)
    {
        if (Unit* unit = ai->GetUnit(guid))
            units.push_back(unit);
    }

    // 先一次性算好判据（避免比较器里重复做贵的判定）
    struct Ranked
    {
        Unit* unit;
        bool melee;
        float distance;
    };

    std::vector<Ranked> ranked;
    ranked.reserve(units.size());

    for (Unit* unit : units)
    {
        Ranked entry;
        entry.unit = unit;
        entry.melee = PossibleAttackTargetsValue::IsMeleeAttacker(unit);
        entry.distance = bot->GetDistance(unit, true, DIST_CALC_COMBAT_REACH);
        ranked.push_back(entry);
    }

    std::stable_sort(ranked.begin(), ranked.end(), [bot = this->bot](const Ranked& a, const Ranked& b)
    {
        int const priority = PossibleAttackTargetsValue::CompareFocusPriority(a.unit, b.unit, bot);
        if (priority) return priority > 0;

        if (a.melee != b.melee)
            return a.melee;

        return a.distance < b.distance;
    });

    targets.clear();
    for (const Ranked& entry : ranked)
        targets.push_back(entry.unit->GetObjectGuid());
}

namespace
{
    // [pull 2026-10-18 站长口径] 坦克开怪目标的路网校验缓存。
    //   navmesh 寻路不便宜，而 GrindTargetValue / AttackAnythingAction / InvalidTargetValue / TankTargetValue
    //   都会问"这只怪走不走得到"，所以：
    //     * 同一个 (bot, target) 的结果缓存 N 秒（可达 30s / 不可达 10s）；
    //     * 每线程每秒最多做 kPullPathChecksPerSecond 次寻路，超了直接返回"可达"（真正拦住"另一层"的是
    //       便宜判据 |Δz|，路网校验只是补刀）；
    //     * 用 thread_local，避免给地图线程加锁。
    const float kPullPathReachTolerance = 5.0f;
    const uint32 kPullPathCacheReachableSeconds = 30;
    const uint32 kPullPathCacheUnreachableSeconds = 10;
    const uint32 kPullPathChecksPerSecond = 40;
    const size_t kPullPathCacheMaxEntries = 4096;

    // [aggro 2026-10-17 站长口径] "这只怪是高威胁怪"的记忆时长：一个怪施放过高威胁技能后，
    //   在这么久之内一直按高威胁对待（避免"读条才高威胁、读完就变回普通怪"的目标抖动）。
    const uint32 kHighThreatMemorySeconds = 120;

    struct PullPathCacheEntry
    {
        time_t expire;
        bool reachable;
    };

    thread_local std::map<std::pair<uint64, uint64>, PullPathCacheEntry> pullPathCache;
    thread_local time_t pullPathCacheSecond = 0;
    thread_local uint32 pullPathChecksThisSecond = 0;

    bool HasNavMeshPathTo(Unit* target, Player* bot)
    {
        const uint64 botGuid = bot->GetObjectGuid().GetRawValue();
        const uint64 targetGuid = target->GetObjectGuid().GetRawValue();
        const time_t now = time(nullptr);

        auto cached = pullPathCache.find(std::make_pair(botGuid, targetGuid));
        if (cached != pullPathCache.end() && cached->second.expire > now)
            return cached->second.reachable;

        if (pullPathCacheSecond != now)
        {
            pullPathCacheSecond = now;
            pullPathChecksThisSecond = 0;
        }

        if (pullPathChecksThisSecond >= kPullPathChecksPerSecond)
            return true;

        ++pullPathChecksThisSecond;

        // 单次寻路：getPathStepFrom 只做一次 pathfinder->calculate（canPathTo 最多做 40 次尝试，这里不用）。
        const WorldPosition targetPos(target);
        const std::vector<WorldPosition> path = targetPos.getPathStepFrom(WorldPosition(bot), bot);

        bool reachable = false;
        if (!path.empty())
        {
            const WorldPosition& end = path.back();
            reachable = end.sqDistance2d(targetPos) <= kPullPathReachTolerance * kPullPathReachTolerance &&
                        fabs(end.getZ() - targetPos.getZ()) <= kPullPathReachTolerance;
        }

        if (pullPathCache.size() > kPullPathCacheMaxEntries)
            pullPathCache.clear();

        PullPathCacheEntry entry;
        entry.reachable = reachable;
        entry.expire = now + (reachable ? kPullPathCacheReachableSeconds : kPullPathCacheUnreachableSeconds);
        pullPathCache[std::make_pair(botGuid, targetGuid)] = entry;

        return reachable;
    }
}

// [pull 2026-10-18 站长口径] 坦克开怪目标"同一层 + 可达"判据：
//   多楼层副本（卡拉赞 / 黑石深渊 / 厄运之槌）里"看得见但其实是另一层"的怪以前会被选中，
//   坦克就直奔过去（路径断了也照跑），路上打它的怪也不管。
bool PossibleAttackTargetsValue::CanReachTarget(Unit* target, Player* bot, bool requireLos)
{
    if (!target || !bot || !bot->IsInWorld() || !target->IsInWorld())
        return false;

    // 不同地图 / 不同副本实例一定不可达
    if (bot->GetMapId() != target->GetMapId() || bot->GetMap() != target->GetMap())
        return false;

    // 主判据（便宜）：层高差超过"同层"阈值 ⇒ 一定是别的层，直接不当开怪目标（阈值 0 = 关）
    const float zDelta = fabs(bot->GetPositionZ() - target->GetPositionZ());
    if (sPlayerbotAIConfig.pullSameLevelZDistance > 0.0f && zDelta > sPlayerbotAIConfig.pullSameLevelZDistance)
        return false;

    // 次判据（便宜）：选新开怪目标时要求有 LOS（远处被墙挡着的怪不选；requireLos=false 时不看，避免
    //   战斗中因为暂时被柱子挡住就丢掉已经拉住的目标）
    const bool inLos = bot->IsWithinLOSInMap(target, true);
    if (requireLos && !inLos)
        return false;

    // 三判据（贵，带缓存 + 限流）：同层但离得远（或没 LOS 但要走过去）⇒ 确认真的走得通
    if (inLos && sServerFacade.GetDistance2d(bot, target) <= sPlayerbotAIConfig.pullPathCheckDistance)
        return true;

    return HasNavMeshPathTo(target, bot);
}

// [aggro 2026-10-17 站长口径] 共享的"交战"判定。放在这里（而不是各自策略里）是为了让
//   坦克链（TankTargetValue → FindTargetForTankStrategy）与 DPS 链（DpsTargetValue →
//   FindLeastHpTargetStrategy）用**同一套**口径，不会再出现"两边排序规则不一样"。
//
// 为什么需要它：AttackersValue 内部用的是 `std::set<Unit*>`（按**指针地址**排序！），
//   而 PossibleAttackTargetsValue::RemoveNonThreating(getOne) 直接取第一个命中项
//   ⇒ 候选顺序实际上是随机的。表现就是站长说的"对每一个攻击其他人的怪是同优先级的"。
bool PossibleAttackTargetsValue::IsEngagedAttacker(Unit* target, Player* bot)
{
    if (!target || !bot || !target->IsInWorld())
        return false;

    if (target->IsInCombat())
        return true;

    Unit* victim = target->GetVictim();
    if (!victim)
        return false;

    if (victim == bot)
        return true;

    if (Player* victimPlayer = dynamic_cast<Player*>(victim))
        return (victimPlayer == bot) || bot->IsInGroup(victimPlayer);

    // 非玩家受害者：它正在打的是友方单位（宠物/守护者/图腾/友军 NPC）⇒ 也算"在打我们这边"
    return !sServerFacade.IsHostileTo(bot, victim);
}

bool PossibleAttackTargetsValue::IsEngagedFocusSummon(Unit* target, Player* bot)
{
    if (!IsFocusEligible(target, bot)) return false;
    ObjectGuid const spawner = target->GetSpawnerGuid();
    if (!spawner.IsCreature()) return false;

    Map* map = bot->GetMap();
    if ((!map->IsDungeon() && !map->IsRaid()) || !target->IsInMap(bot)) return false;
    if (!IsSkullMarked(target, bot) && ThreatTier(target, bot) <= 0) return false;
    return partypos::EngagedByParty(bot, map->GetCreature(spawner));
}

// [aggro 2026-10-17 站长口径] 门禁只对"副本/团本 + 非坦克 + 队里有活着的坦克"生效。
//   野外、纯机器人小队（没坦克）、坦克自己（自己就是坦克）一律不限制 —— 与
//   AttackAction::IsWaitingForTankThreat() 和 WaitForAttackStrategy::ShouldWait() 的口径一致。
bool PossibleAttackTargetsValue::IsInstanceTankGateActive() const
{
    if (!bot || !bot->IsInWorld() || !bot->GetMap())
        return false;

    if (!bot->GetMap()->IsDungeon() && !bot->GetMap()->IsRaid())
        return false;

    if (ai->IsTank(bot))
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return false;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (member && member != bot && sServerFacade.IsAlive(member) && ai->IsTank(member))
            return true;
    }

    return false;
}

bool PossibleAttackTargetsValue::IsAllowedForNonTank(Unit* target) const
{
    if (!target)
        return false;
    if (!AttackAction::ShouldControlThreat(ai, bot, target)) return true;

    // 坦克已经上过仇恨 ⇒ 可以打（这是"集火坦克的目标"）
    if (ThreatValue::GetTankThreat(ai, target) > 0)
        return true;

    // 它正在打队伍成员（含自己）⇒ 可以还手。这不是"开新怪"。
    if (IsEngagedAttacker(target, bot))
        return true;

    sLog.outError("[threat] %s: candidate dropped, tank has no threat on %s yet",
        bot->GetName(), target->GetName());
    return false;
}

// [aggro 2026-10-17 站长口径] 高威胁技能的统一判据。站长口径原话：
//   "实际上更应该强调的是高威胁技能，比如加血，击晕，召唤等，其中有些是可以打断的，
//    我们可以用'有高威胁技能'作为高威胁怪物的判断规则。"
//   ⇒ 判据是"**这个怪会不会**这类技能"，但要能在运行时观测到 —— 见 HasHighThreatAbility()。
bool PossibleAttackTargetsValue::IsHighThreatSpell(uint32 spellId)
{
    if (!spellId)
        return false;

    SpellEntry const* spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
    if (!spellInfo)
        return false;

    for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        switch (spellInfo->Effect[i])
        {
            // 治疗：不打掉它，其它目标都打不死
            case SPELL_EFFECT_HEAL:
            case SPELL_EFFECT_HEAL_MAX_HEALTH:
            case SPELL_EFFECT_HEAL_MECHANICAL:
            case SPELL_EFFECT_HEAL_PCT:
            case SPELL_EFFECT_HEALTH_LEECH:
            // 召唤：多打少
            case SPELL_EFFECT_SUMMON:
            case SPELL_EFFECT_SUMMON_PET:
            case SPELL_EFFECT_SUMMON_DEAD_PET:
            // 击晕 / 定身 / 恐惧 / 沉默 / 高额持续伤害：看光环类型
            case SPELL_EFFECT_APPLY_AURA:
            case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
            case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
                break;
            default:
                continue;
        }

        if (spellInfo->Effect[i] == SPELL_EFFECT_APPLY_AURA ||
            spellInfo->Effect[i] == SPELL_EFFECT_APPLY_AREA_AURA_PARTY ||
            spellInfo->Effect[i] == SPELL_EFFECT_APPLY_AREA_AURA_FRIEND)
        {
            switch (spellInfo->EffectApplyAuraName[i])
            {
                case SPELL_AURA_PERIODIC_HEAL:
                case SPELL_AURA_MOD_HEALING_PCT:
                case SPELL_AURA_MOD_HEALING_DONE:
                case SPELL_AURA_MOD_STUN:
                case SPELL_AURA_MOD_ROOT:
                case SPELL_AURA_MOD_FEAR:
                case SPELL_AURA_MOD_SILENCE:
                case SPELL_AURA_PERIODIC_DAMAGE:
                case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
                case SPELL_AURA_MOD_DAMAGE_DONE:
                case SPELL_AURA_MOD_DAMAGE_PERCENT_DONE:
                case SPELL_AURA_MOD_INCREASE_HEALTH_PERCENT:
                    return true;
                default:
                    continue;
            }
        }

        return true;
    }

    return false;
}

// [aggro 2026-10-17 站长口径] "这个怪会不会高威胁技能" —— **粘性观测**。
//   怎么做：怪一旦施放过高威胁技能（治疗/击晕/召唤/高额伤害……），就把它记进缓存
//   （creature guid → 到期时刻）。这样判据从"此刻在读什么条"（tick 级抖动，会导致目标来回跳）
//   变成"这只怪是危险怪"（属性，稳定）。
//   为什么不做静态查表：本库的 `CreatureInfo` 用 `SpellList` 模板 id（不是 4 个 spell 字段），
//   静态展开成本高且要处理模板继承；而"它真的用过"是最可靠的证据 —— 玩家也是这么认出加血怪/召唤怪的。
//   缓存：thread_local（地图线程各自一份，不加锁）；命中续期、上限清理；非怪立即返回 false。
bool PossibleAttackTargetsValue::HasHighThreatAbility(Unit* target)
{
    if (!target || !target->IsInWorld())
        return false;

    Creature* creature = dynamic_cast<Creature*>(target);
    if (!creature)
        return false;

    const uint32 guid = creature->GetGUIDLow();
    const time_t now = time(nullptr);

    thread_local std::map<uint32, time_t> highThreatUntil;

    auto found = highThreatUntil.find(guid);
    if (found != highThreatUntil.end() && found->second > now)
        return true;

    // 观测：正在施放非近战法术且该法术属于高威胁类别
    if (target->IsNonMeleeSpellCasted(true))
    {
        if (Spell* spell = target->GetCurrentSpell(CURRENT_GENERIC_SPELL))
        {

            if (spell->m_spellInfo && IsHighThreatSpell(spell->m_spellInfo->Id))
            {
                if (highThreatUntil.size() > 4096)
                    highThreatUntil.clear();

                highThreatUntil[guid] = now + kHighThreatMemorySeconds;
                return true;
            }
        }
    }

    return false;
}

// 正在施放治疗法术 ⇒ 最紧急（此刻就在回血）。
bool PossibleAttackTargetsValue::IsHealerCaster(Unit* target)
{
    if (!target || !target->IsInWorld())
        return false;

    if (!target->IsNonMeleeSpellCasted(true))
        return false;

    Spell* spell = target->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!spell || !spell->m_spellInfo)
        return false;

    SpellEntry const* spellInfo = spell->m_spellInfo;
    for (int i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        switch (spellInfo->Effect[i])
        {
            case SPELL_EFFECT_HEAL:
            case SPELL_EFFECT_HEAL_MAX_HEALTH:
            case SPELL_EFFECT_HEAL_MECHANICAL:
            case SPELL_EFFECT_HEAL_PCT:
            case SPELL_EFFECT_HEALTH_LEECH:
                return true;
            case SPELL_EFFECT_APPLY_AURA:
            case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
            case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
                if (spellInfo->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_HEAL ||
                    spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_HEALING_PCT ||
                    spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_HEALING_DONE)
                    return true;
                break;
            default:
                break;
        }
    }

    return false;
}

// [aggro 2026-10-17 站长口径] "可以通过打断减少输出的法系怪"：正在施放**可打断**的非近战法术。
//   打断就是减伤，所以它比普通近战怪更该被优先处理（坦克该把它的仇恨拉稳、DPS 该集火/打断）。
bool PossibleAttackTargetsValue::IsInterruptibleCaster(Unit* target)
{
    if (!target || !target->IsInWorld())
        return false;

    if (!target->IsNonMeleeSpellCasted(true))
        return false;

    return target->IsInterruptible();
}

// [aggro 2026-10-17 站长口径] 优先打带**骷髅标记**的：全队约定的第一集火目标。
//   用玩家/机器人真实摆在目标头上的团队标记（group->GetTargetIcon(RTI_SKULL_INDEX)），
//   而不是"某个 bot 的 rti 字符串设置"—— 标记是**对象上的事实**，全队共享、与谁设的无关。
bool PossibleAttackTargetsValue::IsSkullMarked(Unit* target, Player* bot)
{
    if (!IsFocusEligible(target, bot) || !bot->IsInCombat())
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return false;

    // 索引取自 RtiTargetValue::GetRtiIndex("skull")==7，与 HasIgnoreCCRti() 用的是同一个标记。
    return group->GetTargetIcon(RtiTargetValue::GetRtiIndex("skull")) == target->GetObjectGuid();
}

bool PossibleAttackTargetsValue::IsPlayerSkullMarked(Unit* target, Player* bot)
{
    return IsSkullMarked(target, bot)
        && bot->GetGroup()->IsPlayerTargetIcon(RtiTargetValue::GetRtiIndex("skull"));
}

// [aggro 2026-10-17 站长口径] 威胁分级（定义见头文件注释）。
//   第 0 步是**数据优先**：攻略点名的重点小怪（dev/179）直接压过所有启发式判定。
//   站长口径："并不是每个有技能的怪都是高威胁" ⇒ 名单只认人工校订的表；
//   引擎自己的"观察它施放过高威胁技能"（HasHighThreatAbility）只作启发式，不改 prio。
// [2026-12-11 站长口径] prio 只是手动标注：优先级 + 标识符（CC 选目标读它，3/4 = 可开控）。
int32 PossibleAttackTargetsValue::PriorityRankOf(Unit* target)
{
    if (int32 const manual = PriorityTargetRank(target)) return manual;
    auto const addRange=encounteradds::Inspect(target);
    if (addRange.configured) return addRange.urgent ? 5 : 0;
    // 只有这两处来源；不再从运行期观察或怪物技能推 prio。
    return 0;
}

targetpolicy::IgnoreMode PossibleAttackTargetsValue::IgnoreModeOf(Unit* target, bool storedOnly)
{
    if (!target || target->GetTypeId() != TYPEID_UNIT)
        return targetpolicy::IgnoreMode::None;

    LoadPriorityTargets();
    using Mode = targetpolicy::IgnoreMode;
    Mode stored = Mode::None;
    {
        std::scoped_lock lock(priorityMutex);
        auto const found = ignoreByEntry.find(target->GetEntry());
        if (found != ignoreByEntry.end()) stored = found->second;
    }
    if (storedOnly) return stored;
    if (malacrass::TrapSnake(target) || ai::hyjal::EarlyDamage(target))
        return Mode(unsigned(stored) | unsigned(Mode::Threat));

    // A burst-only rule must not opt passive units into tank pickup.
    if (stored != Mode::None && stored != Mode::Burst) return stored;
    UnitAI const* targetAI = target->AI();
    if (targetAI && targetAI->HasReactState(REACT_PASSIVE)
        && !target->GetVictim() && !target->IsPlayerControlled())
    {
        if (ai::dpsfsm::IsBossSummon(static_cast<Creature*>(target)) && PriorityRankOf(target) == 5)
            return stored;
        return Mode(unsigned(stored) | unsigned(Mode::Tank));
    }
    return stored;
}

bool PossibleAttackTargetsValue::AllowsIdleTarget(Unit* target, Player* bot)
{
    if (!target || !bot || target->GetTypeId() != TYPEID_UNIT || target->IsInCombat()
        || !target->IsAlive() || !target->IsInWorld()
        || !bot->IsAlive() || !bot->IsInWorld() || !target->IsInMap(bot)
        || !bot->CanAttack(target) || target->GetCombatManager().IsInEvadeMode()) return false;
    if (akilzon::GauntletPermitsPull(bot, target)) return true;
    if (bot->IsInCombat() && janalai::IsHatcher(target) && janalai::ActiveInstance(bot))
        return janalai::AllowsTarget(bot, target);
    return bot->IsInCombat() && targetpolicy::IgnoresEngage(IgnoreModeOf(target));
}

bool PossibleAttackTargetsValue::AllowsTarget(Unit* target, Player* bot, bool manualPull)
{
    PullStrategy* pull = bot ? PullStrategy::Get(bot->GetPlayerbotAI()) : nullptr;
    manualPull = manualPull || (pull && pull->IsManualPullTarget(target));
    // Carry the explicit target authorization through selection and execution.
    return AllowsTargetWithoutControl(target, bot, manualPull)
        && (manualPull || (!ProtectStar(target, bot) && !ProtectBreakableCC(target, bot)));
}

bool PossibleAttackTargetsValue::AllowsTargetWithoutControl(Unit* target, Player* bot, bool manualPull, bool utility)
{
    if (!target || !bot || target->GetTypeId() != TYPEID_UNIT) return true;
    if (target->GetMapId() == 550 && (!solarian::AllowsTarget(target) || !alar::AllowsTarget(bot, target))) return false;
    // [2026-12-11 站长口径] **设计上不可选中/不可交互的怪永远不是攻击目标**。
    //   例：王子 60% 之后的地狱火（17646）`UnitFlags = UNIT_FLAG_UNINTERACTIBLE(0x02000000)`，
    //   核心 `Unit::CanAttackServerside()` 的拒绝掩码里就含这一位 —— 它本来就不能被选中。
    //   但 bot 这条准入口此前只查 ignore 位与各遭遇插件，没跟核心对齐，于是它会进
    //   `AttackAction::Attack()`/AoE 落点候选，bot 对着一个打不到的落点反复走位寻路。
    if (target->HasFlag(UNIT_FIELD_FLAGS,
            UNIT_FLAG_NOT_ATTACKABLE_1 | UNIT_FLAG_UNTARGETABLE | UNIT_FLAG_UNINTERACTIBLE))
        return false;
    if (!utility && !hydross::AllowsTarget(bot, target)) return false;
    if (!encountergroup::AllowsTarget(bot, target) || !nightbane::AllowsTarget(bot,target)) return false;
    // Gravity Lapse spheres are flying hazards, never OT pickups or attack targets.
    if (target->GetMapId() == 585 && target->GetEntry() == 24708) return false;
    if (!kaelthas::AllowsTarget(bot, target)) return false;
    if (target->GetCombatManager().IsInEvadeMode()) return false;
    if (!delrissa::AllowsDamage(bot, target) || !malacrass::AllowsDamage(bot, target)) return false;
    if (!janalai::AllowsTarget(bot, target) || !vexallus::AllowsTarget(target, bot)) return false;
    if (target->GetMapId() == 568 && target->GetEntry() == NPC_AKILZON
        && akilzon::OpeningHeld(bot, target)) return false;
    if (target->GetMapId() == 568 && target->GetEntry() == 24858)
    {
        uint8 const playerClass = bot->getClass();
        if ((playerClass != CLASS_HUNTER && playerClass != CLASS_WARLOCK)
            || !target->IsAlive() || !target->IsInWorld() || !target->IsInMap(bot)
            || !bot->CanAttack(target) || !bot->IsWithinLOSInMap(target, true)
            || bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH)
                > partypos::UsableCombatRange(bot, target, partypos::ROLE_RANGED))
            return false;

        float const minRange = playerClass == CLASS_HUNTER
            ? partypos::HunterMinimumShotCenterRange(bot, target) : 0.0f;
        if (bot->GetDistance(target, true, DIST_CALC_NONE) < minRange * minRange)
            return false;
    }
    auto const ignore = IgnoreModeOf(target);
    // Threat exemption alone does not authorize a pull. Idle mechanic targets
    // require an explicit DB opt-in during an existing fight, or a manual pull.
    // [2026-12-06 站长口径] 真人 `pull` 命令本身就是显式授权：manualPull=true 时跳过这条，
    //   否则坦克永远拉不动"ignore threat 且还没进战斗"的怪（PullRequestAction 的准入检查
    //   发生在 AllowManualPull 之前，拿不到 IsManualPullTarget）。
    if (!manualPull && targetpolicy::IgnoresThreat(ignore) && !target->IsInCombat())
    {
        PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
        if (!AllowsIdleTarget(target, bot)
            && (!pull || !pull->IsManualPullTarget(target))) return false;
    }
    if (!kargath::AllowsTarget(bot, target)
        || (!manualPull && !utility && !targetpolicy::Allows(ignore, PlayerbotAI::IsTank(bot))))
        return false;

    return true;
}

bool PossibleAttackTargetsValue::AllowsDamageTarget(Unit* target, Player* bot, bool manualPull)
{
    return target && bot && (target->GetMapId() != 534 || ai::hyjal::AllowsRainDamage(bot, target))
        && (target->GetMapId() != 550 || (the_eye_kaelthas::AllowsAdvisor(bot, target)
        && the_eye_kaelthas::AllowsLateDamage(bot, target)))
        && maulgartarget::Allows(target->GetMapId(), target->GetEntry(),
        bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot), false)
        && AllowsTarget(target, bot, manualPull) && !IsImmuneToDamage(target, bot);
}

bool PossibleAttackTargetsValue::ProtectBreakableCC(Unit* target, Player* bot)
{
    // Protect the ally from the instant charm lands, even before the
    // controller starts casting. Consuming Madness requires a kill instead.
    if (partycontrol::CharmedMember(bot, target)) return !ai::leotheras::Madness(bot, target);
    if (!target || !bot || target->GetTypeId() != TYPEID_UNIT) return false;
    bool const executing = bool(partycontrol::ObserveLongControl(bot, target, /*allowRescue=*/true));
    if (HasIgnoreCCRti(target, bot) || delrissa::ReleasedFocus(bot, target)
        || (!HasBreakableCC(target, bot) && !executing)
        || !ShouldProtectCrowdControl(target, bot)) return false;
    if (executing) return true;
    PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
    return !(pull && pull->IsManualPullTarget(target));
}

// [2026-11-26] DB may also authorize idle mechanic targets during a fight.
//   原有攻击、控制保护和仇恨门继续生效。
bool PossibleAttackTargetsValue::IsFocusEligible(Unit* target, Player* bot)
{
    if (!kaelthas::MayFocusPhoenix(bot, target)) return false;
    if (!target || !bot || target->GetTypeId() != TYPEID_UNIT
        || !target->IsAlive() || !target->IsInWorld() || !bot->IsAlive() || !bot->IsInWorld()
        || !target->IsInMap(bot) || !bot->CanAttack(target)
        || target->GetCombatManager().IsInEvadeMode())
        return false;

    UnitAI const* targetAI = target->AI();
    return target->IsInCombat() || AllowsIdleTarget(target, bot)
        || (targetAI && targetAI->HasReactState(REACT_PASSIVE))
        || !target->CanEnterCombat();
}

// 真人骷髅（playerSet=true）或人工 prio5 也必须满足共用集火资格。
bool PossibleAttackTargetsValue::IsOrderedFocus(Unit* target, Player* bot)
{
    if (!IsFocusEligible(target, bot)) return false;
    if (IsPlayerSkullMarked(target, bot)) return true;
    return PriorityTargetRank(target) >= 5;
}

// [2026-10-18 站长口径] 观测表里该 entry 的有效优先级原值（0 = 证据不足 / 不在观测表里）
// [2026-10-18 站长口径] 星星标记 = 控制标记（与骷髅=击杀标记同理）
bool PossibleAttackTargetsValue::IsCcMarked(Unit* target, Player* bot)
{
    if (!target || !bot)
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return false;

    // [2026-12-24 站长口径] 星星、菱形、三角、月亮都是控制标记。
    // 队伍标记 index：0=star 1=circle 2=diamond 3=triangle 4=moon 5=square 6=cross 7=skull
    for (int index : {0, 2, 3, 4})
        if (group->GetTargetIcon(index) == target->GetObjectGuid())
            return true;
    return false;
}

bool PossibleAttackTargetsValue::IsControlEligible(Unit* target, Player* bot, bool existingControl)
{
    (void)existingControl;
    if (ai::leotheras::Madness(bot,target)) return false;
    if (!target || !bot || !target->IsAlive() || !target->IsInWorld()
        || !target->IsInMap(bot) || !bot->CanAttack(target)
        || target->GetCombatManager().IsInEvadeMode()) return false;
    // Damage ignore modes (including `all`) do not veto crowd control. The separate
    // `cc` bit is checked against each spell's actual effect by TargetCastAdmission.
    return IsCcMarked(target, bot) || PriorityRankOf(target) == 4 || PriorityRankOf(target) == 3
        || partycontrol::CharmedMember(bot, target);
}

namespace
{
    bool MechanicControlActor(Unit* target)
    {
        // These encounter planners inspect star protection while holding their
        // plan mutex. Do not enter those planners again from the ordinary queue.
        return target && (delrissa::Leader(target) || malacrass::IsActor(target)
            || (target->GetMapId() == vexallus::MapId && target->GetEntry() == vexallus::PureEnergy));
    }

    Unit* ControlKillTarget(Player* bot, Unit* caster)
    {
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetPlayerbotAI()) return nullptr;
        std::list<Unit*> enemies;
        MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(bot, sPlayerbotAIConfig.sightDistance);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(enemies, check);
        Cell::VisitAllObjects(static_cast<WorldObject const*>(bot), searcher, sPlayerbotAIConfig.sightDistance);
        Unit* best = nullptr;
        auto better = [&](Unit* candidate)
        {
            if (!best) return true;
            int const rank = PossibleAttackTargetsValue::PriorityRankOf(candidate);
            int const previous = PossibleAttackTargetsValue::PriorityRankOf(best);
            bool const marked = PossibleAttackTargetsValue::IsSkullMarked(candidate, bot);
            if (marked != PossibleAttackTargetsValue::IsSkullMarked(best, bot)) return marked;
            // Leave the opening control available even if its target happens
            // to have higher DPS priority or a lower GUID than the kill pack.
            bool const control = PossibleAttackTargetsValue::IsCcMarked(candidate, bot);
            if (control != PossibleAttackTargetsValue::IsCcMarked(best, bot)) return !control;
            if (rank != previous) return rank > previous;
            if (candidate->GetHealthPercent() != best->GetHealthPercent())
                return candidate->GetHealthPercent() < best->GetHealthPercent();
            return candidate->GetObjectGuid() < best->GetObjectGuid();
        };
        // First retain a live damage target. If every remaining target is in
        // breakable control, release exactly one in the same priority order.
        for (bool includeControlled : {false, true})
        {
            for (Unit* enemy : enemies)
            {
                if (!enemy || enemy->GetTypeId() != TYPEID_UNIT || !enemy->IsAlive()
                    || !enemy->IsInWorld() || !enemy->IsInMap(bot) || !bot->CanAttack(enemy)
                    || !partypos::EngagedByParty(bot, enemy)
                    || !PossibleAttackTargetsValue::AllowsTargetWithoutControl(enemy, bot)
                    || PossibleAttackTargetsValue::IsImmuneToDamage(enemy, bot)
                    || partycontrol::PendingLongControl(bot, caster, enemy)) continue;
                if (!includeControlled && (partycontrol::HasLongControl(enemy)
                    || PossibleAttackTargetsValue::HasBreakableCC(enemy, bot))) continue;
                if (better(enemy)) best = enemy;
            }
            if (best) break;
        }
        return best;
    }
}

bool PossibleAttackTargetsValue::CanStartCrowdControl(Unit* target, Player* bot, Unit* caster)
{
    if (!IsControlEligible(target, bot)) return false;
    // Ordinary charms are protected. Consuming Madness is excluded by IsControlEligible.
    if (partycontrol::CharmedMember(bot, target)) return true;
    if (MechanicControlActor(target)) return false;
    if (target->GetHealthPercent() < sPlayerbotAIConfig.mediumHealth
        || IsImmuneToDamage(target, bot) || !bot->GetGroup()
        || partycontrol::PendingLongControl(bot, caster ? caster : bot, target)) return false;
    Unit* kill = ControlKillTarget(bot, caster ? caster : bot);
    if (!kill || kill == target || IsSkullMarked(target, bot)) return false;
    // [2026-12-12 站长口径] 删除"队里任何人的 victim == 目标 ⇒ 拒绝"。
    //   实战里星标正是要控住坦克/近战正在拉的那只；按 victim 否决会让星标永远不生效。
    //   伤害保护由 ProtectStar()/ProtectBreakableCC() 从开始施法时接管。
    return true;
}

bool PossibleAttackTargetsValue::ShouldProtectCrowdControl(Unit* target, Player* bot)
{
    if (ai::leotheras::Madness(bot,target)) return false;
    if (!target || !bot) return false;
    if (partycontrol::CharmedMember(bot, target)) return true;
    if (malacrass::IsActor(target)) return malacrass::Reserved(bot, target);
    PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
    if (pull && pull->IsManualPullTarget(target)) return false;
    if (partycontrol::ObserveLongControl(bot, target, /*allowRescue=*/true)) return true;
    if (MechanicControlActor(target)) return true;
    if (!partypos::EngagedByParty(bot, target)) return true;
    return ControlKillTarget(bot, nullptr) != target;
}

bool PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(Unit* target, Player* bot)
{
    // Pending casts protect the damage queue. Only an applied aura changes
    // which enemies the tank can carry with the pack.
    return bot && (malacrass::SeparatedControl(bot, target)
        || (partycontrol::HasTankSeparationControl(target) && ShouldProtectCrowdControl(target, bot)));
}
namespace
{
    bool HasControlIcon(Group* group)
    {
        for (int index : {0, 2, 3, 4})
            if (!group->GetTargetIcon(index).IsEmpty()) return true;
        return false;
    }

    std::vector<uint32> StarControlSpells(Player* player)
    {
        std::vector<uint32> roots;
        switch (player->getClass())
        {
            case CLASS_WARLOCK: roots = {18647, 6215}; break;
            case CLASS_PRIEST: roots = {10955}; break;
            case CLASS_HUNTER: roots = {14311}; break; // Freezing Trap immobilizes the mark.
            case CLASS_SHAMAN: break; // Earthbind slows and does not keep the mark controlled.
            default: roots = ai::combatcontrol::CcSpellsFor(player); break;
        }
        std::vector<uint32> known;
        for (uint32 root : roots)
            for (uint32 spell = root; spell; spell = sSpellMgr.GetPrevSpellInChain(spell))
                if (player->HasSpell(spell) && std::find(known.begin(), known.end(), spell) == known.end())
                    known.push_back(spell);
        return known;
    }

    bool CanControlStarWith(Player* player, Unit* target, uint32 id)
    {
        if (!PossibleAttackTargetsValue::IsControlEligible(target, player) || !player->HasSpell(id)) return false;
        SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
        if (!spell || !Spell::CheckTargetCreatureType(target, spell)
            || target->IsImmuneToSpell(spell, false, EFFECT_MASK_ALL, player)) return false;
        // `cc` 位只禁长控：星标可以用击晕/定身补控，但变羊/闷棍类仍然不许新施加。
        if (targetpolicy::IgnoresControl(PossibleAttackTargetsValue::IgnoreModeOf(target))
            && partycontrol::IsLongControl(spell)) return false;
        return true;
    }

    bool StarControlled(Unit* target)
    {
        return target->IsCrowdControlled() || target->HasBreakableByDamageCrowdControlAura()
            || target->HasAuraType(SPELL_AURA_MOD_ROOT) || target->HasAura(18647) || target->HasAura(710);
    }

    void TraceStarControl(PlayerbotAI* ai, Unit* marked, Unit* selected, uint32 id,
        SpellCastResult reason, std::string state)
    {
        Player* bot = ai->GetBot();
        if (!marked || bot->getClass() == CLASS_SHAMAN || bot->getClass() == CLASS_WARRIOR) return;
        std::vector<uint32> const known = state == "selector-empty" ? StarControlSpells(bot) : std::vector<uint32>();
        if (state == "selector-empty" && known.empty()) state = "no-known-hard-control";
        struct Last { uint32 at = 0; std::string state; ObjectGuid target, mark; };
        static std::map<uint32, Last> traces;
        static std::mutex mutex;
        {
            std::lock_guard<std::mutex> lock(mutex);
            Last& last = traces[bot->GetGUIDLow()];
            uint32 const now = WorldTimer::getMSTime();
            ObjectGuid const guid = selected ? selected->GetObjectGuid() : ObjectGuid();
            bool const accepted = state == "accepted" && (last.state != state || last.target != guid);
            if (state == "no-known-hard-control" && last.state == state && last.mark == marked->GetObjectGuid()) return;
            if (!accepted && last.at && WorldTimer::getMSTimeDiff(last.at, now) < 5000) return;
            last.at = now ? now : 1;
            last.state = state;
            last.target = guid;
            last.mark = marked->GetObjectGuid();
        }
        if (state == "selector-empty")
        {
            if (!PossibleAttackTargetsValue::IsControlEligible(marked, bot)) state = "mark-ineligible";
            else for (uint32 spell : known)
            {
                id = spell;
                if (!CanControlStarWith(bot, marked, spell))
                {
                    state = "immune-or-creature-type";
                    continue;
                }
                Unit* castTarget = bot->getClass() == CLASS_HUNTER ? bot : marked;
                if (!ai->CanCastSpell(spell, castTarget, EFFECT_MASK_ALL, true, nullptr, false, true, false, &reason))
                    state = "native-check";
                break;
            }
        }
        sLog.outError("[PB-STAR] bot=%u mark=%u entry=%u prio=%d selected=%u selectedEntry=%u selectedPrio=%d state=%s spell=%u result=%u",
            bot->GetGUIDLow(), marked->GetGUIDLow(), marked->GetEntry(), PossibleAttackTargetsValue::PriorityRankOf(marked),
            selected ? selected->GetGUIDLow() : 0, selected ? selected->GetEntry() : 0,
            selected ? PossibleAttackTargetsValue::PriorityRankOf(selected) : -1, state.c_str(), id, uint32(reason));
    }
}

bool PossibleAttackTargetsValue::ProtectStar(Unit* target, Player* bot)
{
    if (!IsControlEligible(target, bot, true) || !IsCcMarked(target, bot)) return false;
    if (!ShouldProtectCrowdControl(target, bot)) return false;
    // The mark authorizes an attempt; only a real cast/control protects it.
    return partycontrol::HasLongControl(target) || HasBreakableCC(target, bot)
        || bool(partycontrol::ObserveLongControl(bot, target, /*allowRescue=*/true));
}

Unit* PossibleAttackTargetsValue::OpeningMark(Player* bot, Unit* primary)
{
    Group* group = bot->GetGroup();
    if (!group || !primary || !bot->GetPlayerbotAI() || PlayerbotAI::IsTank(bot)) return nullptr;
    if (primary->GetEntry() == malacrass::Boss && bot->GetMapId() == malacrass::MapId)
    {
        auto const plan = malacrass::Current(bot);
        if (plan.active && plan.boss == primary->GetObjectGuid())
            for (auto const& task : plan.controls)
                if (task.owner == bot->GetObjectGuid())
                    if (Unit* marked = bot->GetMap()->GetUnit(task.target))
                        if (marked->IsAlive() && !StarControlled(marked)) return marked;
        return nullptr;
    }
    if (!HasControlIcon(group)) return nullptr;
    // Follow this controller's actual assignment even if an earlier icon
    // belongs to another member or a different pack.
    Spell* cast = partycontrol::ActiveCast(bot);
    if (cast && partycontrol::IsLongControl(cast->m_spellInfo))
        if (Unit* active = cast->m_targets.getUnitTarget())
            if (active != primary && IsCcMarked(active, bot) && active->IsWithinDistInMap(primary, 30.f)
                && !StarControlled(active)) return active;
    auto const spells = StarControlSpells(bot);
    for (int index : {0, 2, 3, 4})
    {
        Unit* marked = bot->GetPlayerbotAI()->GetUnit(group->GetTargetIcon(index));
        if (!marked || marked == primary || !marked->IsWithinDistInMap(primary, 30.f)
            || StarControlled(marked) || (primary->IsInCombat() && !partypos::EngagedByParty(bot, marked))) continue;
        for (uint32 id : spells)
            if (CanControlStarWith(bot, marked, id)) return marked;
    }
    return nullptr;
}

bool PossibleAttackTargetsValue::MaintainStar(PlayerbotAI* ai, bool allowMovement)
{
    Player* bot = ai->GetBot();
    Group* group = bot->GetGroup();
    if (!group || !HasControlIcon(group)) return false;
    // During a pull prefer the engaged mark this controller can actually
    // handle. A different school on the first icon must not hide the next.
    std::vector<uint32> spells = StarControlSpells(bot);
    if (spells.empty()) return false;
    std::vector<Unit*> marks;
    for (int index : {0, 2, 3, 4})
    {
        Unit* candidate = ai->GetUnit(group->GetTargetIcon(index));
        // Never substitute a stale icon from a nearby unpulled pack. Let
        // another controller take the next mark while a cast is in flight.
        if (!candidate || StarControlled(candidate) || !partypos::EngagedByParty(bot, candidate)
            || partycontrol::PendingLongControl(bot, bot, candidate)) continue;
        if (std::any_of(spells.begin(), spells.end(), [&](uint32 id) { return CanControlStarWith(bot, candidate, id); }))
            marks.push_back(candidate);
    }
    if (marks.empty()) return false;
    Unit* markedTarget = marks.front();
    // Let this bot finish a control already selected on an earlier tick.
    if (Spell* current = partycontrol::ActiveCast(bot))
        if (std::find(spells.begin(), spells.end(), current->m_spellInfo->Id) != spells.end()
            && CanControlStarWith(bot, current->m_targets.getUnitTarget(), current->m_spellInfo->Id))
            return true;
    // Restrict this pass to live group marks. The ordinary priority 4/3
    // selector still runs afterwards when no marked action was possible.
    Unit* target = CcTargetValue::SelectTarget(ai, spells, nullptr, &marks);
    if (!target || StarControlled(target))
    {
        TraceStarControl(ai, markedTarget, target, 0, SPELL_CAST_OK, target ? "already-controlled" : "selector-empty");
        return false;
    }

    // A party member already casting on the mark gets to finish.
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (!member || !member->IsInWorld() || !member->IsInMap(bot)) continue;
        if (Spell* spell = partycontrol::ActiveCast(member))
            if (spell->m_targets.getUnitTarget() == target
                && (partycontrol::Effects(spell->m_spellInfo) || partycontrol::IsLongControl(spell->m_spellInfo))
                && CanControlStarWith(member, target, spell->m_spellInfo->Id))
                return member == bot;
    }

    if (bot->IsNonMeleeSpellCasted(true, false, true))
        return false;

    bool needsPosition = false;
    uint32 attemptedSpell = 0;
    SpellCastResult failure = SPELL_CAST_OK;
    for (uint32 id : spells)
    {
        if (!CanControlStarWith(bot, target, id))
            continue;
        attemptedSpell = id;
        if (bot->getClass() == CLASS_HUNTER)
        {
            // Freezing Trap is cast at the hunter's feet.
            if (!ai->CanCastSpell(id, bot, EFFECT_MASK_ALL))
                continue;
            if (bot->GetDistance(target) > sPlayerbotAIConfig.contactDistance ||
                !bot->IsWithinLOSInMap(target, true))
            {
                needsPosition = true;
                continue;
            }
            if (ai->CastSpell(id, bot))
            {
                TraceStarControl(ai, markedTarget, target, id, SPELL_CAST_OK, "accepted");
                return true;
            }
            continue;
        }
        SpellCastResult reason = SPELL_CAST_OK;
        if (ai->CanCastSpell(id, target, EFFECT_MASK_ALL, true, nullptr, false, false, false, &reason)
            && ai->CastSpell(id, target))
        {
            TraceStarControl(ai, markedTarget, target, id, SPELL_CAST_OK, "accepted");
            return true;
        }
        failure = reason;
        needsPosition |= reason == SPELL_FAILED_OUT_OF_RANGE || reason == SPELL_FAILED_LINE_OF_SIGHT;
    }

    // Reuse normal safe-position movement. Mark protection still applies to
    // attacks and casts while the controller repositions.
    if (allowMovement && needsPosition && ai->CanMove() && !ai->HasStrategy("stay", ai->GetState()) &&
        !ai::spread::OwnsPosition(bot) && !partypos::TankWallAssigned(bot) &&
        bot->IsWithinDistInMap(target, sPlayerbotAIConfig.sightDistance) && CanReachTarget(target, bot, false))
    {
        class ReachStarAction : public MovementAction
        {
        public:
            explicit ReachStarAction(PlayerbotAI* ai) : MovementAction(ai, "reach star control") {}
            using MovementAction::MoveNear;
        } move(ai);
        float const range = bot->getClass() == CLASS_HUNTER ? 0.0f : ai->GetRange("follow");
        bool const moved = move.MoveNear(target, range);
        TraceStarControl(ai, markedTarget, target, attemptedSpell, failure, moved ? "position" : "position-blocked");
        return moved;
    }
    TraceStarControl(ai, markedTarget, target, attemptedSpell, failure, "cast-failed");
    return false;
}

int PossibleAttackTargetsValue::ThreatTier(Unit* target, Player* bot)
{
    if (!kaelthas::MayFocusPhoenix(bot, target)) return -1;
    if (!AllowsDamageTarget(target, bot)) return -1;
    if (akilzon::GauntletDamageHeld(bot, target)) return -1;
    // Keep a marked focus eligible for priority consumers; its precedence is
    // the independent skull condition in CompareFocusPriority, not a new tier.
    if (IsSkullMarked(target, bot)) return 5;
    if (target && target->GetMapId() == 550 && alar::Priority(bot, target)) return 5;
    if (ai::the_eye_kaelthas::Priority(bot, target)) return 5;
    if (target && target->GetEntry()==17261 && nightbane::Handles(bot,target)) return 5;
    // Keep ordinary AoE selection ahead of single-target damage. The boss
    // outranks unmarked spawns without turning into a forced single target.
    if (hydross::PriorityAdd(bot, target) && PlayerbotAI::IsTank(bot)) return 5;
    if (hydross::HasFormation(target) && target->IsInCombat() && bot
        && !PlayerbotAI::IsTank(bot) && !PlayerbotAI::IsHeal(bot)) return 4;
    if (target && bot && (target->GetEntry() == NPC_HATCHLING || janalai::IsHatcher(target))
        && janalai::ActiveInstance(bot))
    {
        if (janalai::IsHatcher(target)) return 5;
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        return ai && ai->HasStrategy("aoe", BotState::BOT_STATE_COMBAT) ? 4 : 0;
    }
    return PriorityTargetRank(target);
}

int PossibleAttackTargetsValue::CompareFocusPriority(Unit* candidate, Unit* current, Player* bot)
{
    int const candidateTier = ThreatTier(candidate, bot);
    int const currentTier = ThreatTier(current, bot);
    if (candidateTier < 0) return currentTier < 0 ? 0 : -1;
    if (currentTier < 0) return 1;
    // [2026-12-10 站长口径] **真人手动打的骷髅压过策略要求的集火**：
    //   策略侧（DB prio5 / 观测表 / boss 模块点名）都在策略这一档里比较；
    //   真人亲手摆的骷髅是更高一级的指令，先于所有档位比较（只认 `IsPlayerSkullMarked`，
    //   机器自己按 prio 打的骷髅仍走原来的档位规则，不改变既有语义）。
    bool const candidatePlayerMark = IsPlayerSkullMarked(candidate, bot);
    bool const currentPlayerMark = IsPlayerSkullMarked(current, bot);
    if (candidatePlayerMark != currentPlayerMark) return candidatePlayerMark ? 1 : -1;
    bool const candidateSkull = IsSkullMarked(candidate, bot);
    bool const currentSkull = IsSkullMarked(current, bot);
    if (candidateSkull != currentSkull) return candidateSkull ? 1 : -1;
    if (candidateTier != currentTier) return candidateTier > currentTier ? 1 : -1;
    return 0;
}

// [pull 2026-10-18 站长口径] 坦克拿怪排序：先近战怪、再距离近的（见 TankTargetValue.cpp 的排序）。
bool PossibleAttackTargetsValue::IsMeleeAttacker(Unit* target, bool ignoreCurrentCast)
{
    if (!target || !target->IsInWorld())
        return false;

    // 正在吟唱/引导非近战法术 ⇒ 远程 / 法系怪
    if (!ignoreCurrentCast && target->IsNonMeleeSpellCasted(true))
        return false;

    // 正在贴身打它的目标 ⇒ 近战怪（"贴身威胁"，坦克该先拉开）
    Unit* victim = target->GetVictim();
    if (victim && victim->IsInWorld() && victim->GetMapId() == target->GetMapId())
    {
        const float contactReach = target->GetCombinedCombatReach(victim, true) + ATTACK_DISTANCE;
        if (target->GetDistance(victim, true, DIST_CALC_COMBAT_REACH) <= contactReach)
            return true;
    }

    // 没在贴身打：用 creature_template 的静态数据判"只有远程伤害/远程攻击间隔"的纯远程怪
    Creature* creature = dynamic_cast<Creature*>(target);
    if (creature && creature->GetCreatureInfo())
    {
        const CreatureInfo* info = creature->GetCreatureInfo();
        const bool hasRanged = info->RangedBaseAttackTime > 0 && (info->MinRangedDmg > 0.0f || info->MaxRangedDmg > 0.0f);
        const bool hasMelee = info->MeleeBaseAttackTime > 0 && (info->MinMeleeDmg > 0.0f || info->MaxMeleeDmg > 0.0f);

        if (hasRanged && !hasMelee)
            return false;
    }

    // 判不出来时按近战算（坦克优先拉开最坏情况）
    return true;
}

void PossibleAttackTargetsValue::RemoveNonThreating(std::list<ObjectGuid>& targets, bool getOne)
{
    // [aggro 2026-10-17 站长口径] 副本/团本门禁的**候选层**收口：
    //   非坦克 + 队里有活着的坦克 ⇒ 从候选里摘掉"坦克从没碰过、也没在打队友"的怪。
    //   为什么放在这里而不是只在 AttackAction 出手时拦：AttackersValue 内部用 `std::set<Unit*>`
    //   （按指针地址排序），候选顺序本来是随机的；只在出手那一步拦，会出现"选中了不该打的怪 ⇒
    //   被拦下 ⇒ 这一 tick 不出手"的空转，观感就是发呆/反应慢。候选层就摘掉更干净。
    //   野外（非副本）不做任何限制。
    const bool instanceTankGate = IsInstanceTankGateActive();
    // IsValid already calls AllowsDamageTarget, including the shared control policy.
    for(std::list<ObjectGuid>::iterator tIter = targets.begin(); tIter != targets.end();)
    {
        Unit* target = ai->GetUnit(*tIter);
        if (!IsValid(target, bot, sPlayerbotAIConfig.sightDistance, true, false))
        {
            std::list<ObjectGuid>::iterator tIter2 = tIter;
            ++tIter;
            targets.erase(tIter2);
        }
        else if (instanceTankGate && !IsAllowedForNonTank(target))
        {
            std::list<ObjectGuid>::iterator tIter2 = tIter;
            ++tIter;
            targets.erase(tIter2);
        }
        else
        {
            if (getOne)
            {
                // If the target is valid return it straight away
                std::list<ObjectGuid> result = { *tIter };
                targets = result;
                break;
            }
            else
            {
                ++tIter;
            }
        }
    }
}

bool PossibleAttackTargetsValue::HasIgnoreCCRti(Unit* target, Player* player)
{
    return IsSkullMarked(target, player);
}

bool PossibleAttackTargetsValue::HasBreakableCC(Unit* target, Player* player)
{
    // Keep genuine fear protected, but not Death Coil's short horror.
    if (sServerFacade.IsFeared(target) && !wizardofoz::ReleaseLion(player, target)
        && partycontrol::HasLongControl(target)) return true;
    if (target->IsPolymorphed())
    {
        return true;
    }

    // Frozen is also set by Frost Nova/Frostbite, not only a freezing trap.
    // Use native incapacitation evidence; fear/banish retain their own policy.
    for (auto const& application : target->GetSpellAuraHolderMap())
        if (auto const* holder = application.second; holder && !holder->IsDeleted()
            && partycontrol::IsBreakableIncapacitation(holder->GetSpellProto())) return true;

    PlayerbotAI* ai = player->GetPlayerbotAI();
    if (ai)
    {
        if (ai->HasAura("sap", target))
        {
            return true;
        }

        if (ai->HasAura("gouge", target))
        {
            return true;
        }

        if (ai->HasAura("shackle undead", target))
        {
            return true;
        }
    }

    return false;
}

bool PossibleAttackTargetsValue::HasUnBreakableCC(Unit* target, Player* player)
{
    if (target->IsStunned())
    {
        return true;
    }

    if (sServerFacade.IsFeared(target))
    {
        return !wizardofoz::ReleaseLion(player, target);
    }

    if (sServerFacade.IsInRoots(target))
    {
        return true;
    }

    return false;
}

bool PossibleAttackTargetsValue::IsCcTarget(Unit* attacker, Player* player)
{
    if (!IsControlEligible(attacker, player, true)) return false;
    if (!ShouldProtectCrowdControl(attacker, player)) return false;
    if (IsCcMarked(attacker, player)) return ProtectStar(attacker, player);
    PlayerbotAI* ai = player->GetPlayerbotAI();
    if (ai)
    {
        Group* group = ai->GetBot()->GetGroup();
        if (group)
        {
            Group::MemberSlotList const& groupSlot = group->GetMemberSlots();
            for (Group::member_citerator itr = groupSlot.begin(); itr != groupSlot.end(); itr++)
            {
                Player *player = sObjectMgr.GetPlayer(itr->guid);
                if (!player || !sServerFacade.IsAlive(player) || !ai->IsSafe(player))
                    continue;

                if (player->GetPlayerbotAI())
                {
                    if (PAI_VALUE(ObjectGuid,"rti cc target") == attacker->GetObjectGuid())
                        return true;

                    std::string rti = PAI_VALUE(std::string,"rti cc");
                    int index = RtiTargetValue::GetRtiIndex(rti);
                    if (index != -1 && (index != RtiTargetValue::GetRtiIndex("skull") || player->IsInCombat()))
                    {
                        uint64 guid = group->GetTargetIcon(index);
                        if (guid && attacker->GetObjectGuid() == ObjectGuid(guid))
                            return true;
                    }
                }
            }
        }
    }

    return false;
}

bool PossibleAttackTargetsValue::IsImmuneToDamage(Unit* target, Player* player)
{
    // Charmed
    if (sServerFacade.IsCharmed(target) && target->IsInTeam(player, true))
    {
        return true;
    }

    // Immune to damage
    // Before we check auras, check school derived immunity for creatures
    if (target->IsCreature())
    {
        if(((Creature*)target)->GetCreatureInfo()->SchoolImmuneMask == SPELL_SCHOOL_MASK_ALL)
            return true;
    }


    for (auto const& application : target->GetSpellAuraHolderMap())
    {
        SpellAuraHolder const* holder = application.second;
        if (!holder) continue;
        SpellEntry const* spellInfo = holder->GetSpellProto();
        if (!spellInfo) continue;

        if (GetAllSpellMechanicMask(spellInfo) & (1u << (MECHANIC_BANISH - 1)))
            return true;

        if (!holder->IsPositive())
            continue;

        if (spellInfo->Mechanic == MECHANIC_INVULNERABILITY ||
            spellInfo->Mechanic == MECHANIC_IMMUNE_SHIELD)
        {
            return true;
        }
    }

    // The core mask query means "any overlapping school". Total immunity must
    // test every school separately, including physical damage.
    for (uint32 school = SPELL_SCHOOL_NORMAL; school < MAX_SPELL_SCHOOL; ++school)
        if (!target->IsImmuneToDamage(SpellSchoolMask(1u << school)))
            return false;

    return true;
}

std::string PossibleAttackTargetsValue::Format()
{
    std::ostringstream out;

    for (auto& target : value)
    {
        if (target != value.front())
            out << ",";

        WorldObject* wo = ai->GetWorldObject(target);

        if (wo)
            out << wo->GetName();
        else
            out << target;
    }

    return out.str();
}

bool PossibleAttackTargetsValue::IsTapped(Unit* target, Player* player)
{
    if (player)
    {
        PlayerbotAI* ai = player->GetPlayerbotAI();

        if (ai && ai->HasAura("tame beast", target))
            return false;

        const Creature* creature = dynamic_cast<Creature*>(target);
        if (creature)
        {
            Unit* victim = creature->GetVictim();
            Player* master = ai ? ai->GetMaster() : nullptr;
            PlayerbotAI* ai = player->GetPlayerbotAI();

             if (!victim) //Target is not attacking anything.
                return true;

            if (master && victim == master) //Target is attacking master.
                return true;

            if (player->IsInGroup(victim)) //Target is attacking groupmember.
                return true;

            if (!creature->HasLootRecipient()) //Target is untapped.
                return true;

            if (creature->IsTappedBy(player)) //Target is tapped by player.
                return true;

            if (master && target->getThreatManager().getThreat(master)) //Master as threat
                return true;

            if (ai && ai->HasStrategy("attack tagged", BotState::BOT_STATE_NON_COMBAT)) //Can attack tagged.
                if(ai->HasActivePlayerMaster() || !player->GetGroup() || player->GetGroup()->IsLeader(player->GetObjectGuid())) //Playing with a player or not in a group or master of group.
                    return true;
        }
    }

    return false;
}

bool PossibleAttackTargetsValue::IsValid(Unit* target, Player* player, float range, bool ignoreCC, bool checkAttackerValid)
{
    if (!AllowsDamageTarget(target, player)) return false;
    auto const addRange=encounteradds::Inspect(target);
    if (addRange.urgent && partypos::EngagedByParty(player,addRange.anchor))
        return IsPossibleTarget(target,player,range,ignoreCC);
    // Check for the valid attackers value
    if (checkAttackerValid && !AttackersValue::IsValid(target, player))
    {
        return false;
    }

    if (!IsPossibleTarget(target, player, range, ignoreCC))
        return false;

    if (sServerFacade.GetThreatManager(target).getCurrentVictim())
        return true;

    if (target->GetGuidValue(UNIT_FIELD_TARGET))
        return true;

    if (target->GetObjectGuid().IsPlayer())
        return true;

    if (player->GetPlayerbotAI() && (target->GetObjectGuid() == PAI_VALUE(ObjectGuid, "attack target")))
        return true;

    if(!HasIgnoreCCRti(target, player) && (HasBreakableCC(target, player) || HasUnBreakableCC(target, player)))
        return true;

    if (player->GetPlayerbotAI() && !player->GetPlayerbotAI()->HasActivePlayerMaster()&& PAI_VALUE(ObjectGuid, "rti target") == target->GetObjectGuid())
        return true;

    // [2026-10-26 站长纠正] **"在战斗"本身就是有效目标**。
    //   原来这里只认"有 current victim / 有 UNIT_FIELD_TARGET / 是玩家"，可是实测副本里存在这种怪：
    //     cb=1、thr=5、atk=5、hp 一路掉到 15%、坦克就在 3 码，但 curvic=- 且 mot=IDLE（它选不出目标）。
    //   这种"在战斗但没 victim"的怪会被判无效 ⇒ 不进 possible ⇒ attack target 被清 ⇒ 每 tick 重选 ⇒ 死循环。
    //   注意：这不是"允许打未参战的怪"（那条只对坦克开放，见 AttackAnythingAction），
    //   而是"已经在战斗的怪当然可以打"；DPS 的停手/等坦克仇恨仍由动作层 IsWaitingForTankThreat 把关。
    if (target->IsInCombat() || AllowsIdleTarget(target, player))
        return true;

    return false;
}

bool PossibleAttackTargetsValue::IsPossibleTarget(Unit* target, Player* player, float range, bool ignoreCC, bool manualPull)
{
    if (!AllowsDamageTarget(target, player, manualPull)) return false;
    if (wizardofoz::ReservedLion(player, target)) return false;
    if(target)
    {
        // [critter 2026-10-18 站长口径] "t 的战斗行为应该跳过小动物等"：
        //   critter（小动物 / 无害 NPC）在候选层就摘掉 ⇒ 坦克不会去拉它、DPS 也不会顺手 A 到它。
        //   配置 AiPlayerbot.SkipCritters（默认 1；0 = 老行为）。
        // [2026-10-18 站长口径] "bot 在副本中会优先击杀被控制的队友。这是错的。"
        //   魅惑/精神控制会让队友的阵营变敌对 ⇒ 只看 IsHostileTo 就会把他当怪打。
        //   这里硬过滤：**同队玩家永远不是普通攻击目标**（任何阵营状态）。
        //   被魅惑的队友改由 CcTargetValue / 硬控逻辑处理（控住，不打伤害）。
        if (target->IsPlayer())
        {
            Player* targetPlayer = static_cast<Player*>(target);
            if (targetPlayer != player && player->IsInGroup(targetPlayer, false, true) && !ai::leotheras::Madness(player,targetPlayer))
                return false;
        }

        if (sPlayerbotAIConfig.skipCritters)
        {
            Creature* critter = dynamic_cast<Creature*>(target);
            if (critter && critter->GetCreatureInfo() && critter->IsCritter())
                return false;
        }

        // If the target is in an attackable distance
        if(!player->IsWithinDistInMap(target, range))
        {
            return false;
        }

        // If the target is CC'ed or is a CC target (don't place a dot before we recast cc...)
        PullStrategy* pull = PullStrategy::Get(player->GetPlayerbotAI());
        if (!manualPull && !(pull && pull->IsManualPullTarget(target)) &&
            ((!ignoreCC && !HasIgnoreCCRti(target, player) &&
                HasBreakableCC(target, player)
                && ShouldProtectCrowdControl(target, player)) || IsCcTarget(target, player)))
        {
            return false;
        }

        // If the target is a NPC
        Player* enemyPlayer = dynamic_cast<Player*>(target);
        if (!enemyPlayer)
        {
            // If the target is not tapped (the player doesn't have the loot rights (gray name))
            if (!IsTapped(target, player))
            {
                return false;
            }
        }

        return true;
    }

    return false;
}

bool PossibleAddsValue::Calculate()
{
    PlayerbotAI *ai = bot->GetPlayerbotAI();
    std::list<ObjectGuid> possible = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible targets no los")->Get();
    std::list<ObjectGuid> attackers = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();

    for (std::list<ObjectGuid>::iterator i = possible.begin(); i != possible.end(); ++i)
    {
        ObjectGuid guid = *i;
        if (find(attackers.begin(), attackers.end(), guid) != attackers.end()) continue;

        Unit* add = ai->GetUnit(guid);
        if (add && !add->GetGuidValue(UNIT_FIELD_TARGET) && !sServerFacade.GetThreatManager(add).getCurrentVictim() && sServerFacade.IsHostileTo(add, bot))
        {
            for (std::list<ObjectGuid>::iterator j = attackers.begin(); j != attackers.end(); ++j)
            {
                Unit* attacker = ai->GetUnit(*j);
                if (!attacker) continue;

                float dist = sServerFacade.GetDistance2d(attacker, add);
                if (sServerFacade.IsDistanceLessOrEqualThan(dist, sPlayerbotAIConfig.aoeRadius * 1.5f)) continue;
                if (sServerFacade.IsDistanceLessOrEqualThan(dist, sPlayerbotAIConfig.aggroDistance)) return true;
            }
        }
    }
    return false;
}
