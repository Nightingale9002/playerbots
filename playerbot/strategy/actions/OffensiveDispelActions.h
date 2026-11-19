#pragma once
#include "GenericActions.h"
#include "playerbot/playerbot.h"
#include "Spells/SpellAuras.h"

// [BOSS 战策略 2026-10-18 站长口径] **进攻驱散**：把敌人身上的魔法增益驱掉/偷掉/净化掉。
//   已有实现是**各职业私有**的（法师 spellsteal、萨满 purge、牧师 dispel magic、猎人 tranquilizing shot），
//   但没有一个"共享层可写规则"的动作名 ⇒ BOSS/副本策略表写不出来。
//   这里提供一个通用动作：按 bot 职业自动选对应驱散法术，目标 = 敌方带魔法增益的单位。
//   没对应法术的职业 ⇒ 动作直接不可用（不误指挥）。
namespace ai
{
    // 站长要求（2026-11-19）：法师不偷取、不驱散"野兽之形"。
    // 名称依据：本地 Spell.dbc zhCN = 野兽之形，enUS = Shape of the Beast；
    // 候选 id 33499 / 33949（两条都是 DISPEL_MAGIC 正面增益）→ 全部排除。
    // 只按显式 id 判定，不做名字字符串匹配。
    namespace mage
    {
        static constexpr uint32 kExcludedBeastShapeSpellIds[] = { 33499u, 33949u };

        inline bool IsExcludedStealableMagicBuff(uint32 spellId)
        {
            for (uint32 id : kExcludedBeastShapeSpellIds)
                if (id == spellId)
                    return true;
            return false;
        }

        // 目标是否携带被排除的正面魔法增益。
        // spellsteal / 驱散无法只排除单个 aura（服务端在可偷列表里随机取），
        // 所以目标身上只要带它，就整体跳过该目标。
        inline bool HasExcludedStealableMagicBuff(Unit* unit)
        {
            if (!unit || !unit->IsInWorld())
                return false;
            for (auto const& entry : unit->GetSpellAuraHolderMap())
            {
                SpellAuraHolder* holder = entry.second;
                if (!holder)
                    continue;
                SpellEntry const* spell = holder->GetSpellProto();
                if (!spell || !(spell->Dispel & DISPEL_MAGIC) || !holder->IsPositive())
                    continue;
                if (IsExcludedStealableMagicBuff(spell->Id))
                    return true;
            }
            return false;
        }
    }

    // 找"敌方第一个带魔法增益、且在当前射程/可见范围内"的目标；spellName 回填该职业的驱散法术名。
    Unit* FindDispelEnemy(PlayerbotAI* ai, std::string& spellName, bool requireCastable = false);

    class DispelEnemyAction : public Action
    {
    public:
        DispelEnemyAction(PlayerbotAI* ai) : Action(ai, "dispel enemy") {}

        bool Execute(Event& event) override;
        bool isPossible() override;
    };
}
