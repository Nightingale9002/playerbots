#pragma once
#include "Spells/PlayerSpellTiming.h"
#include "Spells/CombatMath.h"
#include "Spells/CombatFrozen.h"
#include "Spells/CombatSpellHit.h"
#include "Entities/Item.h"
#include "Globals/ObjectMgr.h"
#include "World/World.h"
#include "Combat/PlayerRegeneration.h"
#include "playerbot/Talentspec.h"
#include "Spells/Spell.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"
#include "../../../../dep/json/json.hpp"
#include <array>
#include <vector>

// Use the same exceptions, equipment and quest rules as UseItemAction.cpp.
bool RequiresItemToUse(ItemPrototype const*, PlayerbotAI*, Player*);

namespace pvp_lab_native
{
    // Only the lab mailbox can create a script, after validating both dedicated accounts.
    struct Parity
    {
        using Data = nlohmann::json;
        using Action = std::vector<uint32>; // milliseconds, actor, spell (0 = move), optional direction
        std::vector<Action> script;
        std::size_t next = 0;
        uint32 start = 0;
        uint32 duration = 0;
        Data report;
        bool active = false;

        static std::vector<uint32> Spells(unsigned index)
        {
            return index ? std::vector<uint32>{6554,30330,25212,25275} : std::vector<uint32>{27072,27088,30455};
        }

        static uint32 ChargeTrigger(SpellEntry const* s)
        {
            if (!s || s->Effect[0]!=SPELL_EFFECT_CHARGE || s->Effect[1]!=SPELL_EFFECT_TRIGGER_SPELL)
                return 0;
            return s->EffectTriggerSpell[1];
        }

        // Keep explicit and mixed targets unchanged. For a pure source area the
        // spell selects enemies itself, after CheckRange checks the cast unit.
        static bool CasterArea(SpellEntry const* s)
        {
            if (!s || s->Targets || IsSpellRequireTarget(s))
                return false;
            bool found = false;
            for (unsigned i = 0; i < MAX_EFFECT_INDEX; ++i)
            {
                if (!s->Effect[i])
                    continue;
                if (s->EffectImplicitTargetA[i] != TARGET_LOCATION_CASTER_SRC ||
                    s->EffectImplicitTargetB[i] != TARGET_ENUM_UNITS_ENEMY_AOE_AT_SRC_LOC)
                    return false;
                found = true;
            }
            return found;
        }

