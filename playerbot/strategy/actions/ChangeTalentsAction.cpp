
#include "playerbot/playerbot.h"
#include "playerbot/Talentspec.h"
#include "ChangeTalentsAction.h"
#include "playerbot/AiFactory.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/RandomItemMgr.h"

using namespace ai;

bool ChangeTalentsAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    std::string param = event.getParam();
    std::ostringstream out;
    TalentSpec current(bot);
    if (param.empty())
    {
        out << "当前天赋：" << current.GetTalentLink();
        ai->TellPlayer(requester,out,PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,false);
        return true;
    }
    if (param == "list" || param.compare(0,5,"list ") == 0)
    {
        out << playerbot::BotSpecializationHelp();
        ai->TellPlayer(requester,out,PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,false);
        return true;
    }
    if (param == "reset")
    {
        ai->TellPlayer(requester,"重置天赋不是完整专精切换；请指定专精名称，天赋、装备和策略会一起更换",PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,false);
        return false;
    }
    if (param.compare(0,3,"do ") == 0) param = param.substr(3);
    if (param.compare(0,6,"shift ") == 0) param = param.substr(6);
    playerbot::BotSpecialization const* profile = playerbot::FindBotSpecialization(param);
    std::string link;
    if (param == "auto")
    {
        // This is the explicit player command, not factory's AutoSetTalentsAction.
        uint32 weight = sRandomItemMgr.GetExplicitSpecId(bot);
        for (std::string const& key : {"arms","fury","prot","hpal","protpal","ret","bm","marks","surv","assassination","combat","subtlety","discipline","holy","shadow","elemental","enhance","rsham","arcane","fire","frost","affliction","demonology","destro","balance","feral","bear","rdruid"})
        {
            auto candidate = playerbot::FindBotSpecialization(key);
            if (!candidate) continue;
            if (candidate->classId == bot->getClass() && ((weight && sRandomItemMgr.GetSpecId(candidate->classId,candidate->gearName) == weight) || (!weight && candidate->talentTab == current.highestTree() && bot->getClass() != CLASS_DRUID)))
            { profile = candidate; break; }
        }
    }
    if (!profile)
    {
        std::ostringstream ignored;
        if (current.CheckTalentLink(param,&ignored)) link = param;
        else
        {
            auto paths = getPremadePaths(bot->getClass(),param);
            if (paths.size() != 1 || paths.front()->talentSpec.empty())
            {
                ai->TellPlayer(requester,"专精名称不明确或天赋模板缺失，请使用中文专精名称",PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,false);
                return false;
            }
            link = paths.front()->talentSpec.back().GetTalentLink();
        }
        TalentSpec target(bot,link);
        int tab = target.highestTree();
        for (std::string const& key : {"arms","fury","prot","hpal","protpal","ret","bm","marks","surv","assassination","combat","subtlety","discipline","holy","shadow","elemental","enhance","rsham","arcane","fire","frost","affliction","demonology","destro","balance","feral","bear","rdruid"})
        {
            auto candidate = playerbot::FindBotSpecialization(key);
            if (!candidate) continue;
            if (candidate->classId != bot->getClass() || candidate->talentTab != tab) continue;
            if (bot->getClass() == CLASS_DRUID && tab == 1)
            {
                // A feral talent link alone cannot distinguish cat and bear gear/role.
                if (param == candidate->premade) { profile = candidate; break; }
                continue;
            }
            profile = candidate; break;
        }
    }
    if (!profile || profile->classId != bot->getClass())
    {
        ai->TellPlayer(requester,"专精与职业不符或猫熊职责不明确，请指定猫德或熊德等完整名称",PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,false);
        return false;
    }
    std::string error;
    bool success = link.empty() ? playerbot::ApplyBotSpecialization(bot,*profile,error) : playerbot::ApplyBotSpecializationTalents(bot,*profile,link,error);
    ai->TellPlayer(requester,success ? std::string("已完整切换为") + profile->name : error,PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,false);
    return success;
}

std::vector<TalentPath*> ChangeTalentsAction::getPremadePaths(uint8 cls, std::string findName, BotRoles role)
{
    std::vector<TalentPath*> ret;
    for (auto& path : sPlayerbotAIConfig.classSpecs[cls].talentPath)
    {
        if (path.talentSpec.empty())   // an empty template cannot be scored or diffed
            continue;

        if (!findName.empty() && path.name.find(findName) == std::string::npos)
            continue;

        if (role != BotRoles::BOT_ROLE_NONE && AiFactory::GetPlayerRoles(cls, path.talentSpec.back().highestTree()) != role)
            continue;

        ret.push_back(&path);
    }

    return ret;
}

std::vector<TalentPath*> ChangeTalentsAction::getPremadePaths(Player* bot, TalentSpec* oldSpec)
{
    std::vector<TalentPath*> ret;

    for (auto& path : sPlayerbotAIConfig.classSpecs[bot->getClass()].talentPath)
    {
        TalentSpec newSpec = *GetBestPremadeSpec(bot, path.id);
        newSpec.CropTalents(bot);
        if (oldSpec->isEarlierVersionOf(newSpec))
        {
            ret.push_back(&path);
        }
    }

    return ret;
}

