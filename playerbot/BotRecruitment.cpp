#include "playerbot/playerbot.h"
#include "BotRecruitment.h"
#include "BotSpecialization.h"
#include "RecruitmentState.h"
#include "PlayerbotMgr.h"
#include "RandomPlayerbotMgr.h"
#include "PlayerbotAIConfig.h"
#include "PlayerbotSecurity.h"
#include "SimScenario.h"
#include "Groups/Group.h"
#include "Chat/Chat.h"
#include <algorithm>
#include <chrono>
#include <map>
#include <sstream>
#include <vector>

namespace playerbot
{
namespace
{
using Clock = std::chrono::steady_clock;
struct Pending
{
    RecruitmentState::Ptr request;
    WorldSession* session;
    std::string spec;
    Clock::time_point deadline;
};
struct Recruited { uint32 master; WorldSession* session; uint32 group; };
RecruitmentState state;
std::map<uint32, Pending> pending;
std::map<uint32, Recruited> recruited;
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
    return !group || (!group->IsRaidGroup() && group->IsLeader(master->GetObjectGuid()) && group->GetMembersCount() < 5);
}
Player* CurrentMaster(Pending const& p)
{
    Player* master = sObjectMgr.GetPlayer(Guid(p.request->master));
    if (!PartyReady(master) || master->GetSession() != p.session ||
        master->GetSession()->GetAccountId() != p.request->account || Clock::now() >= p.deadline) return nullptr;
    Group* group = master->GetGroup();
    if ((group ? group->GetId() : 0) != p.request->group) return nullptr;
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
}

std::string RecruitBot(Player* master, std::string const& argument)
{
    if (!master || !master->GetSession() || !sPlayerbotAIConfig.enabled) return "机器人系统未开启，或玩家已离线。";
    std::string arg = Trim(argument);
    if (arg.empty()) return "用法：.添加 <专精>，例如 .添加 防战；.添加 状态；.添加 取消。可选专精：" + BotSpecializationHelp();
    if (arg == "状态")
    {
        auto it = pending.find(master->GetGUIDLow());
        return it == pending.end() ? "当前没有等待中的招募。" : "正在等待机器人上线并完整准备专精：" + it->second.spec + "。";
    }
    if (arg == "取消")
    {
        if (!pending.count(master->GetGUIDLow())) return "当前没有等待中的招募。";
        Drop(master->GetGUIDLow(), ""); return "已取消招募，迟到的登录结果不会再入队。";
    }
    if (!PlayerbotHolder::CheckPlayerBotCommand(master, master->GetSession()->GetSecurity(), "添加", "", ObjectGuid())) return "未获准使用招募命令。";
    auto spec = FindBotSpecialization(arg);
    if (!spec) return "未知或含糊的专精。可选专精：" + BotSpecializationHelp();
    if (!PartyReady(master)) return "请由普通五人队队长在脱战、存活且未传送时招募；队伍须有空位。";
    if (pending.count(master->GetGUIDLow())) return "已有招募等待中，请使用 .添加 状态 或 .添加 取消。";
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
    std::vector<uint32> candidates;
    // `ai_playerbot_random_bots ... event='add'` is the exact pool `RandomPlayerbotMgr::GetBots()`
    // exposes (that accessor is private); folding it into the same query keeps this one SQL and
    // still excludes bots that are in the current rotation pool.
    auto result = CharacterDatabase.PQuery("SELECT c.guid,c.race FROM characters c WHERE c.class='%u' AND c.level='%u' AND c.online=0 AND c.account IN (%s) AND NOT EXISTS (SELECT 1 FROM group_member gm WHERE gm.memberGuid=c.guid) AND NOT EXISTS (SELECT 1 FROM ai_playerbot_random_bots a WHERE a.bot=c.guid AND a.owner=0 AND a.event='add')", uint32(spec->classId), master->GetLevel(), accounts.str().c_str());
    if (result) do
    {
        Field* fields = result->Fetch(); uint32 guid = fields[0].GetUInt32();
        if (Player::TeamForRace(fields[1].GetUInt8()) != master->GetTeam() || state.ForBot(guid) ||
            simscenario::IsBotReserved(guid) ||
            sObjectMgr.GetPlayer(Guid(guid), false) || sRandomPlayerbotMgr.HasPendingBotLogin(guid) || sRandomPlayerbotMgr.GetPlayerBot(guid)) continue;
        candidates.push_back(guid);
    } while (result->NextRow());
    if (candidates.empty()) return "没有空闲、同阵营、同等级的该职业离线机器人；不会抢用在线角色、玩家小号或仿真占用的机器人。";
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
    if (!guid) return "没有空闲、同阵营、同等级的该职业离线机器人；候选均已被隔离或正在仿真中。";
    auto request = state.Begin(master->GetGUIDLow(), guid, master->GetSession()->GetAccountId(), master->GetGroup() ? master->GetGroup()->GetId() : 0);
    if (!request) return "候选已被其他招募占用，请重试。";
    pending.emplace(master->GetGUIDLow(), Pending{request, master->GetSession(), spec->key, Clock::now() + std::chrono::seconds(90)});
    sRandomPlayerbotMgr.AddPlayerBot(guid, master->GetSession()->GetAccountId(), request->owner);
    if (!sRandomPlayerbotMgr.HasPendingBotLogin(guid))
    { Drop(master->GetGUIDLow(), ""); return "登录请求未能提交，请稍后重试。"; }
    return std::string("已随机选中离线机器人，正在上线并准备") + spec->name + "；准备完成后加入你的队伍。";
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
        bot->GetTeam() != master->GetTeam() || bot->GetLevel() != master->GetLevel() ||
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
    if (!offered || offered->GetLeaderGuid() != master->GetObjectGuid() || offered->IsRaidGroup() || offered->GetMembersCount() >= 5) return fail("核心拒绝邀请或队伍已满。");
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
    bot->GetPlayerbotAI()->SetMaster(master);
    bot->GetPlayerbotAI()->ChangeStrategy("+follow,-lfg,-bg", BotState::BOT_STATE_NON_COMBAT);
    bot->GetPlayerbotAI()->AllowActivity(ALL_ACTIVITY, true);
    bot->GetPlayerbotAI()->SetActionDuration(2000);
    recruited.emplace(bot->GetGUIDLow(), Recruited{request->master, task.session, bot->GetGroup()->GetId()});
    state.Release(request); pending.erase(request->master);
    Tell(master, std::string("招募成功：") + bot->GetName() + "（" + spec->name + "）已入队。机器人位于原上线位置，可按正常召唤规则召唤。");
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
    std::vector<uint32> logout;
    for (auto it = recruited.begin(); it != recruited.end(); )
    {
        Player* bot = sRandomPlayerbotMgr.GetPlayerBot(it->first);
        Player* master = sObjectMgr.GetPlayer(Guid(it->second.master));
        if (!bot) { it = recruited.erase(it); continue; }
        Player* currentMaster = bot->GetPlayerbotAI() ? bot->GetPlayerbotAI()->GetMaster() : nullptr;
        if (currentMaster && currentMaster != master && bot->GetGroup())
        {
            bool handedOver = false;
            for (auto const& slot : bot->GetGroup()->GetMemberSlots())
            {
                Player* member = sObjectMgr.GetPlayer(slot.guid);
                if (member && member == currentMaster && member->isRealPlayer()) { handedOver = true; break; }
            }
            if (handedOver) { it = recruited.erase(it); continue; }
        }
        if (!master || master->GetSession() != it->second.session || !bot->GetGroup() || master->GetGroup() != bot->GetGroup())
        { logout.push_back(it->first); it = recruited.erase(it); }
        else ++it;
    }
    for (uint32 guid : logout)
    {
        Player* bot = sRandomPlayerbotMgr.GetPlayerBot(guid);
        if (bot)
        {
            if (bot->GetGroup()) bot->GetGroup()->RemoveMember(bot->GetObjectGuid(), 0);
            if (bot->GetPlayerbotAI()) bot->GetPlayerbotAI()->SetMaster(nullptr);
            sRandomPlayerbotMgr.LogoutPlayerBot(guid);
        }
    }
}
void CancelBotRecruitmentForMaster(unsigned int masterGuid, Player* master)
{
    Drop(masterGuid, "");
    for (auto& item : recruited)
    {
        if (item.second.master != masterGuid) continue;
        item.second.session = nullptr; // mark for removal outside a holder-map traversal
        Player* bot = sRandomPlayerbotMgr.GetPlayerBot(item.first);
        if (bot && bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->GetMaster() == master)
            bot->GetPlayerbotAI()->SetMaster(nullptr);
    }
}

bool IsBotRecruitmentReserved(unsigned int guid)
{
    return state.ForBot(guid) != nullptr;
}
}