        bool Parse(Data const& input)
        {
            if (!input.is_array() || input.empty() || input.size() > 64)
                return false;
            for (auto const& row : input)
            {
                if (!row.is_array() || (row.size() != 3 && row.size() != 4))
                    return false;
                for (auto const& field : row)
                    if (!field.is_number_unsigned() || field.get<uint64>() > 60000)
                        return false;
                Action line = row.get<Action>();
                if (line.size()==4 && (line[2] || line[3]<2 || line[3]>5))
                    return false;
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
            Data frozen = Data::array();
            float const modifier = s->Id == 30455 ? Combat::IceLanceModifier(e,true) : 1.f;
            if (lo < 0 || hi < lo || hi-lo > 512)
                return nullptr;
            for (int32 i = 0; i <= int32(hi-lo); ++i)
            {
                float value = lo + i;
                p->ApplySpellMod(s->Id,SPELLMOD_ALL_EFFECTS,value,false);
                SpellModOp const mods[] = {SPELLMOD_EFFECT1,SPELLMOD_EFFECT2,SPELLMOD_EFFECT3};
                p->ApplySpellMod(s->Id,mods[e],value,false);
                auto mask = GetSpellSchoolMask(s);
                if (s->DmgClass==SPELL_DAMAGE_CLASS_MELEE)
                {
                    auto done=p->MeleeDamageBonusDone(target,uint32(value),BASE_ATTACK,mask,s,e,SPELL_DIRECT_DAMAGE,1,true,false);
                    values.push_back(target->MeleeDamageBonusTaken(p,done,BASE_ATTACK,mask,s,e,SPELL_DIRECT_DAMAGE));
                    continue;
                }
                auto done = p->SpellDamageBonusDone(target,mask,s,e,uint32(value),SPELL_DIRECT_DAMAGE,1,false);
                values.push_back(target->SpellDamageBonusTaken(p,mask,s,e,done,SPELL_DIRECT_DAMAGE,1,false));
                if (modifier != 1.f)
                    frozen.push_back(target->SpellDamageBonusTaken(p,mask,s,e,uint32(done * modifier),SPELL_DIRECT_DAMAGE,1,false));
            }
            Data result = {{"first",int32(lo)},{"values",values}};
            if (!frozen.empty()) result["frozen"] = frozen;
            // Snapshot the exact post-resilience amounts, without rolling or
            // changing the target's aura state. The duel starts unfrozen.
            auto mask=GetSpellSchoolMask(s);
            if (!s->HasAttribute(SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS) &&
                !s->HasAttribute(SPELL_ATTR_EX2_CANT_CRIT) && p->CanCrit(s,mask,GetWeaponAttackType(s)))
            {
                float chance=p->CalculateSpellCritChance(target,mask,s);
                float bonus=0.f;
                if (p->GetCritChance(s,mask)>=0.005f)
                    for (auto* aura : p->GetScriptedLocationAuras(SCRIPT_LOCATION_CRIT_CHANCE))
                        if (aura->isAffectedOnSpell(s))
                            bonus+=Combat::ShatterBonus(aura->GetModifier()->m_miscvalue);
                result["crit"]=chance_u(chance);
                result["crit_frozen"]=chance_u(std::min(100.f,chance+bonus));
                for (auto const& v : values)
                    result["crit_values"].push_back(p->CalculateCritAmount(target,v.get<uint32>(),s));
                for (auto const& v : frozen)
                    result["crit_frozen_values"].push_back(p->CalculateCritAmount(target,v.get<uint32>(),s));
            }
            return result;
        }

        struct Preview : Spell
        {
            using Spell::Spell;
            using Spell::GetMinMaxRange;
            bool HasAuraScript() const { return m_auraScript!=nullptr; }
        };

        // Snapshot eligible talent effects from the actual caster and server proc rules.
        // Only the two direct spell procs and the target-trigger root are supported.
        static void Procs(Player* p, Player* target, SpellEntry const* s, Data& skill, bool triggered)
        {
            for (auto* aura : p->GetAurasByType(SPELL_AURA_ADD_TARGET_TRIGGER))
            {
                auto* passive=aura->GetSpellProto();
                auto e=aura->GetEffIndex();
                uint32 id=passive->EffectTriggerSpell[e];
                if (id!=12494 || !aura->isAffectedOnSpell(s)) continue;
                auto const* root=sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!root) continue;
                int32 base=aura->GetBasePoints();
                auto die=Combat::MagicSpellDie(p,target,root,GetSpellSchoolMask(root));
                skill["frostbite"]={{"talent",passive->Id},{"spell",id},
                    {"chance",p->CalculateSpellEffectValue(target,passive,e,&base,false,false)},
                    {"duration",CalculateSpellDuration(root,p,target,nullptr)},
                    {"dr",uint32(GetDiminishingReturnsGroupForSpell(root,true))},
                    {"resist",die.chance[UNIT_COMBAT_DIE_RESIST]}};
            }
            if (triggered || s->DmgClass!=SPELL_DAMAGE_CLASS_MAGIC) return;
            for (auto* aura : p->GetAurasByType(SPELL_AURA_PROC_TRIGGER_SPELL))
            {
                auto const* passive=aura->GetSpellProto();
                auto e=aura->GetEffIndex();
                uint32 id=passive->EffectTriggerSpell[e];
                if (id!=12536 && id!=12579) continue;
                auto const* rule=sSpellMgr.GetSpellProcEvent(passive->Id);
                auto flags=rule && rule->procFlags ? rule->procFlags : passive->procFlags;
                if (!SpellMgr::IsSpellProcEventCanTriggeredBy(rule,flags,s,PROC_FLAG_DEAL_HARMFUL_SPELL,PROC_EX_NORMAL_HIT))
                    continue;
                if (rule && rule->spellFamilyMask[e])
                {
                    if (!s->IsFitToFamilyMask(rule->spellFamilyMask[e])) continue;
                }
                else if (!aura->CanProcFrom(s,rule ? rule->procEx : 0u,PROC_EX_NORMAL_HIT,true,false,!rule || !rule->schoolMask))
                    continue;
                auto const* proc=sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!proc) continue;
                float chance=rule && rule->customChance ? rule->customChance : float(passive->procChance);
                p->ApplySpellMod(passive->Id,SPELLMOD_CHANCE_OF_SUCCESS,chance,false);
                auto* receiver=id==12536 ? p : target;
                skill[id==12536 ? "clearcasting" : "winter"]={{"talent",passive->Id},{"spell",id},
                    {"chance",chance},{"duration",CalculateSpellDuration(proc,p,receiver,nullptr)},
                    {"cooldown",rule ? rule->cooldown : 0u},
                    {"amount",p->CalculateSpellEffectValue(receiver,proc,EFFECT_INDEX_0,nullptr,false,false)}};
            }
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
            state["attack_power"]=p->GetTotalAttackPowerValue(BASE_ATTACK);
            state["reach"]=p->GetCombinedCombatReach(target,true,0.f);
            state["spline_sync_remaining"]=p->GetSplineSyncRemaining();
            state["leeway"]=MELEE_LEEWAY;
            state["regen"]={{"elapsed",p->GetRegenElapsed()},{"period",REGEN_TIME_FULL},
                {"peaceHp",Combat::HealthRegeneration(*p,false,REGEN_TIME_FULL)},
                {"combatHp",Combat::HealthRegeneration(*p,true,REGEN_TIME_FULL)},
                {"rageLoss",p->GetPowerType()==POWER_RAGE && !p->HasAuraType(SPELL_AURA_INTERRUPT_REGEN)
                    ? uint32(Combat::RageDecay(*p,REGEN_TIME_FULL)) : 0u}};
            // Active Ice Armor is independent of the learned rank and may proc on a full absorb.
            for (auto* aura : p->GetAurasByType(SPELL_AURA_PROC_TRIGGER_SPELL))
            {
                auto const* armor=aura->GetSpellProto();
                uint32 id=armor->EffectTriggerSpell[aura->GetEffIndex()];
                if (id!=7321) continue;
                auto const* spell=sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!spell || armor->procChance!=100) continue;
                int32 slow=p->CalculateSpellEffectValue(target,spell,EFFECT_INDEX_0,nullptr,false,false);
                int32 haste=p->CalculateSpellEffectValue(target,spell,EFFECT_INDEX_1,nullptr,false,false);
                float base=target->GetFloatValue(UNIT_FIELD_BASEATTACKTIME);
                float modified=base;
                ApplyPercentModFloatVar(modified,-float(haste),true);
                auto die=Combat::MagicSpellDie(p,target,spell,GetSpellSchoolMask(spell));
                state["chill"]={{"armor",armor->Id},{"spell",id},{"remaining",aura->GetAuraDuration()},
                    {"duration",CalculateSpellDuration(spell,p,target,nullptr)},{"slow",slow},{"haste",haste},
                    {"delayChange",int32(modified-base)},{"resist",die.chance[UNIT_COMBAT_DIE_RESIST]},
                    {"swing",bool(armor->procFlags&PROC_FLAG_TAKE_MELEE_SWING)},
                    {"melee",bool(armor->procFlags&PROC_FLAG_TAKE_MELEE_ABILITY)}};
                Procs(p,target,spell,state["chill"],true);
            }
            if (p->GetPowerType()==POWER_MANA)
                state["manaRegen"]={{"max",p->GetMaxPower(POWER_MANA)},{"elapsed",p->GetRegenElapsed()},
                    {"period",REGEN_TIME_FULL},{"interrupted",p->GetLastManaUseRemaining()},
                    {"normal",p->GetFloatValue(PLAYER_FIELD_MOD_MANA_REGEN)},
                    {"casting",p->GetFloatValue(PLAYER_FIELD_MOD_MANA_REGEN_INTERRUPT)},
                    {"rate",sWorld.getConfig(CONFIG_FLOAT_RATE_POWER_MANA)}};
            for (auto* aura : p->GetAurasByType(SPELL_AURA_MOD_POWER_REGEN))
                if (aura->GetId()==12296 && aura->GetModifier()->m_miscvalue==POWER_RAGE)
                    state["rageRegen"]={{"id",aura->GetId()},{"remaining",aura->GetPeriodicTimer()},
                        {"period",aura->GetModifier()->periodictime},{"amount",aura->GetModifier()->m_amount}};
            for (unsigned i=0;i<MAX_STATS;++i)
                state["stats"].push_back(p->GetStat(Stats(i)));
            for (unsigned i=0;i<MAX_SPELL_SCHOOL;++i)
                state["resistances"].push_back(p->GetResistance(SpellSchools(i)));
            state["engineering"]=p->GetSkillValuePure(SKILL_ENGINEERING);
            for (auto* shield : p->GetAurasByType(SPELL_AURA_SCHOOL_ABSORB))
                state["shields"].push_back({{"id",shield->GetId()},{"capacity",shield->GetModifier()->m_amount},
                    {"schools",shield->GetModifier()->m_miscvalue},{"remaining",shield->GetAuraDuration()},
                    {"charges",shield->GetHolder()->GetAuraCharges()},{"passive",IsPassiveSpell(shield->GetSpellProto())}});
            TalentSpec current(p);
            state["talent_link"]=current.GetTalentLink();
            for (auto const& t : current.talents)
                if (t.rank>0 && t.rank<=t.maxRank)
                {
                    auto id=t.talentInfo->RankID[t.rank-1];
                    state["talents"].push_back(id);
                    if (auto proc=Combat::SecondWindProc(id))
                        state["controlProc"]={{"talent",id},{"spell",proc}};
                    if (sSpellMgr.GetFirstSpellInChain(id)==16487 && p->HasAura(id))
                    {
                        auto const* passive=sSpellTemplate.LookupEntry<SpellEntry>(id);
                        auto const* rule=sSpellMgr.GetSpellProcEvent(id);
                        if (passive && rule && rule->procEx==PROC_EX_CRITICAL_HIT &&
                            !rule->cooldown && !rule->ppmRate && !rule->customChance && passive->procChance==100)
                            state["critProc"]={{"talent",id},{"spell",passive->EffectTriggerSpell[0]}};
                    }
                }
            for (uint32 entry : {22829u,23737u,32413u})
                if (auto const* proto=sObjectMgr.GetItemPrototype(entry))
                {
                    auto* item=p->GetItemByEntry(entry);
                    bool needs=RequiresItemToUse(proto,p->GetPlayerbotAI(),p);
                    state["items"][std::to_string(entry)]={{"count",item ? item->GetCount() : 0u},
                        {"requires_item",needs},{"usable",(!needs || item) && p->CanUseItem(proto)==EQUIP_ERR_OK}};
                }
            for (uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
                if (auto* item=p->GetItemByPos(INVENTORY_SLOT_BAG_0,slot))
                {
                    state["gear"][std::to_string(slot)] = item->GetEntry();
                    if (auto skill = item->GetSkill())
                        state["skills"][std::to_string(skill)] = p->GetSkillValuePure(skill);
                }
            auto abilities=Spells(index);
            std::vector<uint32> triggered;
            for (uint32 id : abilities)
                if (auto child=ChargeTrigger(sSpellTemplate.LookupEntry<SpellEntry>(id)))
                    triggered.push_back(child);
            abilities.insert(abilities.end(),triggered.begin(),triggered.end());
            for (uint32 entry : {23737u,32413u})
                if (auto const* proto=sObjectMgr.GetItemPrototype(entry))
                    abilities.push_back(proto->Spells[0].SpellId);
            for (uint32 id : abilities)
            {
                auto const* s = sSpellTemplate.LookupEntry<SpellEntry>(id);
                bool fromItem = id==30217 || id==39965;
                bool child=std::find(triggered.begin(),triggered.end(),id)!=triggered.end();
                if (!s || (!fromItem && !child && !p->HasSpell(id)))
                    continue;
                Preview preview(p,s,TRIGGERED_NONE);
                Data skill = {{"caster_area",CasterArea(s)},{"cast",GetSpellCastTime(s,p,&preview,false)},
                    {"cost",Spell::CalculatePowerCost(s,p,&preview,nullptr,false)},
                    {"duration",CalculateSpellDuration(s,p,target,nullptr)},
                    {"gcd",Combat::PlayerGCD(*p,*s,false)},
                    {"cooldown",Combat::ModifiedCooldown(*p,id,s->RecoveryTime,false)},
                    {"category",Combat::ModifiedCooldown(*p,id,s->CategoryRecoveryTime,false)}};
                for (unsigned e=0;e<3;++e)
                    if (s->Effect[e]==SPELL_EFFECT_APPLY_AURA && s->EffectApplyAuraName[e]==SPELL_AURA_MOD_ROOT
                        && (GetSpellSchoolMask(s)&SPELL_SCHOOL_MASK_FROST))
                        skill["freezes"] = true;
                for (unsigned e=0;e<3;++e)
                    if (s->Effect[e]==SPELL_EFFECT_APPLY_AURA && s->EffectApplyAuraName[e]==SPELL_AURA_MOD_DECREASE_SPEED
                        && (s->EffectDieSides[e]==0 || s->EffectDieSides[e]==1) && s->EffectDicePerLevel[e]==0.f)
                        skill["aura_values"][std::to_string(e)]=p->CalculateSpellEffectValue(target,s,SpellEffectIndex(e),nullptr,false,false);
                for (unsigned e=0;e<3;++e)
                    if (s->Effect[e]==SPELL_EFFECT_SCHOOL_DAMAGE &&
                        (s->DmgClass==SPELL_DAMAGE_CLASS_MAGIC || s->DmgClass==SPELL_DAMAGE_CLASS_MELEE))
                        skill["direct"][std::to_string(e)] = DirectTable(p,target,s,SpellEffectIndex(e));
                skill["allowed"]=GetErrorAtShapeshiftedCast(s,uint32(p->GetShapeshiftForm()))==SPELL_CAST_OK;
                skill["melee"]=s->DmgClass==SPELL_DAMAGE_CLASS_MELEE;
                if (!fromItem) Procs(p,target,s,skill,false);
                if (!fromItem && !CasterArea(s))
                {
                    preview.m_targets.setUnitTarget(target);
                    auto range=preview.GetMinMaxRange(true);
                    skill["minRange"]=range.first;
                    skill["maxRange"]=range.second;
                    if (auto trigger=ChargeTrigger(s))
                        skill["charge"]={{"trigger",trigger},{"speed",s->speed!=0.f ? s->speed : BASE_CHARGE_SPEED},
                                         {"offset",target->GetCombatReach()}};
                }
                skill["blocks_regen"]=s->powerType==POWER_MANA && !s->HasAttribute(SPELL_ATTR_EX2_DONT_BLOCK_MANA_REGEN);
                for (auto* aura : target->GetAurasByType(SPELL_AURA_PROC_TRIGGER_SPELL))
                {
                    if (sSpellMgr.GetFirstSpellInChain(aura->GetId())!=16487) continue;
                    auto const* rule=sSpellMgr.GetSpellProcEvent(aura->GetId());
                    if (!rule) continue;
                    auto flags=rule->procFlags ? rule->procFlags : aura->GetSpellProto()->procFlags;
                    auto incoming=s->DmgClass==SPELL_DAMAGE_CLASS_MELEE ? PROC_FLAG_TAKE_MELEE_ABILITY : PROC_FLAG_TAKE_HARMFUL_SPELL;
                    if (SpellMgr::IsSpellProcEventCanTriggeredBy(rule,flags,s,incoming,PROC_EX_CRITICAL_HIT))
                        skill["triggers_crit_proc"]=true;
                }
                // Save cumulative sides, not random outcomes. This represents
                // the current facing and defenses of this particular pair.
                auto& misses=skill["miss_rolls"]=Data::array();
                if (!s->HasAttribute(SPELL_ATTR_EX3_NO_AVOIDANCE))
                {
                    Combat::AbilityDie die;
                    if (s->DmgClass==SPELL_DAMAGE_CLASS_MELEE || s->DmgClass==SPELL_DAMAGE_CLASS_RANGED)
                        die=Combat::MeleeSpellDie(p,target,s);
                    else if (s->DmgClass==SPELL_DAMAGE_CLASS_MAGIC)
                        die=Combat::MagicSpellDie(p,target,s,GetSpellSchoolMask(s));
                    for (uint32 roll=1;roll<=10000;)
                    {
                        auto side=die.roll(roll);
                        auto miss=Combat::AbilityMiss(side);
                        if (miss==SPELL_MISS_NONE) break;
                        roll+=die.chance[side];
                        int32 refund=s->HasAttribute(SPELL_ATTR_EX_DISCOUNT_POWER_ON_MISS)
                            ? Combat::MissRefund(miss,skill["cost"].get<int32>()) : 0;
                        misses.push_back({roll-1,uint32(miss),refund});
                    }
                }
                auto const group=GetDiminishingReturnsGroupForSpell(s,false);
                skill["dr"]=uint32(group);
                int32 duration=skill["duration"].get<int32>();
                target->ApplyDiminishingToDuration(group,duration,p,DIMINISHING_LEVEL_1,false,s,preview.HasAuraScript());
                skill["duration"]=duration;
                skill["triggers_control_proc"]=(GetAllSpellMechanicMask(s)&IMMUNE_TO_ROOT_AND_STUN_MASK)!=0;
                state[child ? "triggered" : fromItem ? "item_spells" : "abilities"][std::to_string(id)] = skill;
            }
            return state;
        }

