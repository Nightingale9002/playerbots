#include "playerbot/playerbot.h"
#include "BotRecruitment.h"
#include "BotSpecialization.h"
#include "RecruitmentState.h"
#include "PlayerbotMgr.h"
#include "RandomPlayerbotMgr.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotSecurity.h"
#include "RandomItemMgr.h"
#include "SimScenario.h"
#include "Groups/Group.h"
#include "Chat/Chat.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace playerbot
{
namespace
{
using Clock = std::chrono::steady_clock;
constexpr std::array<char const*, 10> raid10p = {
    "bear", "combat", "bm", "rsham", "hpal",
    "frost", "destro", "elemental", "discipline", "protpal"
};
constexpr std::array<char const*, 25> raid25p = {
    "prot", "protpal", "hpal", "rdruid", "rsham",
    "arms", "combat", "fury", "enhance", "holy",
    "bear", "bm", "bm", "surv", "rsham",
    "destro", "destro", "destro", "balance", "elemental",
    "arcane", "fire", "shadow", "rsham", "holy"
};
struct Pending
{
    RecruitmentState::Ptr request;
    WorldSession* session;
    std::string spec;
    Clock::time_point deadline;
    uint8 presetSize;
    uint32 memberCount;
};
RecruitmentState state;
std::map<uint32, Pending> pending;
std::map<uint32, uint32> recruitedGroups;
ObjectGuid Guid(uint32 guid) { return ObjectGuid(HIGHGUID_PLAYER, guid); }
void Tell(Player* player, std::string const& text)
{ if (player && player->GetSession()) ChatHandler(player->GetSession()).PSendSysMessage("%s", text.c_str()); }
std::string Trim(std::string const& text)
{
    auto a = text.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return text.substr(a, text.find_last_not_of(" \t\r\n") - a + 1);
}
bool Ready(Player* player)
{
    return player && player->GetSession() && player->IsInWorld() && player->IsAlive() &&
        !player->IsInCombat() && !player->IsTaxiFlying() && !player->IsBeingTeleported() &&
        !player->InBattleGround() && !player->InArena() && !player->GetGroupInvite();
}
bool PartyReady(Player* master)
{
    if (!Ready(master) || (master->GetPlayerbotAI() && !master->GetPlayerbotAI()->IsRealPlayer())) return false;
    Group* group = master->GetGroup();
    return !group || (!group->IsBattleGroup() && group->IsLeader(master->GetObjectGuid()));
}
Player* CurrentMaster(Pending const& p)
{
    Player* master = sObjectMgr.GetPlayer(Guid(p.request->master));
    if (!PartyReady(master) || master->GetSession() != p.session ||
        master->GetSession()->GetAccountId() != p.request->account || Clock::now() >= p.deadline) return nullptr;
    Group* group = master->GetGroup();
    if ((group ? group->GetId() : 0) != p.request->group) return nullptr;
    if (group && group->IsFull()) return nullptr;
    if (p.presetSize && (master->GetSession()->GetSecurity() < SEC_GAMEMASTER ||
        (group ? group->GetMembersCount() : 1) != p.memberCount)) return nullptr;
    return master;
}
void Drop(uint32 masterGuid, std::string const& reason)
{
    auto it = pending.find(masterGuid);
    if (it == pending.end()) return;
    auto request = it->second.request;
    Player* master = sObjectMgr.GetPlayer(Guid(masterGuid));
    if (master && master->GetSession() == it->second.session && !reason.empty()) Tell(master, reason);
    sRandomPlayerbotMgr.CancelPlayerBotLogin(request->bot, request->owner);
    state.Release(request);
    pending.erase(it);
}
std::string StartRecruitment(Player* master, BotSpecialization const* spec, uint8 presetSize)
{
    // Ensure logout/destruction cancels this player's request even when autologin is disabled.
    if (!master->GetPlayerbotMgr()) master->CreatePlayerbotMgr();
    std::ostringstream accounts;
    bool first = true;
    for (uint32 account : sPlayerbotAIConfig.randomBotAccounts)
    {
        if (!account || account == master->GetSession()->GetAccountId()) continue;
        if (!first) accounts << ',';
        first = false; accounts << account;
    }
    if (first) return "专用机器人账号池为空。";
    uint32 const weight = sRandomItemMgr.GetSpecId(spec->classId, spec->gearName);
    if (!weight)
        return "指定专精缺少装备权重配置。";

    std::vector<uint32> candidates;
    std::map<uint32, bool> chestCandidatesByLevel;
    bool missingPreparation = false;
    // `ai_playerbot_random_bots ... event='add'` is the exact pool `RandomPlayerbotMgr::GetBots()`
    // exposes (that accessor is private); folding it into the same query keeps this one SQL and
    // still excludes bots that are in the current rotation pool.
    std::string const levelFilter = presetSize ? " AND c.level=" + std::to_string(master->GetLevel()) : "";
    auto result = CharacterDatabase.PQuery(
        "SELECT c.guid,c.race,c.level FROM characters c WHERE c.class='%u'%s AND c.online=0 AND c.account IN (%s) "
        "AND NOT EXISTS (SELECT 1 FROM group_member gm WHERE gm.memberGuid=c.guid) "
        "AND NOT EXISTS (SELECT 1 FROM ai_playerbot_random_bots a WHERE a.bot=c.guid AND a.owner=0 AND a.event='add')",
        uint32(spec->classId), levelFilter.c_str(), accounts.str().c_str());
    if (result) do
    {
        Field* fields = result->Fetch(); uint32 guid = fields[0].GetUInt32();
        if (Player::TeamForRace(fields[1].GetUInt8()) != master->GetTeam() || state.ForBot(guid) ||
            simscenario::IsBotReserved(guid) ||
            sObjectMgr.GetPlayer(Guid(guid), false) || sRandomPlayerbotMgr.HasPendingBotLogin(guid) || sRandomPlayerbotMgr.GetPlayerBot(guid)) continue;
        uint32 const level = fields[2].GetUInt32();
        // The core grants the first talent point at level 10.
        if (level < 10)
        {
            missingPreparation = true;
            continue;
        }
        // Max-level public bots use fixed loadouts. Lower levels need an exact-level
        // equipment cache, and the specialization transaction requires the chest slot.
        if (level < DEFAULT_MAX_LEVEL)
        {
            auto [cached, inserted] = chestCandidatesByLevel.try_emplace(level, false);
            if (inserted)
            {
                auto const usableChest = [&](uint32 entry)
                {
                    ItemPrototype const* proto = sObjectMgr.GetItemPrototype(entry);
                    return proto && proto->Class == ITEM_CLASS_ARMOR
                        && proto->RequiredLevel <= level && !proto->Duration
                        && sRandomItemMgr.CanEquipArmor(spec->classId, weight, level, proto)
                        && sRandomItemMgr.GetStatWeight(entry, weight) > 0;
                };
                for (uint32 quality = ITEM_QUALITY_NORMAL; quality <= ITEM_QUALITY_EPIC; ++quality)
                {
                    auto const items = sRandomItemMgr.Query(level, spec->classId, weight, EQUIPMENT_SLOT_CHEST, quality);
                    if (std::any_of(items.begin(), items.end(), usableChest))
                    {
                        cached->second = true;
                        break;
                    }
                }
            }
            if (!cached->second)
            {
                missingPreparation = true;
                continue;
            }
        }
        candidates.push_back(guid);
    } while (result->NextRow());
    std::string const noCandidate = presetSize ? "没有空闲、同阵营、同等级的该职业离线机器人。" :
                                             "没有空闲、同阵营的该职业离线机器人。";
    if (candidates.empty())
        return missingPreparation ? "没有能准备该专精的空闲同阵营机器人，现有候选等级过低或缺少对应等级的装备。" : noCandidate;
    // Uniform sampling without replacement: the SQL already filtered the pool, but a quarantined
    // bot's marker may not be readable from the DB yet (async SetValue). Only the drawn candidates
    // pay a GetValue (one cached event load each), never the whole candidate list.
    uint32 guid = 0;
    while (!candidates.empty())
    {
        size_t pick = urand(0, uint32(candidates.size() - 1));
        uint32 candidate = candidates[pick];
        candidates[pick] = candidates.back();
        candidates.pop_back();
        if (simscenario::IsBotReserved(candidate)) continue;
        if (sRandomPlayerbotMgr.GetValue(candidate, "specQuarantine")) continue;
        guid = candidate;
        break;
    }
    if (!guid) return noCandidate + "候选均已被隔离或正在仿真中。";
    auto request = state.Begin(master->GetGUIDLow(), guid, master->GetSession()->GetAccountId(), master->GetGroup() ? master->GetGroup()->GetId() : 0);
    if (!request) return "候选已被其他招募占用，请重试。";
    Group* group = master->GetGroup();
    pending.emplace(master->GetGUIDLow(), Pending{request, master->GetSession(), spec->key,
        Clock::now() + std::chrono::seconds(90), presetSize, group ? group->GetMembersCount() : 1});
    sRandomPlayerbotMgr.AddPlayerBot(guid, master->GetSession()->GetAccountId(), request->owner);
    if (!sRandomPlayerbotMgr.HasPendingBotLogin(guid))
    { Drop(master->GetGUIDLow(), ""); return "登录请求未能提交，请稍后重试。"; }
    return std::string("已随机选中离线机器人，正在上线并准备") + spec->name + "；准备完成后加入你的队伍。";
}

template<std::size_t N>
std::string ContinueRaid(Player* master, std::array<char const*, N> const& roster)
{
    static_assert(N % MAX_GROUP_SIZE == 0 && N / MAX_GROUP_SIZE + 1 < MAX_RAID_SUBGROUPS);
    constexpr uint8 leaderGroup = N / MAX_GROUP_SIZE;
    std::string const preset = std::to_string(N) + "p";
    std::array<ObjectGuid, N> members{};
    Group* group = master->GetGroup();
    if (group)
    {
        for (auto const& slot : group->GetMemberSlots())
        {
            if (slot.guid == master->GetObjectGuid()) continue;
            Player* member = sObjectMgr.GetPlayer(slot.guid);
            BotSpecialization const* spec = Ready(member) && member->GetPlayerbotAI()
                && !member->GetPlayerbotAI()->IsRealPlayer() && member->GetLevel() == master->GetLevel()
                && sPlayerbotAIConfig.IsInRandomAccountList(member->GetSession()->GetAccountId())
                ? GearSpecialization(member) : nullptr;
            if (!spec) return preset + " 要求现有团员为在线、存活、脱战的同等级公共机器人，真人队长除外。";
            auto entry = std::find_if(roster.begin(), roster.end(),
                [&](char const* key) { return std::string_view(key) == spec->key; });
            if (entry == roster.end()) return "现有机器人不在 " + preset + " 阵容中：" + member->GetName();
            std::size_t target = N;
            for (std::size_t index = 0; index < N; ++index)
            {
                if (!members[index].IsEmpty() || std::string_view(roster[index]) != spec->key) continue;
                if (target == N) target = index;
                // Keep identical profiles in their existing subgroup when possible.
                if (index / MAX_GROUP_SIZE == slot.group) { target = index; break; }
            }
            if (target == N) return preset + " 阵容中专精人数超额：" + spec->name;
            members[target] = slot.guid;
        }
        if (!group->IsRaidGroup())
        {
            WorldPacket convert;
            master->GetSession()->HandleGroupRaidConvertOpcode(convert);
            if (!group->IsRaidGroup()) return "核心拒绝转换团队，" + preset + " 招募已停止。";
        }
        std::vector<std::pair<ObjectGuid, uint8>> placements{{master->GetObjectGuid(), leaderGroup}};
        for (std::size_t slot = 0; slot < members.size(); ++slot)
            if (!members[slot].IsEmpty())
                placements.emplace_back(members[slot], uint8(slot / MAX_GROUP_SIZE));
        auto move = [&](ObjectGuid guid, uint8 subgroup)
        {
            group->ChangeMembersGroup(guid, subgroup, false);
            return group->GetMemberGroup(guid) == subgroup;
        };
        for (;;)
        {
            bool misplaced = false, moved = false;
            for (auto const& placement : placements)
            {
                if (group->GetMemberGroup(placement.first) == placement.second) continue;
                misplaced = true;
                if (!group->HasFreeSlotSubGroup(placement.second)) continue;
                if (!move(placement.first, placement.second))
                { group->SendUpdate(); return "核心未完成 " + preset + " 小队分配，招募已停止。"; }
                moved = true;
            }
            if (!misplaced) break;
            if (moved) continue;
            // Break a cycle of full subgroups with one spare slot; never overfill a subgroup.
            auto blocked = std::find_if(placements.begin(), placements.end(), [&](auto const& placement)
                { return group->GetMemberGroup(placement.first) != placement.second; });
            bool staged = false;
            for (uint8 temporary = leaderGroup + 1; temporary < MAX_RAID_SUBGROUPS; ++temporary)
                if (group->HasFreeSlotSubGroup(temporary))
                {
                    staged = move(blocked->first, temporary);
                    break;
                }
            if (!staged)
            { group->SendUpdate(); return "无法腾出 " + preset + " 小队调整位置，招募已停止。"; }
        }
        group->SendUpdate();
    }
    auto vacant = std::find_if(members.begin(), members.end(), [](ObjectGuid const& guid) { return guid.IsEmpty(); });
    if (vacant == members.end()) return preset + " 阵容已就绪。前 " + std::to_string(leaderGroup) +
        " 个小队各有 5 个机器人，真人队长在第 " + std::to_string(leaderGroup + 1) + " 小队。";
    return StartRecruitment(master, FindBotSpecialization(roster[vacant - members.begin()]), uint8(N));
}

std::string ContinuePreset(Player* master, uint8 presetSize)
{
    return presetSize == raid25p.size() ? ContinueRaid(master, raid25p) : ContinueRaid(master, raid10p);
}
}

std::string RecruitBot(Player* master, std::string const& argument)
{
    if (!master || !master->GetSession() || !sPlayerbotAIConfig.enabled) return "机器人系统未开启，或玩家已离线。";
    std::string const arg = Trim(argument);
    if (arg.empty()) return "用法：.添加 <专精>；.添加 10p / 25p（GM）；.添加 状态；.添加 取消。可选专精：" + BotSpecializationHelp();
    auto request = pending.find(master->GetGUIDLow());
    if (arg == "状态")
        return request == pending.end() ? "当前没有等待中的招募。" :
            (request->second.presetSize ? std::to_string(request->second.presetSize) + "p 正在准备：" :
                "正在等待机器人上线并完整准备专精：") + request->second.spec + "。";
    if (arg == "取消")
    {
        if (request == pending.end()) return "当前没有等待中的招募。";
        Drop(master->GetGUIDLow(), "");
        return "已取消招募，迟到的登录结果不会再入队。";
    }
    AccountTypes const security = master->GetSession()->GetSecurity();
    if ((arg == "10p" || arg == "25p") && security < SEC_GAMEMASTER) return ".添加 " + arg + " 需要 GM 权限。";
    if (!PlayerbotHolder::CheckPlayerBotCommand(master, security, "添加", "", ObjectGuid())) return "未获准使用招募命令。";
    if (!PartyReady(master)) return "请由脱战、存活且未传送的真人队长招募。";
    if (request != pending.end()) return "已有招募等待中，请使用 .添加 状态 或 .添加 取消。";
    if (arg == "10p" || arg == "25p") return ContinuePreset(master, arg == "25p" ? raid25p.size() : raid10p.size());
    auto spec = FindBotSpecialization(arg);
    if (!spec) return "未知或含糊的专精。可选专精：" + BotSpecializationHelp();
    if (Group* group = master->GetGroup(); group && group->IsFull())
        return group->IsRaidGroup() ? "团队已满。" : "五人小队已满，请先转换为团队再继续招募。";
    return StartRecruitment(master, spec, 0);
}

int FinishBotRecruitment(Player* bot)
{
    if (!bot) return 0;
    auto request = state.ForBot(bot->GetGUIDLow());
    if (!request) return 0;
    auto it = pending.find(request->master);
    if (it == pending.end() || it->second.request != request) return -1;
    Pending task = it->second;
    Player* master = CurrentMaster(task);
    auto spec = FindBotSpecialization(task.spec);
    std::string error;
    // Only the invite/group this request created may be cleaned up. A bot that already joined
    // (accept succeeded) is removed from that group when a later check fails, never from a
    // different group it may have been handed to.
    Group* offered = nullptr;
    uint32 offeredId = 0;
    auto fail = [&](std::string const& message)
    {
        if (offered)
        {
            if (bot->GetGroupInvite() == offered) bot->UninviteFromGroup();
            // Pointer identity only: the offer may already be freed by the core. A solo master's
            // group is created inside HandleGroupAcceptOpcode, so its id is assigned (and captured)
            // there rather than before the accept.
            Group* current = bot->GetGroup();
            if (current && (current == offered || (offeredId && current->GetId() == offeredId)))
                current->RemoveMember(bot->GetObjectGuid(), 0);
        }
        Drop(request->master, "招募失败：" + message);
        return -1;
    };
    if (!bot->GetSession() || !master || !spec || !bot->GetPlayerbotAI() || !Ready(bot) || bot->getClass() != spec->classId ||
        bot->GetGroup() || bot->GetGroupInvite() ||
        bot->GetTeam() != master->GetTeam() || (task.presetSize && bot->GetLevel() != master->GetLevel()) ||
        !sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId()) ||
        bot->GetSession()->GetAccountId() == master->GetSession()->GetAccountId()) return fail("玩家、队伍或候选状态已变化。");
    // Re-check quarantine on the selected bot only: a restore failure writes it on the world
    // thread, so the in-memory cache is authoritative even before the async DB write lands.
    if (sRandomPlayerbotMgr.GetValue(bot, "specQuarantine")) return fail("候选已在隔离池，需管理员恢复后才能招募。");
    if (simscenario::IsBotReserved(bot->GetGUIDLow())) return fail("候选已被仿真场景占用。");
    if (!ApplyBotSpecialization(bot, *spec, error)) return fail(error);
    master = CurrentMaster(task);
    if (!master) return fail("准备期间队伍或玩家状态发生变化。");
    if (!bot->GetPlayerbotAI()->GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_INVITE, false, master)) return fail("该机器人未通过正常队伍邀请条件。");
    WorldPacket invite; invite << bot->GetName() << uint32(0);
    master->GetSession()->HandleGroupInviteOpcode(invite);
    offered = bot->GetGroupInvite();
    if (!offered || offered->GetLeaderGuid() != master->GetObjectGuid() || offered->IsFull()) return fail("核心拒绝邀请或队伍已满。");
    offeredId = offered->GetId();
    // The normal action also resets strategies and runs update gear. Use its exact
    // security gate and core accept opcode, but preserve the fully verified profile.
    WorldPacket accept; accept << uint32(0);
    bot->GetSession()->HandleGroupAcceptOpcode(accept);
    // The core creates a solo master's group inside the accept opcode, and Group::Create is what
    // assigns the real group id. Re-read the id from the very group this request invited into,
    // only after the bot is confirmed to be in it, so cleanup can never target another group.
    if (bot->GetGroup() && bot->GetGroup() == offered) offeredId = bot->GetGroup()->GetId();
    if (!bot->GetGroup() || bot->GetGroup()->GetId() != offeredId || bot->GetGroup() != master->GetGroup()) return fail("核心接纳后未确认同队。");
    offered = nullptr;
    bot->GetPlayerbotAI()->InitializeGroupBehavior(master);
    bot->GetPlayerbotAI()->DoSpecificAction("reset raids", Event("recruitment", "", master), true);
    // The atomic profile already verified equipment; do not rerandomize it here.
    recruitedGroups[bot->GetGUIDLow()] = offeredId;
    state.Release(request); pending.erase(request->master);
    Tell(master, std::string("招募成功：") + bot->GetName() + "（" + spec->name + "）已入队。机器人位于原上线位置，可按正常召唤规则召唤。");
    if (task.presetSize) Tell(master, ContinuePreset(master, task.presetSize));
    return 1;
}

