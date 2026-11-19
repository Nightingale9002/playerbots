#pragma once
#include "playerbot/strategy/Action.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/PlayerbotFactory.h"

namespace ai
{
    class UpdateGearAction : public Action
    {
    public:
        UpdateGearAction(PlayerbotAI* ai);
        virtual bool Execute(Event& event) override;
        virtual bool isUseful() override;

    private:
        // [按副本换阶段 2026-10-14] 当前副本是否配置了固定阶段（无配置返回 NO_INSTANCE_PHASE）
        uint8 GetInstanceProgressionLevel();
        // [FIXED-GEAR 2026-11-19 站长口径] 逐槽位换装（含 EnchantItem / PickAlternativeItem
        //   以及按 master 装等算阶段的那套）已整体删除：装备 id 的唯一数据源是
        //   characters.ai_playerbot_fixed_gear（playerbot::FindFixedGearLoadout）。
    };
}