TalentPath* ChangeTalentsAction::getPremadePath(uint8 cls, int id)
{
    for (auto& path : sPlayerbotAIConfig.classSpecs[cls].talentPath)
    {
        if (id == path.id)
        {
            return &path;
        }
    }

    if (sPlayerbotAIConfig.classSpecs[cls].talentPath.empty())
        return nullptr;

    return &sPlayerbotAIConfig.classSpecs[cls].talentPath[0];
}

void ChangeTalentsAction::listPremadePaths(uint8 cls, std::vector<TalentPath*> paths, std::ostringstream* out)
{
    if (paths.size() == 0)
    {
        *out << "No predefined talents found..";
    }

    *out << "|h|cffffffff";

    for (auto path : paths)
    {
        *out << path->name << " (" << path->talentSpec.back().formatSpec(cls) << "), ";
    }

    out->seekp(-2, out->cur);
    *out << ".";
}

TalentPath* ChangeTalentsAction::PickPremadePath(std::vector<TalentPath*> paths, bool useProbability)
{
    int totProbability = 0;
    int curProbability = 0;

    if(paths.size() == 1)
        return paths[0];

    for (auto path : paths)
    {
        totProbability += useProbability ? path->probability : 1;
    }

    totProbability = irand(0, totProbability);

    for (auto path : paths)
    {
        curProbability += (useProbability ? path->probability : 1);
        if (curProbability >= totProbability)
            return path;
    }

    return paths[0];
}

bool ChangeTalentsAction::AutoSelectTalents(Player* bot, std::ostringstream* out, BotRoles role)
{
    if (sRandomItemMgr.GetExplicitSpecId(bot) || sRandomPlayerbotMgr.GetValue(bot,"specQuarantine"))
    {
        *out << "显式专精已锁定；请使用中文切天赋命令完整更换天赋、装备和策略";
        return false;
    }
    //Does the bot have talentpoints?
    if (bot->GetLevel() < 10)
    {
        *out << "No free talent points.";
        return false;
    }

    uint32 specNo = sRandomPlayerbotMgr.GetValue(bot->GetGUIDLow(), "specNo");
    uint32 specId = specNo ? specNo - 1 : 0;
    std::string specLink = sRandomPlayerbotMgr.GetData(bot->GetGUIDLow(), "specLink");
    uint8 cls = bot->getClass();

    // [roster 2026-10-16 站长口径] conf 里 AiPlayerbot.PremadeSpecPick.<cls>.<race> 点名的专精
    // **优先于历史 specNo**，而且对**已经存在的 bot 也生效**（否则满级 bot 会永远保持旧专精：
    // 天赋点已花完 ⇒ CalculateTalentsPoints()==0 ⇒ 原来根本不会再进这里）。
    // 注意 specNo 事件存的是"premade 专精序号 + 1"（TalentPath 列表下标），不是天赋页 tabpage。
    {
        // [roster 2026-10-16 站长口径] 只有"本组合的点名持有者"才套点名专精；多出来的 bot 走随机
        int32 const picked = sRandomPlayerbotMgr.IsRosterSpecHolder(bot)
            ? sPlayerbotAIConfig.specPick[cls][bot->getRace()] : -1;
        if (picked >= 0 && specNo != uint32(picked + 1))
        {
            sLog.outString("[ROSTER] %s(%u/%u) 专精 %u -> 点名专精 %d（重建天赋）",
                bot->GetName(), cls, bot->getRace(), specNo, picked);
            specNo = uint32(picked + 1);
            specId = uint32(picked);
            specLink.clear();
            sRandomPlayerbotMgr.SetValue(bot->GetGUIDLow(), "specNo", specNo);
            sRandomPlayerbotMgr.SetValue(bot->GetGUIDLow(), "specLink", 0);
        }
    }

    //Continue the current spec
    if (specNo > 0)
    {
        TalentSpec newSpec = *GetBestPremadeSpec(bot, specId);
        newSpec.CropTalents(bot);
        newSpec.ApplyTalents(bot, out);
        if (bot->GetPlayerbotAI())
            bot->GetPlayerbotAI()->UpdateTalentSpec();
        if (newSpec.GetTalentPoints() > 0)
        {
            *out << "Upgrading spec " << "|h|cffffffff" << getPremadePath(bot->getClass(), specId)->name << " (" << newSpec.formatSpec(cls) << ")";
        }
    }
    else if (!specLink.empty())
    {
        TalentSpec newSpec(bot, specLink);
        newSpec.CropTalents(bot);
        newSpec.ApplyTalents(bot, out);
        if (bot->GetPlayerbotAI())
            bot->GetPlayerbotAI()->UpdateTalentSpec();
        if (newSpec.GetTalentPoints() > 0)
        {
            *out << "Upgrading saved spec " << "|h|cffffffff" << ChatHelper::formatClass(bot, newSpec.highestTree()) << " (" << newSpec.formatSpec(cls) << ")";
        }
    }

    //Spec was not found or not sufficient
    if (bot->CalculateTalentsPoints() > 0 || (!specNo && specLink.empty()))
    {
        TalentSpec oldSpec(bot);
        int currentTree = oldSpec.highestTree();
        std::vector<TalentPath*> paths;

        if (oldSpec.points)
            paths = getPremadePaths(bot, &oldSpec);

        if (paths.size() == 0) //No spec like the old one found. Pick any.
        {
            if (bot->CalculateTalentsPoints() > 0)
                *out << "No specs like the current spec found.";

            paths = getPremadePaths(bot->getClass(), "", role);

            if (paths.empty() && role != BotRoles::BOT_ROLE_NONE)
                paths = getPremadePaths(bot->getClass(), "", BotRoles::BOT_ROLE_NONE);
        }

        if(paths.size() > 0 && oldSpec.GetTalentPoints() > 0)
        {
            //Check if any spec has the same tree as the current spec.
            bool hasSameTree = false;
            for (auto it : paths)
            {
                if (it->talentSpec.back().highestTree() == currentTree)
                {
                    hasSameTree = true;
                    break;
                }
            }

            if (hasSameTree) //Remove specs that do not end up in the same tree.
            {
                auto it = paths.begin();
                while (it != paths.end())
                {
                    TalentPath* path = *it;
                    if (path->talentSpec.back().highestTree() != currentTree)
                    {
                        it = paths.erase(it);
                    }
                    else
                    {
                        ++it;
                    }
                }
            }
        }

        if (paths.size() == 0)
        {
            *out << "No predefined talents found for this class.";
            specId = -1;
        }
        else if (paths.size() > 1 && sPlayerbotAIConfig.autoPickTalents != "full" && !sRandomPlayerbotMgr.IsRandomBot(bot))
        {
            *out << "Found multiple specs: ";
            listPremadePaths(cls, paths, out);
        }
        else
        {
            specId = PickPremadePath(paths, sRandomPlayerbotMgr.IsRandomBot(bot))->id;
            TalentSpec newSpec = *GetBestPremadeSpec(bot, specId);
            specLink = newSpec.GetTalentLink();
            newSpec.CropTalents(bot);
            newSpec.ApplyTalents(bot, out);
            if (bot->GetPlayerbotAI())
                bot->GetPlayerbotAI()->UpdateTalentSpec();

            if (paths.size() > 1)
                *out << "Found " << paths.size() << " possible specs to choose from. ";

            *out << "Apply spec " << "|h|cffffffff" << getPremadePath(cls, specId)->name << " " << newSpec.formatSpec(cls);
        }
    }

    sRandomPlayerbotMgr.SetValue(bot->GetGUIDLow(), "specNo", specId + 1);
    if (!specLink.empty() && specId == -1)
        sRandomPlayerbotMgr.SetValue(bot->GetGUIDLow(), "specLink", 1, specLink);
    else
        sRandomPlayerbotMgr.SetValue(bot->GetGUIDLow(), "specLink", 0);

    return (specNo == 0) ? false : true;
}

