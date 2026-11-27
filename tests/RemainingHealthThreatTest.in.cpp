#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>
using uint32 = std::uint32_t;
using int32 = std::int32_t;
constexpr uint32 TYPEID_UNIT=1, TYPEID_PLAYER=2, MAX_EFFECT_INDEX=3;
enum SpellSchoolMask { SPELL_SCHOOL_MASK_NONE=0, SPELL_SCHOOL_MASK_NORMAL=1,
    SPELL_SCHOOL_MASK_FIRE=4, SPELL_SCHOOL_MASK_SHADOW=32 };
using SpellSchools=unsigned;
SpellSchools GetFirstSchoolInMask(SpellSchoolMask mask) {
    unsigned school=0;while (!(unsigned(mask)&(1u<<school)))++school;return school;
}
enum SpellModOp { SPELLMOD_THREAT, SPELLMOD_CASTING_TIME, SPELLMOD_COST };
enum SpellModType { SPELLMOD_FLAT, SPELLMOD_PCT };
constexpr int IN_MILLISECONDS=1000;
constexpr uint32 SPELL_ATTR_EX_NO_THREAT=1, SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS=2;
constexpr uint32 SPELL_AURA_MOD_THREAT=10, SPELL_AURA_MOD_CRITICAL_THREAT=11;
constexpr uint32 SPELL_AURA_ADD_FLAT_MODIFIER=107,SPELL_AURA_ADD_PCT_MODIFIER=108;
constexpr uint32 SPELL_EFFECT_SCHOOL_DAMAGE=2, SPELL_EFFECT_ENVIRONMENTAL_DAMAGE=7,
    SPELL_EFFECT_HEALTH_LEECH=9, SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL=17,
    SPELL_EFFECT_WEAPON_PERCENT_DAMAGE=31, SPELL_EFFECT_WEAPON_DAMAGE=58,
    SPELL_EFFECT_POWER_BURN=62, SPELL_EFFECT_THREAT=63, SPELL_EFFECT_THREAT_ALL=91,
    SPELL_EFFECT_NORMALIZED_WEAPON_DMG=121;
constexpr uint32 SPELL_AURA_PERIODIC_DAMAGE=3, SPELL_AURA_PROC_TRIGGER_DAMAGE=43,
    SPELL_AURA_PERIODIC_LEECH=53, SPELL_AURA_PERIODIC_DAMAGE_PERCENT=89,
    SPELL_AURA_POWER_BURN_MANA=162;
