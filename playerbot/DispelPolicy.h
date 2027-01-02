#pragma once
#include "Entities/Player.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <mutex>
#include <memory>
#include <string>
#include <vector>

namespace ai { namespace dispelpolicy {
    // [2026-12-10 站长口径] **同类规则只留一张表**（世界库热加载，5 秒刷新，无需重启/重载）：
    //   `ai_playerbot_boss_rule (dispel_ignore)` 一条规则 = 三个可选匹配条件（0/空 = 任意）：
    //     · aura_spell   按光环法术 id（来源不定的地面/环境 DoT 用它，例如灼烧土地 30129）
    //     · source_entry 按施加者生物 entry（能确认来源的，例如 Amani'shi Hatchling 的 Flame Buffet）
    //     · aura_name    按法术名（忽略大小写；不值得驱散的甲/减速，例如 demon skin / chilled）
    //   以前分散在 `IgnoreRules`、名字黑名单和 `PlayerbotAI.cpp` 里 `if (spellId == ...)` 的规则，
    //   现在全部落到这一张表；表缺失时退回内置默认，行为不回归。
    struct Rule
    {
        uint32 sourceEntry = 0;   // 0 = 任意来源
        uint32 auraSpell = 0;     // 0 = 任意法术
        std::string auraName;     // 空 = 任意法术名
    };

    inline std::mutex& Mutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    inline bool SameNameAsciiNoCase(char const* a, char const* b)
    {
        if (!a || !b) return false;
        for (; *a && *b; ++a, ++b)
        {
            char ca = *a, cb = *b;
            if (ca >= 'A' && ca <= 'Z') ca = char(ca - 'A' + 'a');
            if (cb >= 'A' && cb <= 'Z') cb = char(cb - 'A' + 'a');
            if (ca != cb) return false;
        }
        return *a == *b;
    }

    // 内置默认（只在表不存在时兜底）：与 DB 种子行逐条一致。
    inline std::vector<Rule> const& Defaults()
    {
        static std::vector<Rule> const defaults = {
            {0,     30129, ""},            // 灼烧土地：站立叠伤的地面 DoT，走出去而不是驱散
            {23598, 43299, ""},            // Amani'shi Hatchling: Flame Buffet（可叠火易伤）
            {0,     0,     "demon skin"},  // 以下：不值得驱散的常规甲/减速
            {0,     0,     "mage armor"},
            {0,     0,     "frost armor"},
            {0,     0,     "ice armor"},
            {0,     0,     "wavering will"},
            {0,     0,     "chilled"},
            {0,     0,     "mana tap"},
        };
        return defaults;
    }

    // [2026-12-11 修复] 热加载与读线程的并发释放：以前 `Rules()` 返回静态 vector 的**引用**，
    //   `lock_guard` 在函数返回时即析构，另一个地图线程刷新并 `swap` 就把旧元素释放了，
    //   读线程随后遍历的是已释放内存（ASan 离线复现 heap-use-after-free）。
    //   现在返回 `shared_ptr` 快照：写线程换表时旧表仍被读者持有，随最后一个读者一起释放。
    //   语义不变：5 秒刷新、查询失败保留上一份、表为空表示"全部规则失效"。
    inline std::shared_ptr<std::vector<Rule> const> Rules()
    {
        static std::shared_ptr<std::vector<Rule> const> rules;
        static uint32 checked = 0;
        static bool loaded = false;
        std::lock_guard<std::mutex> lock(Mutex());
        uint32 const now = WorldTimer::getMSTime();
        if (loaded && WorldTimer::getMSTimeDiff(checked, now) < 5000) return rules;
        checked = now ? now : 1;
        loaded = true;
        if (auto rows = WorldDatabase.Query(
                "SELECT entry,params->>'$.aura_spell',params->>'$.aura_name' FROM ai_playerbot_boss_rule WHERE "
                "kind='dispel_ignore' AND enabled=1 ORDER BY CAST(rule_key AS UNSIGNED)"))
        {
            auto next = std::make_shared<std::vector<Rule>>();
            do
            {
                Field* f = rows->Fetch();
                Rule rule;
                rule.sourceEntry = f[0].GetUInt32();
                rule.auraSpell = f[1].GetUInt32();
                rule.auraName = f[2].GetCppString();
                next->push_back(std::move(rule));
            } while (rows->NextRow());
            rules = std::move(next);
        }
        else if (!rules)
            rules = std::make_shared<std::vector<Rule> const>(Defaults());
        return rules;
    }

    inline bool Matches(Rule const& rule, uint32 auraSpell, uint32 sourceEntry, char const* auraName)
    {
        if (rule.auraSpell && rule.auraSpell != auraSpell) return false;
        if (rule.sourceEntry && rule.sourceEntry != sourceEntry) return false;
        if (!rule.auraName.empty()
            && (!auraName || !SameNameAsciiNoCase(auraName, rule.auraName.c_str()))) return false;
        return true;
    }

    inline uint32 CasterEntry(ObjectGuid const& caster)
    {
        return caster.IsCreature() ? caster.GetEntry() : 0;
    }

    // 统一入口：法术 + 施加者（可空）→ 是否属于"不驱散"规则。
    inline bool Ignored(SpellEntry const* proto, ObjectGuid const& caster)
    {
        if (!proto) return false;
        uint32 const spell = proto->Id;
        uint32 const sourceEntry = CasterEntry(caster);
        char const* name = proto->SpellName[0] ? (char const*)proto->SpellName[0] : nullptr;
        // 快照持有 shared_ptr：即使本线程遍历期间别的地图线程换了表，这份规则表也不会被释放。
        auto const rules = Rules();
        if (!rules) return false;
        for (auto const& rule : *rules)
            if (Matches(rule, spell, sourceEntry, name)) return true;
        return false;
    }

    // Repeated Earthbind, Frostbolt and Frost Shock slows do not justify a cleanse on
    // their own. They must not veto Fear or a trap on the same ally.
    inline bool RepeatingSnare(Unit const* target, SpellEntry const* spell)
    {
        return target && spell && (spell->Id == 3600 || spell->Id == 15530 || spell->Id == 46180) && target->GetMapId() == 585;
    }

    inline bool IgnoredAura(SpellAuraHolder const* holder)
    {
        return holder && Ignored(holder->GetSpellProto(), holder->GetCasterGuid());
    }

    inline uint32 IgnoredMask(Unit* target)
    {
        uint32 mask = 0;
        if (target)
            for (auto const& application : target->GetSpellAuraHolderMap())
                if (SpellAuraHolder const* holder = application.second)
                    if (!holder->IsPositive() && IgnoredAura(holder))
                        mask |= GetDispellMask(DispelType(holder->GetSpellProto()->Dispel));
        return mask;
    }

    inline bool AllowsMask(Player* bot, Unit* target, uint32 dispelMask)
    {
        return !bot || !target || !bot->IsFriend(target)
            || !(dispelMask & IgnoredMask(target));
    }

    inline bool AllowsCast(Player* bot, SpellEntry const* spell, Unit* target)
    {
        uint32 mask = 0;
        if (spell)
            for (uint32 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                if (spell->Effect[effect] == SPELL_EFFECT_DISPEL)
                    mask |= GetDispellMask(DispelType(spell->EffectMiscValue[effect]));
        // Native dispels choose randomly within every affected type. A safe
        // aura of another type cannot make a multi-type cleanse safe to cast.
        return AllowsMask(bot, target, mask);
    }
} }
