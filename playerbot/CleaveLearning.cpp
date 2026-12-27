#include "playerbot/playerbot.h"
#include "playerbot/CleaveLearning.h"
#include "playerbot/HazardModel.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "Database/DatabaseEnv.h"
#include "Spells/SpellMgr.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <utility>

namespace ai::cleave
{
    namespace
    {
        using Source = std::pair<uint32, uint32>; // Exact map (including 0), creature template.
        struct Front
        {
            float radius;
            float cosine;
            bool persisted;
        };
        using Spells = std::map<uint32, Front>;
        std::mutex learnedMutex;
        std::map<Source, Spells> learned;

        bool FrontalEffect(SpellEntry const* spell, SpellEffectIndex effect)
        {
            if (!spell->Effect[effect]) return false;
            auto cone = [](uint32 target)
            {
                return target == TARGET_ENUM_UNITS_ENEMY_IN_CONE_24
                    || target == TARGET_ENUM_UNITS_ENEMY_IN_CONE_54;
            };
            bool const frontal = cone(spell->EffectImplicitTargetA[effect]) || cone(spell->EffectImplicitTargetB[effect])
                || (spell->HasAttribute(SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING)
                    && spell->EffectChainTarget[effect] > 1
                    && spell->EffectImplicitTargetA[effect] == TARGET_UNIT_ENEMY);
            return frontal && IsSpellEffectDamage(*spell, effect);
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

        float Degrees(SpellEntry const* spell)
        {
            if (spell->HasAttribute(SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING)) return 180.0f;
            auto const* cone = sSpellCones.LookupEntry<SpellCone>(sSpellMgr.GetFirstSpellInChain(spell->Id));
            return cone ? float(cone->coneAngle) : 60.0f;
        }

        void Remember(Source source, SpellEntry const* spell, bool persisted)
        {
            auto& list = learned[source];
            if (list.count(spell->Id)) return;
            float const angle = Degrees(spell);
            float const arc = angle >= 180.0f ? angle : std::min(180.0f, angle + 10.0f);
            list.emplace(spell->Id, Front{SpellRadius(spell), std::cos(arc * float(M_PI) / 360.0f), persisted});
        }

        bool Active(Unit* enemy, uint32 spell)
        {
            return enemy->GetEntry() != zuljin::Boss || spell != zuljin::FlameBreath
                || enemy->HasAura(zuljin::DragonhawkForm);
        }
    }

    bool IsCleaveSpell(SpellEntry const* spell)
    {
        if (!spell) return false;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (FrontalEffect(spell, SpellEffectIndex(i)))
            {
                // Negative cones point backwards. A circular attack has no safe back.
                float const angle = Degrees(spell);
                return angle > 0.0f && angle < 360.0f;
            }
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
                Remember({f[0].GetUInt32(), f[1].GetUInt32()}, spell, true);
        } while (rows->NextRow());
        // Known from the encounter script, including the very first breath.
        auto const* breath = sSpellTemplate.LookupEntry<SpellEntry>(zuljin::FlameBreath);
        if (IsCleaveSpell(breath)) Remember({568, zuljin::Boss}, breath, false);
        sLog.outString("[CLEAVE-LEARN] loaded %u creature sources", uint32(learned.size()));
    }

    void ObserveCast(Unit* caster, SpellEntry const* spell)
    {
        // Native SPELL_GO updates the live model without writing every cast to the database.
        if (!caster || caster->GetTypeId() != TYPEID_UNIT || !caster->GetEntry()
            || !caster->IsInCombat() || !IsCleaveSpell(spell) || caster->GetBeneficiaryPlayer()) return;
        std::lock_guard<std::mutex> lock(learnedMutex);
        Remember({caster->GetMapId(), caster->GetEntry()}, spell, false);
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
            Source const source{killer->GetMapId(), killer->GetEntry()};
            Remember(source, spell, false);
            if (std::exchange(learned.at(source).at(spell->Id).persisted, true)) return;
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

    bool ConeBlocks(Player* bot, Unit* enemy, float distance, float cosine)
    {
        // The widest cone and the longest reach may belong to different spells.
        float const padding = bot->GetCombatReach() + enemy->GetCombatReach() + 1.0f;
        std::lock_guard<std::mutex> lock(learnedMutex);
        auto const source = learned.find({enemy->GetMapId(), enemy->GetEntry()});
        if (source == learned.end()) return false;
        for (auto const& [id, front] : source->second)
            if (distance <= front.radius + padding && cosine >= front.cosine && Active(enemy, id))
                return true;
        return false;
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
            if (!Active(enemy, spell.first)) continue;
            float const radius = spell.second.radius + bot->GetCombatReach() + enemy->GetCombatReach() + 1.0f;
            if (!out.spell || radius > out.radius) out.spell = spell.first;
            out.radius = std::max(out.radius, radius);
        }
        return out.spell != 0;
    }
}