constexpr unsigned PLAYERSPELL_REMOVED=3;
struct SpellEntry {
    uint32 Id=0, SpellFamilyName=1, attrs=0;
    uint32 Effect[3]={}, EffectApplyAuraName[3]={}, EffectTriggerSpell[3]={};
    SpellSchoolMask school=SPELL_SCHOOL_MASK_FIRE;
    bool HasAttribute(uint32 attr)const{return (attrs&attr)!=0;}
};
SpellSchoolMask GetSpellSchoolMask(SpellEntry const* spell){return spell->school;}
std::map<uint32,SpellEntry> spells;
struct SpellTemplate {
    template<class T> T const* LookupEntry(uint32 id)const {
        auto found=spells.find(id);return found==spells.end()?nullptr:&found->second;
    }
}sSpellTemplate;
struct ServerFacade {
    SpellEntry const* LookupSpellInfo(uint32 id)const{return sSpellTemplate.LookupEntry<SpellEntry>(id);}
}sServerFacade;
struct SpellThreatEntry{unsigned threat=0;float multiplier=1,ap_bonus=0;};
struct SpellMgr {
    std::map<uint32,SpellThreatEntry> entries;
    SpellThreatEntry const* GetSpellThreatEntry(uint32 id)const {
        auto found=entries.find(id);return found==entries.end()?nullptr:&found->second;
    }
    float GetSpellThreatMultiplier(SpellEntry const* spell)const{
        if(!spell)return 1.0f;
        auto entry=GetSpellThreatEntry(spell->Id);return entry?entry->multiplier:1.0f;
    }
}sSpellMgr;
struct Player;
struct Aura;
struct ThreatManager{float mine=0;float getThreat(Player*)const{return mine;}};
struct Unit {
    uint32 type=TYPEID_UNIT,health=100,map=1,entry=1;
    bool world=true,alive=true,inMap=true,attackable=true,ranked=false,rule=false;
    bool noThreat=false,supportOnly=false,hasThreatAura=false;
    float tank=0,criticalThreat=1,m_threatModifier[7]={1,1,1,1,1,1,1};
    ThreatManager manager;
    std::vector<Aura*> flatAuras,pctAuras;
    std::vector<Aura*> const& GetAurasByType(uint32 type)const{
        return type==SPELL_AURA_ADD_FLAT_MODIFIER?flatAuras:pctAuras;
    }
    bool IsInWorld()const{return world;}bool IsAlive()const{return alive;}
    bool IsInMap(Player*)const{return inMap;}uint32 GetTypeId()const{return type;}
    uint32 GetMapId()const{return map;}uint32 GetEntry()const{return entry;}
    uint32 GetHealth()const{return health;}ThreatManager& getThreatManager(){return manager;}
    bool GetNoThreatState()const{return noThreat;}bool IsSupportThreatOnly()const{return supportOnly;}
    bool HasAuraType(uint32)const{return hasThreatAura;}
    float GetTotalAuraMultiplierByMiscMask(uint32,SpellSchoolMask)const{return criticalThreat;}
    Player* GetSpellModOwner();float ApplyTotalThreatModifier(float,SpellSchoolMask);
};
struct PlayerSpell{unsigned state=0;bool disabled=false;};
using PlayerSpellMap=std::unordered_map<uint32,PlayerSpell>;
using SpellModifierPair=std::pair<uint32,uint32>;
struct SpellModifier {
    SpellModOp op=SPELLMOD_THREAT;SpellModType type=SPELLMOD_PCT;
    int value=0,charges=2;bool isFinite=true;uint32 spellId=1,modId=1,appliesTo=0;
};
struct Aura{SpellModifier* mod=nullptr;SpellModifier* GetSpellModifier(){return mod;}};
struct Player:Unit {
    bool tankRole=false,healRole=false;PlayerSpellMap learned;
    std::vector<SpellModifier*> m_spellMods[3];
    std::set<SpellModifierPair>* m_consumedMods=nullptr;int removedCharges=0;
    Player(){type=TYPEID_PLAYER;}
    bool CanAttack(Unit* target)const{return target->attackable;}
    PlayerSpellMap const& GetSpellMap()const{return learned;}
    unsigned GetSpellClass()const{return 1;}
    bool IsAffectedBySpellmod(SpellEntry const* spell,SpellModifier* mod,std::set<SpellModifierPair>*){
        return !mod->appliesTo||mod->appliesTo==spell->Id;
    }
    void RemoveAuraCharge(uint32){++removedCharges;}
    template<class T>void ApplySpellMod(uint32,SpellModOp,T&,bool finalUse=true);
};
Player* Unit::GetSpellModOwner(){return type==TYPEID_PLAYER?static_cast<Player*>(this):nullptr;}
struct PlayerbotAI {
    static bool IsTank(Player* bot){return bot->tankRole;}
    static bool IsHeal(Player* bot){return bot->healRole;}
};
namespace creaturecombat {
struct ThreatRule{bool enabled=false;bool Enabled()const{return enabled;}};
bool ruleEnabled=false;
ThreatRule GetThreatRule(uint32,uint32){return {ruleEnabled};}
}
namespace ai {
namespace dpsfsm::policy {constexpr uint32 kSeedLearnedSpell=27243,kSeedExplosionSpell=27285;}
struct ThreatValue {static float GetTankThreat(PlayerbotAI*,Unit* target,uint32){return target->tank;}};
struct AttackAction {
    static bool UsesRankedTankCeiling(Unit* target,Player*){return target->ranked;}
    static bool CanFinishWithinTankThreat(PlayerbotAI*,Player*,Unit*);
    static float DamageThreat(Player*,Unit*,SpellEntry const*,float,bool critical=false);
};
}
struct ThreatCalcHelper {static float CalcThreat(Unit*,Unit*,float,bool,SpellSchoolMask,SpellEntry const*,bool);};
// ACTUAL_SPELL_MOD
// ACTUAL_TOTAL_MODIFIER
// ACTUAL_THREAT_CALC
using namespace ai;
// ACTUAL_DAMAGE_THREAT
// ACTUAL_TAIL_WINDOW