std::string RespecializeGroupBot(Player* master, std::string const& argument)
{
    if (!master || !master->GetSession() || !sPlayerbotAIConfig.enabled) return "机器人系统未开启。";
    auto spec = FindBotSpecialization(Trim(argument));
    if (!spec) return "选中本队机器人后使用 .切天赋 <专精>。可选专精：" + BotSpecializationHelp();
    Group* group = master->GetGroup();
    Player* bot = master->GetTarget() && master->GetTarget()->IsPlayer() ? static_cast<Player*>(master->GetTarget()) : nullptr;
    if (!group || !group->IsLeader(master->GetObjectGuid()) || !bot || bot == master || !bot->GetPlayerbotAI() || !bot->GetSession() ||
        bot->GetPlayerbotAI()->IsRealPlayer() || bot->GetGroup() != group || bot->getClass() != spec->classId ||
        !sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId()) ||
        bot->GetSession()->GetAccountId() == master->GetSession()->GetAccountId()) return "只能由队长给选中的本队专用机器人切换本职业专精。";
    if (!PlayerbotHolder::CheckPlayerBotCommand(master, master->GetSession()->GetSecurity(), "切天赋", bot->GetName(), bot->GetObjectGuid())) return "未获准切换该机器人的专精。";
    for (auto const& slot : group->GetMemberSlots())
    { Player* member = sObjectMgr.GetPlayer(slot.guid); if (!Ready(member)) return "请等待全队存活、脱战，且不在飞行或传送中后切天赋。"; }
    std::string error;
    if (!ApplyBotSpecialization(bot, *spec, error)) return "切换失败：" + error;
    return std::string(bot->GetName()) + "已完整切换为" + spec->name + "（天赋、装备和策略已校验）。";
}

