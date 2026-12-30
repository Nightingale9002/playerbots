#include "playerbot/playerbot.h"
#include "BotRecruitment.h"
#include "BotSpecialization.h"
#include "AiFactory.h"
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
#include <limits>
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
    "fire", "destro", "elemental", "discipline", "protpal"
};
constexpr std::array<char const*, 25> raid25p = {
    "protpal", "hpal", "rdruid", "discipline", "holy",
    "bear", "rsham", "combat", "bm", "fury",
    "bear", "rsham", "bm", "bm", "bm",
    "elemental", "destro", "destro", "destro", "rdruid",
    "elemental", "destro", "destro", "fire", "arcane"
};
struct Pending
{
    RecruitmentState::Ptr request;
    WorldSession* session;
    std::string spec;
    Clock::time_point deadline;
    uint8 presetSize;
    uint32 memberCount;
    uint8 fillSize = 0;
    uint8 attempts = 1;
    bool retrying = false;
    Clock::time_point retryAt{};
    std::vector<uint32> attemptedBots{};
};
RecruitmentState state;
std::map<uint32, Pending> pending;
std::map<uint32, uint32> recruitedGroups;
struct DeferredProfile
{
    uint32 groupId, leader;
    WorldSession* session;
    BotSpecialization const* spec; // static profile table
    uint32 originalWeight;
};
std::map<uint32, DeferredProfile> deferredProfiles;
bool TemporaryRecruit(Player* bot)
{
    return bot && bot->GetSession() && bot->GetPlayerbotAI() && !bot->isRealPlayer()
        && sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId())
        && sRandomPlayerbotMgr.GetValue(bot, "always") != uint32(BotAlwaysOnline::ACTIVE);
}
void TrackRecruitedBot(Player* bot, uint32 groupId)
{
    if (!groupId || !TemporaryRecruit(bot)) return;
    recruitedGroups[bot->GetGUIDLow()] = groupId;
    // Keep the recruitment lifetime across server restarts, using the existing event store.
    if (sRandomPlayerbotMgr.GetValue(bot, "recruitedGroup") != groupId)
        sRandomPlayerbotMgr.SetValue(bot, "recruitedGroup", groupId, "", std::numeric_limits<int32>::max());
}
ObjectGuid Guid(uint32 guid) { return ObjectGuid(HIGHGUID_PLAYER, guid); }
void Tell(Player* player, std::string const& text)
{ if (player && player->GetSession()) ChatHandler(player->GetSession()).PSendSysMessage("%s", text.c_str()); }
std::string Trim(std::string const& text)
{
    auto a = text.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return text.substr(a, text.find_last_not_of(" \t\r\n") - a + 1);
}
bool ReadyForRespecialization(Player* player)
{
    return player && player->GetSession() && player->IsInWorld() && player->IsAlive() &&
        !player->IsInCombat() && !player->IsTaxiFlying() && !player->IsBeingTeleported() &&
        !player->InBattleGround() && !player->InArena() && !player->GetGroupInvite();
}
bool HasActiveSession(Player const* player)
{
    return player && player->GetSession() && player->GetSession()->GetPlayer() == player &&
        !player->GetSession()->isLogingOut();
}
bool CanRecruit(Player* master)
{
    if (!HasActiveSession(master) || master->InBattleGround() || master->InArena() || master->GetGroupInvite() ||
        (master->GetPlayerbotAI() && !master->GetPlayerbotAI()->IsRealPlayer())) return false;
    Group* group = master->GetGroup();
    return !group || (!group->IsBattleGroup() && group->IsLeader(master->GetObjectGuid()));
}
Player* CurrentMaster(Pending const& p, bool checkDeadline = true)
{
    // A cross-map teleport can temporarily remove an active player from the world.
    Player* master = sObjectMgr.GetPlayer(Guid(p.request->master), false);
    if (!CanRecruit(master) || master->GetSession() != p.session ||
        master->GetSession()->GetAccountId() != p.request->account ||
        (checkDeadline && Clock::now() >= p.deadline)) return nullptr;
    Group* group = master->GetGroup();
    if ((group ? group->GetId() : 0) != p.request->group) return nullptr;
    if (group && group->IsFull()) return nullptr;
    if (p.presetSize && (master->GetSession()->GetSecurity() < SEC_GAMEMASTER ||
        (group ? group->GetMembersCount() : 1) != p.memberCount)) return nullptr;
    if (p.fillSize && (group ? group->GetMembersCount() : 1) != p.memberCount) return nullptr;
    return master;
}
void Drop(uint32 masterGuid, std::string const& reason)
{
    auto it = pending.find(masterGuid);
    if (it == pending.end()) return;
    auto request = it->second.request;
    Player* master = sObjectMgr.GetPlayer(Guid(masterGuid), false);
    if (master && master->GetSession() == it->second.session && !reason.empty()) Tell(master, reason);
    sRandomPlayerbotMgr.CancelPlayerBotLogin(request->bot, request->owner);
    state.Release(request);
    pending.erase(it);
}
bool RetryRecruitment(uint32 masterGuid, std::string const& reason)
{
    auto it = pending.find(masterGuid);
    if (it == pending.end()) return false;
    Pending& task = it->second;
    Player* master = CurrentMaster(task, false);
    if (!master || !sPlayerbotAIConfig.enabled)
    { Drop(masterGuid, "招募已停止：玩家或队伍状态已变化。"); return false; }
    if (task.attempts >= 4)
    { Drop(masterGuid, "招募已停止：" + reason + "；已尝试4个候选，请检查后重新发令。"); return false; }
    if (!task.retrying)
    {
        task.retrying = true;
        task.retryAt = Clock::now() + std::chrono::seconds(3);
        sRandomPlayerbotMgr.CancelPlayerBotLogin(task.request->bot, task.request->owner);
        Tell(master, "招募暂未完成：" + reason + "；3秒后自动换候选重试（第" +
            std::to_string(task.attempts + 1) + "/4次），旧登录请求未回收时先等待。可用 .添加 取消 停止。");
    }
    return true;
}
std::string StartRecruitment(Player* master, BotSpecialization const* spec, uint8 presetSize, uint8 fillSize = 0,
    Pending const* retry = nullptr)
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
    std::string const levelFilter = (presetSize || fillSize) ? " AND c.level=" + std::to_string(master->GetLevel()) : "";
    // The numeric account list can exceed PQuery's fixed formatting buffer.
    std::string const query =
        "SELECT c.guid,c.race,c.level FROM characters c WHERE c.class='" + std::to_string(uint32(spec->classId)) +
        "'" + levelFilter + " AND c.online=0 AND c.account IN (" + accounts.str() + ") "
        "AND NOT EXISTS (SELECT 1 FROM group_member gm WHERE gm.memberGuid=c.guid) "
        "AND NOT EXISTS (SELECT 1 FROM ai_playerbot_random_bots a WHERE a.bot=c.guid AND a.owner=0 AND a.event='add')";
    auto result = CharacterDatabase.Query(query.c_str());
    if (result) do
    {
        Field* fields = result->Fetch(); uint32 guid = fields[0].GetUInt32();
        if (Player::TeamForRace(fields[1].GetUInt8()) != master->GetTeam() || state.ForBot(guid) ||
            (retry && std::find(retry->attemptedBots.begin(), retry->attemptedBots.end(), guid) != retry->attemptedBots.end()) ||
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
    std::string const noCandidate = (presetSize || fillSize) ? "没有空闲、同阵营、同等级的该职业离线机器人。" :
                                             "没有空闲、同阵营的该职业离线机器人。";
    bool const emptyPool = candidates.empty();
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
    // The second mage is optional. Only an exhausted candidate pool changes the job.
    if (!guid && fillSize == 25 && !retry && std::string_view(spec->key) == "arcane")
        return "奥法候选不足，改补毁灭术：" + StartRecruitment(master, FindBotSpecialization("destro"), 0, fillSize);
    if (emptyPool)
        return missingPreparation ? "没有能准备该专精的空闲同阵营机器人，现有候选等级过低或缺少对应等级的装备。" : noCandidate;
    if (!guid) return noCandidate + "候选均已被隔离或正在仿真中。";
    auto request = state.Begin(master->GetGUIDLow(), guid, master->GetSession()->GetAccountId(), master->GetGroup() ? master->GetGroup()->GetId() : 0);
    if (!request) return "候选已被其他招募占用，请重试。";
    Group* group = master->GetGroup();
    pending.emplace(master->GetGUIDLow(), Pending{request, master->GetSession(), spec->key,
        Clock::now() + std::chrono::seconds(90), presetSize, group ? group->GetMembersCount() : 1, fillSize});
    Pending& task = pending.at(master->GetGUIDLow());
    if (retry)
    {
        task.attempts = retry->attempts + 1;
        task.attemptedBots = retry->attemptedBots;
    }
    task.attemptedBots.push_back(guid);
    sRandomPlayerbotMgr.AddPlayerBot(guid, master->GetSession()->GetAccountId(), request->owner);
    if (!sRandomPlayerbotMgr.HasPendingBotLogin(guid))
        return RetryRecruitment(master->GetGUIDLow(), "登录请求未能提交") ?
            "已安排自动重试。" : "登录请求未能提交，招募已停止。";
    return std::string("已随机选中离线机器人，正在上线并准备") + spec->name + "；准备完成后加入你的队伍。";
}

struct FillMember
{
    ObjectGuid guid;
    std::string name;
    Player* player;
    BotSpecialization const* spec;
    BotRole role;
    bool human;
};

FillMember DescribeFillMember(Player* player)
{
    bool const human = !player->GetPlayerbotAI() || player->GetPlayerbotAI()->IsRealPlayer();
    BotRole role;
    if (human)
    {
        BotRoles const roles = AiFactory::GetPlayerRoles(player);
        role = (roles & BOT_ROLE_HEALER) ? Healer : ((roles & BOT_ROLE_TANK) ? Tank : Damage);
    }
    else role = PlayerbotAI::IsHeal(player) ? Healer : (PlayerbotAI::IsTank(player) ? Tank : Damage);
    return {player->GetObjectGuid(), player->GetName(), player,
        human ? PlayerSpecialization(player) : GearSpecialization(player), role, human};
}

bool FixedFillSeat(std::size_t size, std::size_t seat, BotSpecialization const& spec, bool preset = false)
{
    // Keep the supported 25-player ranged-tank and misdirection profiles available.
    return spec.role != Damage || (size == 25 &&
        (seat == 12 || seat == 13 || seat == 14 || seat == 16 || seat == 17 ||
         (preset ? seat == 24 : std::string_view(spec.key) == "fire")));
}

bool FitsFillSeat(FillMember const& member, BotSpecialization const& spec, std::size_t size, std::size_t seat)
{
    if (size == 25)
    {
        if (seat == 10) return member.role == Tank && member.player->getClass() == spec.classId;
        // Human mages cannot take automated Blizzard rotations.
        if (std::string_view(spec.key) == "fire")
            return !member.human && member.role == Damage && member.spec && std::string_view(member.spec->key) == spec.key;
        if (seat == 12 || seat == 13 || seat == 14 || seat == 16 || seat == 17)
            return member.role == Damage && member.player->getClass() == spec.classId;
    }
    // Extra human tanks/healers can occupy a flexible seat without changing their specialization.
    return spec.role == Damage || member.role == spec.role;
}

template<std::size_t N>
std::vector<int> PlanFillSeats(std::array<char const*, N> const& roster, std::vector<FillMember> const& members)
{
    // First reserve human class/role quotas. Existing and future bots only use the
    // remaining seats. Boss duty selection is separate from roster composition.
    constexpr int forbidden = 10000000;
    std::vector<int> humanSeats(N, -1);
    std::vector<std::size_t> order;
    for (bool human : {true, false})
        for (std::size_t member = 0; member < members.size(); ++member)
            if (members[member].human == human) order.push_back(member);
    for (bool humanPass : {true, false})
    {
        auto cost = [&](std::size_t row, std::size_t seat)
        {
            std::size_t const index = row < order.size() ? order[row] : members.size();
            if (!humanPass && humanSeats[seat] >= 0)
                return index == std::size_t(humanSeats[seat]) ? 0 : forbidden;
            if (!humanPass && index < members.size() && members[index].human) return forbidden;
            auto spec = FindBotSpecialization(roster[seat]);
            bool const fixed = FixedFillSeat(N, seat, *spec);
            // Empty rows have no profile. Penalizing a vacant flexible seat
            // moved an exact match out of its fixed slot and recruited it twice.
            if (index >= members.size() || (humanPass && !members[index].human)) return 0;
            auto const& member = members[index];
            // Reserve the offline member's seat while prioritizing known roles for fixed slots.
            if (!member.player) return fixed ? 1000000 : 0;
            if (!FitsFillSeat(member, *spec, N, seat)) return forbidden;
            int const profile = member.spec && std::string_view(member.spec->key) == spec->key ? 0 :
                (member.player->getClass() == spec->classId ? 100 : 10000);
            // Prefer a second automated caster when another flexible DPS seat is open.
            if (N == 25 && member.human && std::string_view(spec->key) == "arcane")
                return 200000;
            return profile + (member.role == spec->role ? 0 : 100000) +
                (member.human ? (fixed ? 20 : 0) : (fixed ? 0 : 300));
        };
        std::vector<int> u(N + 1), v(N + 1), matched(N + 1), previous(N + 1);
        for (std::size_t row = 1; row <= N; ++row)
        {
            matched[0] = int(row);
            std::size_t column = 0;
            std::vector<int> minimum(N + 1, forbidden * 2);
            std::vector<bool> visited(N + 1, false);
            do
            {
                visited[column] = true;
                int const current = matched[column];
                int delta = forbidden * 2;
                std::size_t next = 0;
                for (std::size_t candidate = 1; candidate <= N; ++candidate)
                {
                    if (visited[candidate]) continue;
                    int const reduced = cost(current - 1, candidate - 1) - u[current] - v[candidate];
                    if (reduced < minimum[candidate]) { minimum[candidate] = reduced; previous[candidate] = int(column); }
                    if (minimum[candidate] < delta) { delta = minimum[candidate]; next = candidate; }
                }
                for (std::size_t candidate = 0; candidate <= N; ++candidate)
                    if (visited[candidate]) { u[matched[candidate]] += delta; v[candidate] -= delta; }
                    else minimum[candidate] -= delta;
                column = next;
            } while (matched[column]);
            do
            {
                std::size_t const next = previous[column];
                matched[column] = matched[next];
                column = next;
            } while (column);
        }
        std::vector<int> seats(N, -1);
        for (std::size_t seat = 0; seat < N; ++seat)
            if (std::size_t(matched[seat + 1]) <= members.size() &&
                (!humanPass || members[order[matched[seat + 1] - 1]].human))
            {
                int const row = matched[seat + 1] - 1;
                if (cost(row, seat) >= forbidden) return {};
                seats[seat] = int(order[row]);
            }
        if (humanPass) humanSeats = seats;
        else return seats;
    }
    return {};
}

// [2026-12-17 站长口径] .添加 10p/25p 的每个预设席位都必须由实际专精/职业/职责都对上的成员占据：
// 只按人数或职责级灵活匹配会出现"奥法占火法席、少招火法"的漂移（live-16）。
// .补位25 仍使用上面的 PlanFillSeats，保持原补位规则不变。
template<std::size_t N>
std::vector<int> PlanPresetSeats(std::array<char const*, N> const& roster, std::vector<FillMember> const& members)
{
    std::vector<int> seats(N, -1);
    if (members.size() > N) return {};
    std::vector<bool> used(members.size(), false);
    for (std::size_t seat = 0; seat < N; ++seat)
    {
        BotSpecialization const* spec = FindBotSpecialization(roster[seat]);
        if (!spec) return {};
        for (std::size_t index = 0; index < members.size(); ++index)
        {
            if (used[index]) continue;
            FillMember const& member = members[index];
            if (!member.spec || std::string_view(member.spec->key) != spec->key ||
                member.player->getClass() != spec->classId || member.role != spec->role) continue;
            seats[seat] = int(index);
            used[index] = true;
            break;
        }
    }
    for (bool matched : used)
        if (!matched) return {};
    return seats;
}

void AnnounceFill(Player* master, std::vector<FillMember> const& members)
{
    Group* group = master->GetGroup();
    Player* speaker = master;
    for (auto const& member : members)
        if (member.player && !member.human && (speaker == master || member.player->GetGUIDLow() < speaker->GetGUIDLow()))
            speaker = member.player;
    auto say = [&](std::string const& text)
    {
        WorldPacket packet;
        ChatHandler::BuildChatPacket(packet, CHAT_MSG_RAID, text.c_str(), LANG_UNIVERSAL, CHAT_TAG_NONE,
            speaker->GetObjectGuid(), speaker->GetName());
        group->BroadcastPacket(packet, true);
    };
    say("补位完成：全团共 " + std::to_string(members.size()) + " 人，已分配小队。先识别真人职业和职责，bot补足空缺。以下为常规职责；开怪另行下令。");
    for (uint8 subgroup = 0; subgroup < members.size() / MAX_GROUP_SIZE; ++subgroup)
    {
        std::string const prefix = "第" + std::to_string(subgroup + 1) + "队：";
        std::string line = prefix;
        for (auto const& member : members)
        {
            if (group->GetMemberGroup(member.guid) != subgroup) continue;
            std::string const item = !member.player ? "（离线，职责待确认） " :
                (member.human ? member.name : std::string()) + "（" +
                (member.human ? "真人/" : "bot/") +
                (member.role == Tank ? "坦克" : (member.role == Healer ? "治疗" : "输出")) + "）" +
                (member.spec ? member.spec->name : "") + " ";
            if (line.size() + item.size() > 230 && line != prefix) { say(line); line = prefix; }
            line += item;
        }
        if (line != prefix) say(line);
    }
}

template<std::size_t N>
std::string ContinueRaid(Player* master, std::array<char const*, N> const& roster)
{
    static_assert(N % MAX_GROUP_SIZE == 0 && N / MAX_GROUP_SIZE + 1 < MAX_RAID_SUBGROUPS);
    constexpr uint8 leaderGroup = N / MAX_GROUP_SIZE;
    std::string const preset = std::to_string(N) + "p";
    Group* group = master->GetGroup();
    std::vector<FillMember> members;
    std::vector<std::pair<ObjectGuid, std::string>> removed;
    auto collect = [&](Player* player)
    {
        // [2026-12-17 站长口径] .添加 10p/25p 复用补位25的成员匹配：
        // 在线成员死亡、战斗或传送都不再中断补人，只按当前职责匹配空位；
        // 离线公共机器人按多余成员移除后重试；离线人类由在线人类处理，不拦截。
        if (!HasActiveSession(player)) return false;
        members.push_back(DescribeFillMember(player));
        return true;
    };
    if (group)
    {
        for (auto const& slot : group->GetMemberSlots())
        {
            if (slot.guid == master->GetObjectGuid()) continue;
            Player* member = sObjectMgr.GetPlayer(slot.guid, false);
            if (collect(member)) continue;
            uint32 const account = member && member->GetSession()
                ? member->GetSession()->GetAccountId() : sObjectMgr.GetPlayerAccountIdByGUID(slot.guid);
            if (!sPlayerbotAIConfig.IsInRandomAccountList(account))
                continue;
            removed.emplace_back(slot.guid, slot.name);
        }
        for (auto const& member : members)
            if (member.human)
                return preset + " 仅支持真人队长加机器人；现有其他真人：" + member.player->GetName();
    }
    std::sort(members.begin(), members.end(), [](FillMember const& a, FillMember const& b)
        { return a.player->GetGUIDLow() < b.player->GetGUIDLow(); });
    // [2026-12-17 站长口径] .添加 10p/25p 允许踢出多余机器人：先删到目标人数，
    // 再按实际专精/职业/职责逐席校验预设席位；对不上席位的成员先移除，再重新补齐。
    while (members.size() > N)
    {
        removed.emplace_back(members.back().player->GetObjectGuid(), members.back().player->GetName());
        members.pop_back();
    }
    auto fits = [&](std::vector<FillMember> const& candidate)
    {
        return candidate.size() <= N && !PlanPresetSeats(roster, candidate).empty();
    };
    while (!fits(members))
    {
        bool dropped = false;
        for (std::size_t index = members.size(); index-- > 0;)
        {
            std::vector<FillMember> trial = members;
            trial.erase(trial.begin() + index);
            if (!fits(trial)) continue;
            removed.emplace_back(members[index].player->GetObjectGuid(), members[index].player->GetName());
            members.erase(members.begin() + index);
            dropped = true;
            break;
        }
        if (dropped) continue;
        if (members.empty()) break;
        removed.emplace_back(members.back().player->GetObjectGuid(), members.back().player->GetName());
        members.pop_back();
    }
    if (!removed.empty())
    {
        std::string names;
        for (auto const& bot : removed)
        {
            Group* current = master->GetGroup();
            if (!current || !current->IsMember(bot.first)) continue;
            if (names.empty()) names = bot.second;
            else names += "、" + bot.second;
            current->RemoveMember(bot.first, 0);
        }
        group = master->GetGroup();
        if (!names.empty()) Tell(master, preset + " 已移除多余机器人：" + names + "。");
    }
    auto const seats = PlanPresetSeats(roster, members);
    if (seats.empty())
    {
        unsigned have[3] = {}, need[3] = {};
        for (auto const& member : members) ++have[int(member.role)];
        for (auto const key : roster)
            if (auto spec = FindBotSpecialization(key)) ++need[int(spec->role)];
        return preset + " 现有成员无法全部安排。所需/现有：坦克" + std::to_string(need[Tank]) + "/" +
            std::to_string(have[Tank]) + "、治疗" + std::to_string(need[Healer]) + "/" +
            std::to_string(have[Healer]) + "、输出" + std::to_string(need[Damage]) + "/" +
            std::to_string(have[Damage]) + "；请检查后重试。";
    }
    if (group)
    {
        if (!group->IsRaidGroup())
        {
            WorldPacket convert;
            master->GetSession()->HandleGroupRaidConvertOpcode(convert);
            if (!group->IsRaidGroup()) return "核心拒绝转换团队，" + preset + " 招募已停止。";
        }
        std::vector<std::pair<ObjectGuid, uint8>> placements{{master->GetObjectGuid(), leaderGroup}};
        for (std::size_t seat = 0; seat < N; ++seat)
            if (seats[seat] >= 0)
                placements.emplace_back(members[seats[seat]].player->GetObjectGuid(), uint8(seat / MAX_GROUP_SIZE));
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
        // Already-online members share the same temporary-recruit lifetime as .补位25.
        for (auto const& member : members)
            TrackRecruitedBot(member.player, group->GetId());
    }
    // [2026-12-17 站长口径] 只有 25/10 个预设席位全部由实际专精/职业/职责匹配的成员坐满，
    // 才允许报告"阵容已就绪"；人数够但专精漂移（例如 2 奥法 0 火法）继续招募/替换。
    if (members.size() == N && std::all_of(seats.begin(), seats.end(), [](int seat) { return seat >= 0; }))
        return preset + " 阵容已就绪。前 " + std::to_string(leaderGroup) +
        " 个小队各有 5 个机器人，真人队长在第 " + std::to_string(leaderGroup + 1) + " 小队。";
    // Recruit empty preset seats: fixed profiles first, then the remaining seats in roster order.
    for (bool fixed : {true, false})
        for (std::size_t seat = 0; seat < N; ++seat)
        {
            auto spec = FindBotSpecialization(roster[seat]);
            if (seats[seat] < 0 && FixedFillSeat(N, seat, *spec, true) == fixed)
                return StartRecruitment(master, spec, uint8(N));
        }
    return "未找到空缺岗位。";
}

std::string ContinuePreset(Player* master, uint8 presetSize)
{
    return presetSize == raid25p.size() ? ContinueRaid(master, raid25p) : ContinueRaid(master, raid10p);
}

template<std::size_t N>
std::string ContinueFillRaid(Player* master, std::array<char const*, N> const& roster)
{
    Group* group = master->GetGroup();
    if (group && group->GetMembersCount() > N)
        return "团队已超过" + std::to_string(N) + "人，不能补位；请先自行调整人数。";
    std::vector<FillMember> members;
    if (group)
    {
        for (auto const& slot : group->GetMemberSlots())
        {
            Player* player = sObjectMgr.GetPlayer(slot.guid, false);
            if (HasActiveSession(player))
            {
                auto member = DescribeFillMember(player);
                // A newly recruited dead mage keeps its requested seat until
                // the existing resurrection transaction applies the profile.
                auto const job = deferredProfiles.find(player->GetGUIDLow());
                if (!member.human && player->getClass() == CLASS_MAGE && job != deferredProfiles.end()
                    && job->second.groupId == group->GetId() && job->second.session == player->GetSession()
                    && job->second.leader == master->GetGUIDLow()
                    && job->second.originalWeight == sRandomItemMgr.GetExplicitSpecId(player))
                    member.spec = job->second.spec;
                members.push_back(member);
            }
            else
                members.push_back({slot.guid, slot.name, nullptr, nullptr, Damage, false});
        }
    }
    else
        members.push_back(DescribeFillMember(master));
    std::sort(members.begin(), members.end(), [](FillMember const& a, FillMember const& b)
        { return a.guid.GetCounter() < b.guid.GetCounter(); });
    auto const seats = PlanFillSeats(roster, members);
    if (seats.empty())
    {
        unsigned tanks = 0, healers = 0, bears = 0, hunters = 0, warlocks = 0, fireBots = 0;
        for (auto const& member : members)
        {
            if (!member.player) continue;
            tanks += member.role == Tank;
            healers += member.role == Healer;
            bears += member.role == Tank && member.player->getClass() == CLASS_DRUID;
            hunters += member.role == Damage && member.player->getClass() == CLASS_HUNTER;
            warlocks += member.role == Damage && member.player->getClass() == CLASS_WARLOCK;
            if (!member.human && member.role == Damage && member.spec)
                fireBots += std::string_view(member.spec->key) == "fire";
        }
        return "现有成员无法全部安排且保留必要岗位。所需/现有：坦克3/" + std::to_string(tanks) +
            "、治疗7/" + std::to_string(healers) + "、熊坦1/" + std::to_string(bears) +
            "、猎人3/" + std::to_string(hunters) + "、术士2/" + std::to_string(warlocks) +
            "、机器人火法1/" + std::to_string(fireBots) + "；请调整缺岗后重试，不会自动移除成员。";
    }
    if (group)
    {
        if (!group->IsRaidGroup())
        {
            WorldPacket convert;
            master->GetSession()->HandleGroupRaidConvertOpcode(convert);
            if (!group->IsRaidGroup()) return "核心拒绝转换团队，补位已停止。";
        }
        std::vector<std::pair<ObjectGuid, uint8>> placements;
        for (std::size_t seat = 0; seat < N; ++seat)
            if (seats[seat] >= 0)
                placements.emplace_back(members[seats[seat]].guid, uint8(seat / MAX_GROUP_SIZE));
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
                { group->SendUpdate(); return "核心未完成小队分配，补位已停止。"; }
                moved = true;
            }
            if (!misplaced) break;
            if (moved) continue;
            auto blocked = std::find_if(placements.begin(), placements.end(), [&](auto const& placement)
                { return group->GetMemberGroup(placement.first) != placement.second; });
            bool staged = false;
            for (uint8 temporary = N / MAX_GROUP_SIZE; temporary < MAX_RAID_SUBGROUPS; ++temporary)
                if (group->HasFreeSlotSubGroup(temporary))
                { staged = move(blocked->first, temporary); break; }
            if (!staged) { group->SendUpdate(); return "无法腾出小队调整位置，补位已停止。"; }
        }
        group->SendUpdate();
        // Restored and already-online members participate in this fill, too.
        for (auto const& member : members)
            TrackRecruitedBot(member.player, group->GetId());
    }
    if (members.size() == N)
    {
        AnnounceFill(master, members);
        return "已补齐" + std::to_string(N) + "人，分队及常规职责已在团队频道公布。";
    }
    // Recruit the next missing fixed profile first, without replacing or respecializing members.
    for (bool fixed : {true, false})
        for (std::size_t seat = 0; seat < N; ++seat)
        {
            auto spec = FindBotSpecialization(roster[seat]);
            if (seats[seat] < 0 && FixedFillSeat(N, seat, *spec) == fixed)
                return "补位" + std::to_string(N) + "（当前" + std::to_string(members.size()) + "人），缺" +
                    spec->name + "：" + StartRecruitment(master, spec, 0, uint8(N));
        }
    return "未找到空缺岗位。";
}