int main(){
    int checks=0,failed=0;
    auto check=[&](bool result,char const* name){++checks;if(!result){++failed;std::cout<<"FAIL "<<name<<"\n";}};
    Player bot;Unit target;PlayerbotAI ai;
    target.tank=1100;target.manager.mine=1000;
    auto allowed=[&]{return AttackAction::CanFinishWithinTankThreat(&ai,&bot,&target);};
    auto learn=[&](uint32 id,uint32 effect=SPELL_EFFECT_SCHOOL_DAMAGE){
        SpellEntry spell;spell.Id=id;spell.Effect[0]=effect;spells[id]=spell;bot.learned[id]={};
    };
    check(allowed(),"equal remaining HP damage budget releases");
    target.tank=1099;check(!allowed(),"below HP budget holds");
    target.tank=1101;check(allowed(),"above HP budget releases");
    target.tank=0;target.manager.mine=0;check(!allowed(),"zero tank threat preserves opening");
    target.tank=100;target.manager.mine=100;check(!allowed(),"no positive threat room holds");
    target.tank=1100;target.manager.mine=1000;
    creaturecombat::ruleEnabled=true;check(!allowed(),"explicit threat mechanism retained");
    creaturecombat::ruleEnabled=false;target.ranked=true;check(!allowed(),"Nth tank ceiling retained");
    target.ranked=false;target.health=0;check(!allowed(),"zero health rejected");target.health=100;
    target.tank=INFINITY;check(!allowed(),"infinite tank rejected");target.tank=1100;
    target.manager.mine=NAN;check(!allowed(),"NaN self rejected");target.manager.mine=1000;
    check(!AttackAction::CanFinishWithinTankThreat(nullptr,&bot,&target),"missing AI rejected");
    target.inMap=false;check(!allowed(),"other map rejected");target.inMap=true;
    bot.tankRole=true;check(!allowed(),"tank role excluded");bot.tankRole=false;
    bot.healRole=true;check(!allowed(),"healer role excluded");bot.healRole=false;

    bot.hasThreatAura=true;for(float& rate:bot.m_threatModifier)rate=0.7f;
    target.tank=1070;check(allowed(),"active Salvation applies to white damage budget");
    target.tank=1069;check(!allowed(),"Salvation budget boundary");
    learn(100);sSpellMgr.entries[100].multiplier=2;
    target.tank=1140;check(allowed(),"actual spell threat multiplier plus Salvation");
    target.tank=1139;check(!allowed(),"high threat spell dominates white damage");
    SpellModifier modifier;modifier.isFinite=false;modifier.value=-20;modifier.appliesTo=100;bot.m_spellMods[SPELLMOD_THREAT].push_back(&modifier);
    target.tank=1113;check(allowed(),"actual spell mod reduces damage threat");
    target.tank=1111;check(!allowed(),"spell mod budget remains bounded");
    check(modifier.charges==2&&bot.removedCharges==0,"prediction never consumes finite modifiers");
    modifier.isFinite=true;Aura finiteAura;finiteAura.mod=&modifier;bot.pctAuras.push_back(&finiteAura);
    target.tank=2000;check(!allowed(),"finite threat modifier cannot prove whole-HP bound");
    check(AttackAction::DamageThreat(&bot,&target,&spells[100],100,false)>0,
        "single-damage prediction supports finite modifiers");
    check(modifier.charges==2&&bot.removedCharges==0,"single-damage prediction preserves finite charges");
    bot.pctAuras.clear();modifier.isFinite=false;
    modifier.type=SPELLMOD_FLAT;modifier.value=10;target.tank=2000;
    check(!allowed(),"positive flat spell mod rejects unsupported bound");
    modifier.value=-10;check(allowed(),"negative flat mod safely ignored in upper bound");
    bot.m_spellMods[SPELLMOD_THREAT].clear();
    sSpellMgr.entries[100].threat=1;check(!allowed(),"additional spell threat rejects bound");
    sSpellMgr.entries[100].threat=0;sSpellMgr.entries[100].ap_bonus=0.1f;
    check(!allowed(),"AP bonus threat rejects bound");sSpellMgr.entries[100].ap_bonus=0;
    spells[100].Effect[1]=SPELL_EFFECT_THREAT;check(!allowed(),"additional threat effect rejects bound");
    spells[100].Effect[1]=0;
    bot.criticalThreat=2;target.tank=1280;check(allowed(),"core critical threat modifier included");
    target.tank=1279;check(!allowed(),"critical threat upper bound enforced");bot.criticalThreat=1;
    spells[100].Effect[0]=0;spells[100].EffectTriggerSpell[0]=101;learn(101);
    bot.learned.erase(101);sSpellMgr.entries[101].multiplier=3;
    target.tank=1210;check(allowed(),"trigger child damage included");
    target.tank=1209;check(!allowed(),"trigger child can dominate learned parent");
    spells[101].EffectTriggerSpell[0]=100;target.tank=1300;check(allowed(),"trigger cycles terminate");
    bot.learned.clear();learn(27243);learn(27285);bot.learned.erase(27285);
    sSpellMgr.entries[27285].multiplier=4;target.tank=1280;
    check(allowed(),"scripted Seed explosion included");target.tank=1279;
    check(!allowed(),"Seed explosion is not guessed from learned aura");
    bot.learned[27243].disabled=true;target.tank=1070;
    check(allowed(),"disabled spell excluded");
    bot.learned[27243].disabled=false;bot.learned[27243].state=PLAYERSPELL_REMOVED;
    check(allowed(),"removed spell excluded");
    bot.learned.clear();learn(300);sSpellMgr.entries[300].multiplier=0;
    target.tank=1070;check(allowed(),"zero spell multiplier retained");
    sSpellMgr.entries[300].multiplier=NAN;check(!allowed(),"invalid spell multiplier holds");
    bot.learned.clear();bot.learned[999]={};target.tank=1001;
    check(!allowed(),"cheap white-hit rejection precedes unknown spellbook");
    target.tank=2000;check(!allowed(),"missing spell data cannot prove bound");
    std::cout<<"checks="<<checks<<" failures="<<failed<<"\n";return failed?1:0;
}