void UpdateBotRecruitment()
{
    std::vector<uint32> expired;
    for (auto const& item : pending)
        if (!CurrentMaster(item.second) || !sRandomPlayerbotMgr.HasPendingBotLogin(item.second.request->bot)) expired.push_back(item.first);
    for (uint32 master : expired) Drop(master, "招募已取消或超时：玩家、队伍或登录请求状态已变化。");

    // This runs on the world thread, before the random bot holder traverses its sessions.
    for (auto it = recruitedGroups.begin(); it != recruitedGroups.end();)
    {
        Player* bot = sRandomPlayerbotMgr.GetPlayerBot(it->first);
        if (!bot || !bot->GetSession() || !bot->GetPlayerbotAI())
        {
            it = recruitedGroups.erase(it);
            continue;
        }

        Group* group = bot->GetOriginalGroup();
        if (!group) group = bot->GetGroup();
        if ((group && group->GetId() == it->second) || bot->IsBeingTeleported()
            || bot->HasPendingBotDungeonExit()
            || bot->GetSession()->isLogingOut())
        {
            ++it;
            continue;
        }

        uint32 const guid = it->first;
        it = recruitedGroups.erase(it);
        bot->GetPlayerbotAI()->SetMaster(nullptr);
        sRandomPlayerbotMgr.LogoutPlayerBot(guid);
    }
}
void CancelBotRecruitmentForMaster(unsigned int masterGuid, Player* /*master*/)
{
    Drop(masterGuid, "");

}

bool IsBotRecruitmentReserved(unsigned int guid)
{
    return state.ForBot(guid) != nullptr;
}
}