std::string ContinueFill(Player* master)
{
    return ContinueFillRaid(master, raid25p);
}
}

bool HandleRaidFillCommand(Player* master, std::string const& text)
{
    std::string command = Trim(text);
    if (!command.empty() && (command.front() == '.' || command.front() == '!')) command.erase(0, 1);
    if (command != "补位25") return false;
    if (!master || !master->GetSession()) return true;
    if (!sPlayerbotAIConfig.enabled) { Tell(master, "机器人系统未开启。"); return true; }
    if (!CanRecruit(master)) { Tell(master, "当前无法补位，请由有邀请权限的真人队长发令。"); return true; }
    // Apply the same public recruitment permission as .添加, not the GM-only test preset gate.
    if (!PlayerbotHolder::CheckPlayerBotCommand(master, master->GetSession()->GetSecurity(), "添加", "", ObjectGuid())) return true;
    if (pending.count(master->GetGUIDLow()))
    { Tell(master, "已有招募等待中，请使用 .添加 状态 或 .添加 取消；不会重复补人。"); return true; }
    Tell(master, ContinueFill(master));
    return true;
}

std::string RecruitBot(Player* master, std::string const& argument)
{
    if (!master || !master->GetSession() || !sPlayerbotAIConfig.enabled) return "机器人系统未开启，或玩家已离线。";
    std::string const arg = Trim(argument);
    if (arg.empty()) return "用法：.添加 <专精>；.添加 10p / 25p（GM）；.添加 状态；.添加 取消。可选专精：" + BotSpecializationHelp();
    auto request = pending.find(master->GetGUIDLow());
    if (arg == "状态")
        return request == pending.end() ? "当前没有等待中的招募。" :
            (request->second.fillSize ? "补位" + std::to_string(request->second.fillSize) + " 正在准备：" :
                (request->second.presetSize ? std::to_string(request->second.presetSize) + "p 正在准备：" :
                "正在等待机器人上线并完整准备专精：")) + request->second.spec +
                "（第" + std::to_string(request->second.attempts) + "/4次）" +
                (request->second.retrying ? "；已安排重试，等待间隔或旧登录请求回收。" : "。");
    if (arg == "取消")
    {
        if (request == pending.end()) return "当前没有等待中的招募。";
        Drop(master->GetGUIDLow(), "");
        return "已取消招募，迟到的登录结果不会再入队。";
    }
    AccountTypes const security = master->GetSession()->GetSecurity();
    if ((arg == "10p" || arg == "25p") && security < SEC_GAMEMASTER) return ".添加 " + arg + " 需要 GM 权限。";
    if (!PlayerbotHolder::CheckPlayerBotCommand(master, security, "添加", "", ObjectGuid())) return "未获准使用招募命令。";
    if (!CanRecruit(master)) return "当前无法招募，请由有邀请权限的真人队长发令。";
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
    auto fail = [&](std::string const& message, bool retry = false)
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
        if (retry) RetryRecruitment(request->master, message);
        else Drop(request->master, "招募失败：" + message);
        return -1;
    };
    // [2026-12-11 站长口径] 招募必须"一次输入就完成"：
    //   · 不要求机器人就绪（战斗/飞行/传送/待邀请都不再拦截）；
    //   · 不要求账号在随机机器人账号表；
    //   · 缺 AI 就现场初始化；
    //   · 同职业候选无法完成专精事务时沿用本次请求自动换人。
    if (!bot->GetSession()) return fail("登录会话已断开", true);
    if (!master) return fail("团长状态已变化", true);
    if (!spec) return fail("请求的专精已失效，请重新发令。");
    if (!bot->GetPlayerbotAI())
        bot->CreatePlayerbotAI();
    if (!bot->GetPlayerbotAI()) return fail("机器人 AI 初始化失败", true);
    if (!bot->IsInWorld()) return fail("机器人尚未进入世界", true);
    // Re-check quarantine on the selected bot only: a restore failure writes it on the world
    // thread, so the in-memory cache is authoritative even before the async DB write lands.
    if (sRandomPlayerbotMgr.GetValue(bot, "specQuarantine")) return fail("候选已在隔离池，需管理员恢复后才能招募。", true);
    if (simscenario::IsBotReserved(bot->GetGUIDLow())) return fail("候选已被仿真场景占用。", true);
    // 入队和专精事务分开。死亡等临时状态不能清掉原专精锁。
    deferredProfiles.erase(bot->GetGUIDLow());
    bool const compatible = bot->getClass() == spec->classId;
    bool const defer = compatible && (IsFixedGearUpdateTemporarilyBlocked(bot) || bot->InBattleGround() || bot->InArena());
    bool const applied = compatible && !defer && ApplyRequestedBotSpecialization(bot, *spec, error);
    // A failed transaction (e.g. conflicting saved demon) must not fill the requested role.
    if (compatible && !defer && !applied)
        return fail(error, true);
    master = CurrentMaster(task);
    if (!master) return fail("准备期间队伍或玩家状态发生变化。");
    if (!bot->GetPlayerbotAI()->GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_INVITE, false, master)) return fail("该机器人未通过正常队伍邀请条件。");
    WorldPacket invite; invite << bot->GetName() << uint32(0);
    master->GetSession()->HandleGroupInviteOpcode(invite);
    offered = bot->GetGroupInvite();
    if (!offered || offered->GetLeaderGuid() != master->GetObjectGuid() || offered->IsFull()) return fail("核心拒绝邀请或队伍已满。", true);
    offeredId = offered->GetId();
    // The normal action also resets strategies and runs update gear. Use its exact
    // security gate and core accept opcode, but preserve the fully verified profile.
    WorldPacket accept; accept << uint32(0);
    bot->GetSession()->HandleGroupAcceptOpcode(accept);
    // The core creates a solo master's group inside the accept opcode, and Group::Create is what
    // assigns the real group id. Re-read the id from the very group this request invited into,
    // only after the bot is confirmed to be in it, so cleanup can never target another group.
    if (bot->GetGroup() && bot->GetGroup() == offered) offeredId = bot->GetGroup()->GetId();
    if (!bot->GetGroup() || bot->GetGroup()->GetId() != offeredId || bot->GetGroup() != master->GetGroup()) return fail("核心接纳后未确认同队。", true);
    offered = nullptr;
    bot->GetPlayerbotAI()->InitializeGroupBehavior(master);
    bot->GetPlayerbotAI()->DoSpecificAction("reset raids", Event("recruitment", "", master), true);
    // The atomic profile already verified equipment; do not rerandomize it here.
    TrackRecruitedBot(bot, offeredId);
    if (defer)
    {
        deferredProfiles.emplace(bot->GetGUIDLow(), DeferredProfile{offeredId, master->GetGUIDLow(),
            bot->GetSession(), spec, sRandomItemMgr.GetExplicitSpecId(bot)});
        sLog.outString("[BOTSPEC] deferred guid=%u group=%u spec=%s", bot->GetGUIDLow(), offeredId, spec->key);
    }
    state.Release(request); pending.erase(request->master);
    char const* status = applied ? "已入队。" : defer ? "已入队，待就绪后应用专精。" : "已按原专精入队。";
    Tell(master, std::string("招募成功：") + bot->GetName() + "（" + (applied || defer ? spec->name : "原专精")
        + "）" + status + "机器人位于原上线位置，可按正常召唤规则召唤。");
    if (task.fillSize) Tell(master, ContinueFill(master));
    else if (task.presetSize) Tell(master, ContinuePreset(master, task.presetSize));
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
    { Player* member = sObjectMgr.GetPlayer(slot.guid); if (!ReadyForRespecialization(member)) return "请等待全队存活、脱战，且不在飞行或传送中后切天赋。"; }
    std::string error;
    if (!ApplyRequestedBotSpecialization(bot, *spec, error)) return "切换失败：" + error;
    deferredProfiles.erase(bot->GetGUIDLow());
    return std::string(bot->GetName()) + "已完整切换为" + spec->name + "（天赋、装备和策略已校验）。";
}

