
#include "playerbot/playerbot.h"
#include "playerbot/BotSpecialization.h"
#include "UpdateGearAction.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "playerbot/RandomItemMgr.h"
#include "playerbot/AiFactory.h"

using namespace ai;

// [按副本换阶段 2026-10-14] 哨兵值：当前副本没有配置固定阶段
static const uint8 NO_INSTANCE_PHASE = 0xFF;

UpdateGearAction::UpdateGearAction(PlayerbotAI* ai): Action(ai, "update gear")
{
}

bool UpdateGearAction::Execute(Event& event)
{
    if (playerbot::UsesFixedBotGear(bot) && bot->GetLevel() >= DEFAULT_MAX_LEVEL)
    {
        std::string error;
        bool const changed = playerbot::UpdateFixedBotGear(bot,error);
        if (!error.empty()) sLog.outError("[FIXED-GEAR] guid=%u refused: %s",bot->GetGUIDLow(),error.c_str());
        return changed;
    }
    // [2026-10-22 站长口径] 开启"最好装备"配置 ⇒ 忽略装等/副本阶段限制：
    //   不看任何阶段清单，直接按专精权重整套生成最好装备（再补宝石）。
    //   这个函数就是原来的"进本按副本阶段换装"入口。
    if (sPlayerbotAIConfig.equipBestGear && bot && bot->GetLevel() >= DEFAULT_MAX_LEVEL)
    {
        PlayerbotFactory factory(bot, bot->GetLevel());
        factory.EquipGearBest();
        uint32 const filledGems = PlayerbotFactory::FillGems(bot, true);
        bot->SaveToDB();
        sLog.outError("[GEAR] %s 进本换装 → 最佳装备（忽略装等限制，补宝石 %u）", bot->GetName(), filledGems);
        return true;
    }

    // [FIXED-GEAR 2026-11-19 站长口径] 这里原来是"进本按
    //   AiPlayerbot.GearProgressionSystem.{phase}.{class}.{spec}.{slot} 逐槽位换装"。
    //   那套 id 从来没进过库、和 FixedGearLoadouts.h / ai_playerbot_bis_gear 三处漂移，
    //   已整体废弃：固定装备（含全部 L70 bot）的唯一数据源是 characters.ai_playerbot_fixed_gear，
    //   由 playerbot::FindFixedGearLoadout() 读；L70 bot 在上面第一条分支就整身换完了。
    //   副作用（有意保留）：本动作对非固定装备角色仍然"有用"（见 isUseful），
    //   进本时只做下面这一步幂等的补插空槽宝石。

    // [gems 2026-10-17 站长口径] 补插空槽宝石：只补空槽（onlyEmpty=true）
    // ⇒ 幂等，已插满/插对的物品由 FillGems 内部跳过，不拆已有宝石。
    uint32 const filledGems = PlayerbotFactory::FillGems(bot, true);
    if (filledGems)
        sLog.outError("[GEMS] %s refilled %u gems", bot->GetName(), filledGems);

    return true;
}

bool UpdateGearAction::isUseful()
{
    if (playerbot::UsesFixedBotGear(bot) && bot->GetLevel() >= DEFAULT_MAX_LEVEL)
        return bot->IsAlive() && !bot->IsInCombat() && !bot->IsBeingTeleported() && !bot->IsNonMeleeSpellCasted(false);
    // [2026-10-22 站长口径] 最好装备模式：在副本/团本里就允许换（不看阶段配置，也不看装等上限）
    if (sPlayerbotAIConfig.equipBestGear && bot->GetLevel() >= DEFAULT_MAX_LEVEL)
    {
        Map* map = bot->FindMap();
        if (map && (map->IsDungeon() || map->IsRaid()))
            return true;
    }

    if (sPlayerbotAIConfig.gearProgressionSystemEnabled)
    {
        // [进本换装 2026-10-15] 只要身处"配置了阶段的副本"里，就允许换装（不必等真人组队）。
        // Execute() 会跳过已经穿对的部位 ⇒ 等效于"进本时触发一次阶段换装"。
        if (GetInstanceProgressionLevel() != NO_INSTANCE_PHASE)
            return bot->GetLevel() >= DEFAULT_MAX_LEVEL;

        // Only for max level random bots that are playing with a real player
        Player* master = GetMaster();
        if (master && master->isRealPlayer() && bot->IsInGroup(master) && sRandomPlayerbotMgr.IsRandomBot(bot))
        {
            return bot->GetLevel() >= DEFAULT_MAX_LEVEL;
        }
    }

    return false;
}

uint8 UpdateGearAction::GetInstanceProgressionLevel()
{
    Map* map = bot ? bot->GetMap() : nullptr;
    if (!map || !(map->IsDungeon() || map->IsRaid()))
        return NO_INSTANCE_PHASE;

    auto itr = sPlayerbotAIConfig.gearProgressionInstancePhases.find(map->GetId());
    if (itr == sPlayerbotAIConfig.gearProgressionInstancePhases.end())
        return NO_INSTANCE_PHASE;

    return itr->second;
}
