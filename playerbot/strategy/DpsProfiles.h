#pragma once

// [2026-12-10 站长口径·方案第 1 步] 专精档案表：只放"用哪个法术 / 几张牌 / DoT 列表"这类
//   专精差异数据；判定与执行骨架仍留在 `DpsFsm.cpp`（TryThreatAllowedAoe / TryMultiDotLayer）。
//   本步为**纯搬运**：表内容与搬走前的 switch 分支逐项等价，行为不变。
//   同职业不同专精因此可以复用同一套 AoE / 多目标判定，只在表里加行。
//
// 注意：`AoeProfile::center` 只是说明性字段（Self/Target），真实圆心仍由 DBC
//   `TARGET_FLAG_DEST_LOCATION` 与 `AoeUsesTargetCenter()` 决定，避免出现第二套真相。

#include "playerbot/strategy/DpsFsm.h"

namespace ai
{
    namespace dpsfsm
    {
        namespace profiles
        {
            enum class AoeCenter : uint8
            {
                Self = 0,     // 自身周围（奥爆/奉献/旋风/神圣新星/横扫/雷霆）
                Target = 1    // 落点技（暴风雪/烈焰风暴/种子/飓风/乱射）
            };

            struct AoeProfile
            {
                char const* bigSpell = nullptr;    // 主 AoE，可空
                char const* smallSpell = nullptr;  // 次 AoE，可空
                AoeCenter center = AoeCenter::Self;
                int minTargets = 0;                // 0 = 用 AoEPack() 默认（3）
                // [2026-12-10 站长口径] 法师 AoE 兜底 = **1 级暴风雪**：只做减速覆盖，
                //   不算伤害阈值、不需要仇恨（admission 侧 `IsUtilityBlizzard()` 对非精英放行）。
                char const* rankOneSpell = nullptr;
                bool slowCoverage = false;          // 只有"没人铺减速"时才补这一发
            };

            struct DotProfile
            {
                char const* dots[3] = {nullptr, nullptr, nullptr};
                bool casterExclusive[3] = {true, true, true};  // 每个施法者只有一份（不能叠）
                bool curseSlot[3] = {false, false, false};     // 占诅咒槽（全团同槽唯一）
                int count = 0;
                int maxTargets = 0;   // 0 = 用 TP(m, "multidot_max")
                int minEngaged = 0;   // 0 = 用 TP(m, "multidot_min_targets")
            };

            // (职业, 专精) → AoE 档案；没有 AoE 能力的专精返回 nullptr。
            inline AoeProfile const* AoeProfileOf(uint8 cls, Spec spec)
            {
                static AoeProfile const mageArcane{"blizzard", "arcane explosion", AoeCenter::Target, 0, "blizzard", true};
                static AoeProfile const mageFire{"flamestrike", "blast wave", AoeCenter::Target, 0, "blizzard", true};
                static AoeProfile const mageFrost{"blizzard", "frost nova", AoeCenter::Target, 0, "blizzard", true};
                static AoeProfile const warlock{"seed of corruption", "hellfire", AoeCenter::Target, 0, nullptr, false};
                static AoeProfile const priest{"holy nova", "holy nova", AoeCenter::Self, 0, nullptr, false};
                static AoeProfile const druidFeral{"swipe", "swipe", AoeCenter::Self, 0, nullptr, false};
                static AoeProfile const druidCaster{"hurricane", "hurricane", AoeCenter::Target, 0, nullptr, false};
                static AoeProfile const shaman{"chain lightning", "chain lightning", AoeCenter::Self, 0, nullptr, false};
                static AoeProfile const hunter{"volley", "volley", AoeCenter::Target, 0, nullptr, false};
                static AoeProfile const warrior{"thunder clap", "whirlwind", AoeCenter::Self, 0, nullptr, false};
                static AoeProfile const rogue{"blade flurry", "blade flurry", AoeCenter::Self, 0, nullptr, false};
                static AoeProfile const paladin{"consecration", "consecration", AoeCenter::Self, 0, nullptr, false};
                switch (cls)
                {
                    case CLASS_MAGE:
                        if (spec == Spec::Arcane) return &mageArcane;
                        if (spec == Spec::Fire) return &mageFire;
                        return &mageFrost;
                    case CLASS_WARLOCK: return &warlock;
                    case CLASS_PRIEST: return &priest;
                    case CLASS_DRUID: return spec == Spec::Feral ? &druidFeral : &druidCaster;
                    case CLASS_SHAMAN: return &shaman;
                    case CLASS_HUNTER: return &hunter;
                    case CLASS_WARRIOR: return &warrior;
                    case CLASS_ROGUE: return &rogue;
                    case CLASS_PALADIN: return &paladin;
                    default: return nullptr;
                }
            }

            // 专精 → 可铺 DoT 列表；没有可铺 DoT 的专精返回 nullptr。
            //   元素萨（烈焰震击）与火法按站长口径不加入。
            //   [2026-12-10 站长口径] 毁灭术与痛苦术技能相同 ⇒ 同一套多目标覆盖，只是列表按
            //     "瞬发优先"排：腐蚀 → 痛苦诅咒（诅咒槽唯一）→ 献祭（读条，最后）。
            inline DotProfile const* DotProfileOf(Spec spec)
            {
                static DotProfile const shadow{{"shadow word: pain", "vampiric touch", nullptr},
                    {true, true, true}, {false, false, false}, 2, 0, 0};
                static DotProfile const affliction{{"corruption", "siphon life", "unstable affliction"},
                    {true, true, true}, {false, false, false}, 3, 0, 0};
                static DotProfile const destruction{{"corruption", "curse of doom", "immolate"},
                    {true, true, true}, {false, true, false}, 3, 0, 0};
                // [2026-12-10 站长口径] 恶魔术同样共用这套多目标覆盖（技能与毁灭一致，瞬发优先）；
                //   诅咒位与毁灭术一致改用厄运诅咒（CoD），不再铺痛苦诅咒。
                static DotProfile const demonology{{"corruption", "curse of doom", "immolate"},
                    {true, true, true}, {false, true, false}, 3, 0, 0};
                static DotProfile const balance{{"moonfire", "insect swarm", nullptr},
                    {true, true, true}, {false, false, false}, 2, 0, 0};
                switch (spec)
                {
                    case Spec::Shadow: return &shadow;
                    case Spec::Affliction: return &affliction;
                    case Spec::Destruction: return &destruction;
                    case Spec::Demonology: return &demonology;
                    case Spec::Balance: return &balance;
                    default: return nullptr;
                }
            }
        }
    }
}