void RestoreBotRecruitment(Player* bot)
{
    if (!TemporaryRecruit(bot)) return;
    if (uint32 const groupId = sRandomPlayerbotMgr.GetValue(bot, "recruitedGroup"))
        recruitedGroups[bot->GetGUIDLow()] = groupId;
}

void UpdateBotRecruitment()
{
    std::vector<uint32> masters;
    for (auto const& item : pending)
        masters.push_back(item.first);
    for (uint32 guid : masters)
    {
        auto it = pending.find(guid);
        if (it == pending.end()) continue;
        Pending const& task = it->second;
        Player* master = CurrentMaster(task, false);
        if (!master || !sPlayerbotAIConfig.enabled)
        { Drop(guid, "招募已停止：玩家或队伍状态已变化。"); continue; }
        if (task.retrying)
        {
            // A cancelled holder keeps its SQL reservation until its callback completes.
            // Never stack a replacement login behind a slow, still-outstanding query.
            if (Clock::now() < task.retryAt || sRandomPlayerbotMgr.HasPendingBotLogin(task.request->bot)) continue;
            Pending retry = task;
            auto spec = FindBotSpecialization(task.spec);
            Drop(guid, "");
            Tell(master, spec ? StartRecruitment(master, spec, retry.presetSize, retry.fillSize, &retry) :
                "招募已停止：未知专精。");
        }
        else if (Clock::now() >= task.deadline)
            RetryRecruitment(guid, "机器人上线等待超过90秒");
        else if (!sRandomPlayerbotMgr.HasPendingBotLogin(task.request->bot))
            RetryRecruitment(guid, "机器人登录未完成");
    }

    // Only pending recruits on the world thread. Never apply a previous group's request.
    for (auto it = deferredProfiles.begin(); it != deferredProfiles.end();)
    {
        DeferredProfile const job = it->second;
        Player* bot = sObjectMgr.GetPlayer(Guid(it->first), false);
        Player* master = sObjectMgr.GetPlayer(Guid(job.leader), false);
        Group* group = bot ? bot->GetGroup() : nullptr;
        if (!sPlayerbotAIConfig.enabled || !HasActiveSession(bot) || bot->GetSession() != job.session ||
            !HasActiveSession(master) || !group || group != master->GetGroup() || group->GetId() != job.groupId ||
            !group->IsLeader(master->GetObjectGuid()) || sRandomItemMgr.GetExplicitSpecId(bot) != job.originalWeight)
        {
            it = deferredProfiles.erase(it);
            continue;
        }
        if (!ReadyForRespecialization(bot) || bot->IsNonMeleeSpellCasted(false) || !ReadyForRespecialization(master))
        {
            ++it;
            continue;
        }
        it = deferredProfiles.erase(it);
        std::string error;
        if (ApplyRequestedBotSpecialization(bot, *job.spec, error))
            sLog.outString("[BOTSPEC] applied guid=%u group=%u spec=%s", bot->GetGUIDLow(), job.groupId, job.spec->key);
        else
            Tell(master, std::string(bot->GetName()) + "招募专精应用失败：" + error);
    }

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
        sRandomPlayerbotMgr.SetValue(bot, "recruitedGroup", 0);
        if (!TemporaryRecruit(bot)) continue;
        // Restored members can have acquired a rotation slot while logging back in.
        // Retire that slot as well so ProcessBot cannot log them straight back in.
        sRandomPlayerbotMgr.RemoveFromRotation(guid);
        bot->GetPlayerbotAI()->SetMaster(nullptr);
        sRandomPlayerbotMgr.LogoutPlayerBot(guid);
    }
}
void CancelBotRecruitmentForMaster(unsigned int masterGuid, Player* /*master*/)
{
    for (auto it = deferredProfiles.begin(); it != deferredProfiles.end();)
        if (it->second.leader == masterGuid) it = deferredProfiles.erase(it);
        else ++it;
    Drop(masterGuid, "");

}

bool IsBotRecruitmentReserved(unsigned int guid)
{
    return state.ForBot(guid) != nullptr;
}
}
