#include "playerbot/playerbot.h"
#include "playerbot/CleaveLearning.h"
#include "playerbot/HazardModel.h"
#include "Database/DatabaseEnv.h"
#include "Spells/SpellMgr.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace ai::cleave
{
    namespace
    {
        using Source = std::pair<uint32, uint32>; // Exact map (including 0), creature template.
        using Spells = std::map<uint32, float>;
        std::mutex learnedMutex;
        std::map<Source, Spells> learned;

        bool FrontalEffect(SpellEntry const* spell, SpellEffectIndex effect)
        {
            if (!IsSpellEffectDamage(*spell, effect)) return false;
            auto cone = [](uint32 target)
            {
                return target == TARGET_ENUM_UNITS_ENEMY_IN_CONE_24
                    || target == TARGET_ENUM_UNITS_ENEMY_IN_CONE_54;
            };
            return cone(spell->EffectImplicitTargetA[effect]) || cone(spell->EffectImplicitTargetB[effect])
                || (spell->HasAttribute(SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING)
                    && spell->EffectChainTarget[effect] > 1
                    && spell->EffectImplicitTargetA[effect] == TARGET_UNIT_ENEMY);
        }

        float SpellRadius(SpellEntry const* spell)
        {
            float radius = 0.0f;
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
            {
                SpellEffectIndex const effect = SpellEffectIndex(i);
                if (!FrontalEffect(spell, effect)) continue;
                if (spell->HasAttribute(SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING)
                    && spell->EffectChainTarget[effect] > 1)
                    radius = std::max(radius, GetSpellMaxRange(sSpellRangeStore.LookupEntry(spell->rangeIndex)));
                if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[effect]))
                    radius = std::max(radius, GetSpellRadius(entry));
            }
            return radius;
        }
    }

    bool IsCleaveSpell(SpellEntry const* spell)
    {
        if (!spell) return false;
        bool named = false;
        for (char const* localized : spell->SpellName)
        {
            std::string name = localized ? localized : "";
            for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (name.find("cleave") != std::string::npos || name.find("顺劈") != std::string::npos
                || name.find("順劈") != std::string::npos) { named = true; break; }
        }
        if (!named) return false;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (FrontalEffect(spell, SpellEffectIndex(i))) return true;
        return false;
    }

    void Load()
    {
        auto rows = CharacterDatabase.Query("SELECT `map`,`entry`,`spell` FROM `ai_playerbot_cleave`");
        std::lock_guard<std::mutex> lock(learnedMutex);
        if (rows) do
        {
            Field* f = rows->Fetch();
            SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(f[2].GetUInt32());
            if (f[1].GetUInt32() && IsCleaveSpell(spell))
                learned[{f[0].GetUInt32(), f[1].GetUInt32()}][spell->Id] = SpellRadius(spell);
        } while (rows->NextRow());
        sLog.outString("[CLEAVE-LEARN] loaded %u creature sources", uint32(learned.size()));
    }

    void ObserveDeath(Unit* killer, Unit* victim, SpellEntry const* spell)
    {
        // Any player's fatal hit is evidence, even without a nearby shaman/bot.
        // Player-controlled pets/charms and ordinary swings cannot teach a mob.
        if (!killer || !victim || victim->GetTypeId() != TYPEID_PLAYER
            || killer->GetTypeId() != TYPEID_UNIT || !killer->GetEntry()
            || killer->GetBeneficiaryPlayer() || !killer->IsInMap(victim) || !IsCleaveSpell(spell)) return;
        {
            std::lock_guard<std::mutex> lock(learnedMutex);
            if (!learned[{killer->GetMapId(), killer->GetEntry()}].emplace(spell->Id, SpellRadius(spell)).second)
                return;
        }
        CharacterDatabase.PExecute("INSERT IGNORE INTO `ai_playerbot_cleave` (`map`,`entry`,`spell`) "
            "VALUES (%u,%u,%u)", killer->GetMapId(), killer->GetEntry(), spell->Id);
        sLog.outError("[CLEAVE-LEARN] map=%u entry=%u spell=%u victim=%s",
            killer->GetMapId(), killer->GetEntry(), spell->Id, victim->GetName());
    }

    bool HasSources(uint32 map)
    {
        std::lock_guard<std::mutex> lock(learnedMutex);
        auto const it = learned.lower_bound({map, 0});
        return it != learned.end() && it->first.first == map;
    }

    bool Apply(Player* bot, Unit* enemy, hazard::Hazard& out)
    {
        std::lock_guard<std::mutex> lock(learnedMutex);
        auto const source = learned.find({enemy->GetMapId(), enemy->GetEntry()});
        if (source == learned.end()) return false;
        for (auto const& spell : source->second)
        {
            // Native spell reach plus both combat reaches, with the existing
            // frontal margin once. Keep the ordinary melee envelope as a floor.
            float const radius = spell.second + bot->GetCombatReach() + enemy->GetCombatReach() + 1.0f;
            if (!out.spell || radius > out.radius) out.spell = spell.first;
            out.radius = std::max(out.radius, radius);
        }
        return out.spell != 0;
    }
}