        // Only for the dedicated export job. Do not mutate stance in parity matches.
        static Data ProbeForms(Player* player, Player* opponent)
        {
            Data forms=Data::object();
            auto initial=player->GetShapeshiftForm();
            auto rage=player->GetPower(POWER_RAGE);
            if (initial!=FORM_BERSERKERSTANCE) return forms;
            for (uint32 id : {2457u,71u,2458u})
            {
                auto const* s=sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!s || !player->HasSpell(id)) continue;
                auto from=uint32(player->GetShapeshiftForm());
                player->SetPower(POWER_RAGE,player->GetMaxPower(POWER_RAGE));
                player->RemoveSpellCategoryCooldown(s->Category,false);
                player->CastSpell(player,id,TRIGGERED_OLD_TRIGGERED);
                if (uint32(player->GetShapeshiftForm())!=uint32(s->EffectMiscValue[0])) continue;
                auto& form=forms[std::to_string(id)];
                form={{"from",from},{"retained",player->GetPower(POWER_RAGE)},
                      {"cooldown",Combat::ModifiedCooldown(*player,id,s->CategoryRecoveryTime,false)},
                      {"self",Snapshot(player,opponent,1)},{"opponent",Snapshot(opponent,player,0)}};
            }
            player->SetPower(POWER_RAGE,rage);
            return forms;
        }

        static Data Sample(Player* p, unsigned index)
        {
            auto* cast = p->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            Data sample = {{"hp",p->GetHealth()},{"power",p->GetPower(p->GetPowerType())},
                {"xy",{p->GetPositionX(),p->GetPositionY()}},{"cast",cast ? cast->m_spellInfo->Id : 0u}};
            sample["combat"]=p->IsInCombat();
            sample["run_speed"]=p->GetSpeed(MOVE_RUN);
            sample["swing_ms"]=p->GetFloatValue(UNIT_FIELD_BASEATTACKTIME);
            for (uint32 id : {12536u,12579u,12494u})
                if (auto* h=p->GetSpellAuraHolder(id))
                {
                    sample["aura"][std::to_string(id)]={h->GetAuraDuration(),h->GetAuraMaxDuration()};
                    sample["stacks"][std::to_string(id)]=h->GetStackAmount();
                }
            if (auto* chill=p->GetSpellAuraHolder(7321))
                sample["aura"]["7321"]={chill->GetAuraDuration(),chill->GetAuraMaxDuration()};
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
            {
                if (auto* h = p->GetSpellAuraHolder(id))
                    sample["aura"][std::to_string(id)] = {h->GetAuraDuration(),h->GetAuraMaxDuration()};
                if (auto child=ChargeTrigger(sSpellTemplate.LookupEntry<SpellEntry>(id)))
                    if (auto* h=p->GetSpellAuraHolder(child))
                        sample["aura"][std::to_string(child)]={h->GetAuraDuration(),h->GetAuraMaxDuration()};
            }
            for (auto* aura : p->GetAurasByType(SPELL_AURA_OBS_MOD_HEALTH))
                if (aura->GetAuraDuration()>0)
                    sample["aura"][std::to_string(aura->GetId())]={aura->GetAuraDuration(),aura->GetHolder()->GetAuraMaxDuration()};
            return sample;
        }
    };
}
