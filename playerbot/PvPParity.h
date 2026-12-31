#pragma once
#include "Spells/PlayerSpellTiming.h"
#include "Spells/CombatMath.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "../../../../dep/json/json.hpp"
#include <array>
#include <vector>

namespace pvp_lab_native
{
    // Only the lab mailbox can create a script, after validating both dedicated accounts.
    struct Parity
    {
        using Data = nlohmann::json;
        using Action = std::array<uint32,3>; // milliseconds, actor, learned spell (zero = advance)
        std::vector<Action> script;
        std::size_t next = 0;
        uint32 start = 0;
        uint32 duration = 0;
        Data report;
        bool active = false;

        static std::vector<uint32> Spells(unsigned index)
        {
            return index ? std::vector<uint32>{6554,30330} : std::vector<uint32>{27072,27088,30455};
        }

        bool Parse(Data const& input)
        {
            if (!input.is_array() || input.empty() || input.size() > 64)
                return false;
            for (auto const& row : input)
            {
                if (!row.is_array() || row.size() != 3)
                    return false;
                for (auto const& field : row)
                    if (!field.is_number_unsigned() || field.get<uint64>() > 60000)
                        return false;
                Action line = row.get<Action>();
                if (line[0] % 50 || line[1] > 1 || (!script.empty() && line[0] <= script.back()[0]))
                    return false;
                auto allowed = Spells(line[1]);
                if (line[2] && std::find(allowed.begin(),allowed.end(),line[2]) == allowed.end())
                    return false;
                script.push_back(line);
            }
            duration = script.back()[0] + 3500;
            active = true;
            report = Data{{"script",script},{"samples",Data::array()},{"casts",Data::array()}};
            return true;
        }

        // Compute the unbuffed direct-hit mapping before actions. No observed damage or
        // cast result is fed back into the offline simulation.
        static Data DirectTable(Player* p, Player* target, SpellEntry const* s, SpellEffectIndex e)
        {
            auto bound = [&](bool upper)
            {
                return Combat::RollEffect(float(s->EffectBasePoints[e]), s->EffectBaseDice[e],
                    s->EffectDieSides[e], s->EffectRealPointsPerLevel[e], s->EffectDicePerLevel[e],
                    p->GetSpellRank(s)/5, s->maxLevel, s->baseLevel, s->spellLevel, upper,
                    [](int32 low, int32) { return low; });
            };
            float lo = bound(false), hi = bound(true);
            Data values = Data::array();
            if (lo < 0 || hi < lo || hi-lo > 512)
                return nullptr;
            for (int32 i = 0; i <= int32(hi-lo); ++i)
            {
                float value = lo + i;
                p->ApplySpellMod(s->Id,SPELLMOD_ALL_EFFECTS,value,false);
                SpellModOp const mods[] = {SPELLMOD_EFFECT1,SPELLMOD_EFFECT2,SPELLMOD_EFFECT3};
                p->ApplySpellMod(s->Id,mods[e],value,false);
                auto mask = GetSpellSchoolMask(s);
                auto done = p->SpellDamageBonusDone(target,mask,s,e,uint32(value),SPELL_DIRECT_DAMAGE,1,false);
                values.push_back(target->SpellDamageBonusTaken(p,mask,s,e,done,SPELL_DIRECT_DAMAGE,1,false));
            }
            return Data{{"first",int32(lo)},{"values",values}};
        }

        static Data Snapshot(Player* p, Player* target, unsigned index)
        {
            float low, high;
            p->CalculateMinMaxDamage(BASE_ATTACK,true,low,high);
            Data state = {{"guid",p->GetGUIDLow()},{"class",p->getClass()},{"level",p->GetLevel()},
                {"hp",p->GetHealth()},{"mana",p->GetPower(POWER_MANA)},{"rage",p->GetPower(POWER_RAGE)},
                {"form",uint32(p->GetShapeshiftForm())},{"armor",p->GetArmor()},
                {"speed",p->GetSpeed(MOVE_RUN)},{"delay",p->GetAttackTime(BASE_ATTACK)},
                {"min",p->GetFloatValue(UNIT_FIELD_MINDAMAGE)},{"max",p->GetFloatValue(UNIT_FIELD_MAXDAMAGE)},
                {"normMin",low},{"normMax",high},{"rageBonus",p->GetTotalAuraModifier(SPELL_AURA_MOD_RAGE_FROM_DAMAGE_DEALT)},
                {"position",{p->GetPositionX(),p->GetPositionY(),p->GetPositionZ()}}};
            for (uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
                if (auto* item=p->GetItemByPos(INVENTORY_SLOT_BAG_0,slot))
                    state["gear"][std::to_string(slot)] = item->GetEntry();
            for (uint32 id : Spells(index))
            {
                auto const* s = sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!s || !p->HasSpell(id))
                    continue;
                Spell preview(p,s,TRIGGERED_NONE);
                Data skill = {{"cast",GetSpellCastTime(s,p,&preview,false)},
                    {"cost",Spell::CalculatePowerCost(s,p,&preview,nullptr,false)},
                    {"duration",CalculateSpellDuration(s,p,target,nullptr)},
                    {"gcd",Combat::PlayerGCD(*p,*s,false)},
                    {"cooldown",Combat::ModifiedCooldown(*p,id,s->RecoveryTime,false)},
                    {"category",Combat::ModifiedCooldown(*p,id,s->CategoryRecoveryTime,false)}};
                for (unsigned e=0;e<3;++e)
                    if (s->Effect[e]==SPELL_EFFECT_SCHOOL_DAMAGE && s->DmgClass==SPELL_DAMAGE_CLASS_MAGIC)
                        skill["direct"][std::to_string(e)] = DirectTable(p,target,s,SpellEffectIndex(e));
                state["abilities"][std::to_string(id)] = skill;
            }
            return state;
        }

        static Data Sample(Player* p, unsigned index)
        {
            auto* cast = p->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            Data sample = {{"hp",p->GetHealth()},{"power",p->GetPower(p->GetPowerType())},
                {"xy",{p->GetPositionX(),p->GetPositionY()}},{"cast",cast ? cast->m_spellInfo->Id : 0u}};
            for (auto id : Spells(index))
            {
                auto const* s = sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!s) continue;
                uint32 spell=0, category=0, gcd=0;
                bool permanent=false;
                p->GetCooldownRemainingMs(*s,spell,category,gcd,permanent);
                if (spell || category || gcd || permanent)
                    sample["cd"][std::to_string(id)] = {spell,category,gcd,permanent};
            }
            for (auto id : Spells(1-index))
                if (auto* h = p->GetSpellAuraHolder(id))
                    sample["aura"][std::to_string(id)] = {h->GetAuraDuration(),h->GetAuraMaxDuration()};
            return sample;
        }
    };
}