//Returns a pre-made talent spec that best suits the bots current talents.
TalentSpec* ChangeTalentsAction::GetBestPremadeSpec(Player* bot, int specId)
{
    TalentPath* path = getPremadePath(bot->getClass(), specId);
    for (auto& spec : path->talentSpec)
    {
        if (spec.points >= bot->CalculateTalentsPoints())
            return &spec;
    }
    if (path->talentSpec.size())
        return &path->talentSpec.back();

    return &sPlayerbotAIConfig.classSpecs[bot->getClassMask()].baseSpec;
}

bool AutoSetTalentsAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    sPlayerbotAIConfig.logEvent(ai, "AutoSetTalentsAction", std::to_string(bot->m_Played_time[PLAYED_TIME_LEVEL]), std::to_string(bot->m_Played_time[PLAYED_TIME_TOTAL]));

    std::ostringstream out;

    if (sPlayerbotAIConfig.autoPickTalents == "no" && !sRandomPlayerbotMgr.IsRandomBot(bot))
    {
        return false;
    }

    // [roster 2026-10-16] 站长的点名专精要覆盖"已存在的 bot"：这种 bot 天赋点早就花完
    // （CalculateTalentsPoints()==0），光靠下面的门禁永远换不了专精。
    // AutoSelectTalents() 里会先 CropTalents() 把与目标不符的点退回来，所以没有剩余点数也能换。
    bool needRespec = false;
    {
        uint8 const cls = bot->getClass();
        // [roster 2026-10-16 站长口径] 只有"本组合的点名持有者"才套点名专精；多出来的 bot 走随机
        int32 const picked = sRandomPlayerbotMgr.IsRosterSpecHolder(bot)
            ? sPlayerbotAIConfig.specPick[cls][bot->getRace()] : -1;
        if (picked >= 0)
        {
            uint32 const stored = sRandomPlayerbotMgr.GetValue(bot->GetGUIDLow(), "specNo");
            needRespec = (stored != uint32(picked + 1));
        }
    }

    if (bot->CalculateTalentsPoints() <= 0 && !needRespec)
    {
        return false;
    }

    AutoSelectTalents(bot, &out);

    ai->TellPlayer(requester, out, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);

    return true;
}


