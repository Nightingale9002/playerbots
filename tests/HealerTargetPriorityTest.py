#!/usr/bin/env python3
"""Compile extracted production healer selectors against explicit native stubs.

Run with Python 3.8+ and native Linux g++ from any working directory. The default
source is resolved relative to this module. By default all generated C++, binary,
logs and reports live in an automatically removed TemporaryDirectory; pass
--output-dir to retain them. --source accepts an alternate/frozen DpsFsm.cpp.
Its sibling EmergencyFsmPolicy.h is used when present, otherwise this module's
policy header is used. Both input paths, byte hashes and extracted function hashes
are recorded in results.json.

These are production-function boundary tests, not a server or gameplay simulation.
Native target collection, spell-recipient coverage, readiness, cast execution and
unrelated mitigation actions are controlled seams. Current-health triage, rescue
policy, full Disc lead and full survival-instant control flow are extracted.
Full TickHealFsm and Vex target-collection routing are checked statically only.
"""
from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

MODULE = Path(__file__).resolve().parents[1]
DEFAULT_SOURCE = MODULE / 'playerbot/strategy/DpsFsm.cpp'
DEFAULT_POLICY = DEFAULT_SOURCE.with_name('EmergencyFsmPolicy.h')

def balanced(text: str, start: int) -> int:
    depth, quote, comment, escape = 0, None, None, False
    i = start
    while i < len(text):
        c, two = text[i], text[i:i+2]
        if comment == '//':
            if c == '\n': comment = None
        elif comment == '/*':
            if two == '*/': comment = None; i += 1
        elif quote:
            if escape: escape = False
            elif c == '\\': escape = True
            elif c == quote: quote = None
        elif two in ('//', '/*'): comment = two; i += 1
        elif c in ('"', "'"): quote = c
        elif c == '{': depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0: return i + 1
        i += 1
    raise ValueError('Unbalanced production definition')

def extract(text: str, name: str, struct=False) -> tuple[str, dict]:
    pattern = rf'(?m)^    struct {name}\b' if struct else rf'(?m)^    (?:(?:static|inline) )?[^\n]*\b{name}\s*\('
    for found in re.finditer(pattern, text):
        opening = text.find('{', found.start())
        semi = text.find(';', found.start())
        if semi != -1 and semi < opening: continue
        end = balanced(text, opening) + (1 if struct else 0)
        content = text[found.start():end]
        return content, dict(symbol=name, line_start=text[:found.start()].count('\n')+1,
            line_end=text[:end].count('\n')+1, sha256=hashlib.sha256(content.encode()).hexdigest())
    raise ValueError(f'Production definition not found: {name}')

PREAMBLE = r'''
#include "playerbot/HealingStrategy.h"
namespace healing=ai::healing;
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <vector>
using uint32 = uint32_t;
using uint8 = uint8_t;
enum CurrentSpellTypes { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL };
enum State { Emergency, Survival, Tank, Raid };
struct Spec { enum { Protection=1 }; };
namespace ai { namespace dpsfsm { enum class TickResult { Decline, Acted }; } }
enum { POWER_MANA, SPELL_AURA_PERIODIC_HEAL, DOT,
    CLASS_WARRIOR, CLASS_DRUID, CLASS_MAGE, CLASS_HUNTER, CLASS_PALADIN, CLASS_PRIEST, CLASS_SHAMAN };
struct SpellEntry { uint32 Id = 0, castMs = 0; bool ready = true; bool channel = false; };
bool IsChanneledSpell(SpellEntry const* e){return e->channel;}
struct Modifier { uint32 periodictime = 1000; int m_amount = 0; };
struct Aura;
struct Unit {
    uint32 id=0, hp=10000, maxHp=10000; bool player=true;
    bool alive=true,combat=true,sameMap=true;float distance=3;
    bool IsAlive(){return alive;}bool IsInMap(Unit*){return sameMap;}
    std::vector<Aura*> auras;
    Unit(uint32 id=0, uint32 hp=10000, bool player=true):id(id),hp(hp),player(player){}
    uint32 GetGUIDLow() const { return id; }
    uint32 GetHealth() const { return hp; }
    uint32 GetMaxHealth() const { return maxHp; }
    bool IsPlayer() const { return player; }
    std::vector<Aura*> const& GetAurasByType(int) const { return auras; }
    uint32 SpellHealingBonusTaken(Unit*, SpellEntry const*, int, uint32 n, int, int) { return n; }
};
using Creature=Unit;
struct Aura {
    Unit* caster=nullptr; Modifier mod; int duration=-1; SpellEntry info;
    Unit* GetCaster(){return caster;} Modifier const* GetModifier(){return &mod;}
    int GetAuraDuration(){return duration;} SpellEntry const* GetSpellProto(){return &info;}
    int GetEffIndex(){return 0;} int GetStackAmount(){return 1;}
};
struct Targets { Unit* target=nullptr; Unit* getUnitTarget(){return target;} };
struct Player;
struct Spell {
    SpellEntry const* m_spellInfo=nullptr; Targets m_targets; uint32 remain=1000;
    bool interruptible=true; std::vector<Unit*> covered;
    Spell() = default;
    Spell(Player*, SpellEntry const* e, bool):m_spellInfo(e){}
    bool CanBeInterrupted(){return interruptible;} uint32 GetCastedTime(){return remain;}
};
struct PlayerbotAI;
struct Player:Unit {
    bool healer=true, tank=false, combat=true; int cls=CLASS_PRIEST;
    uint32 mana=10000, maxMana=10000; Spell* slots[2]={nullptr,nullptr}; int interrupts=0;
    Player():Unit(100){}
    Spell* GetCurrentSpell(CurrentSpellTypes s){return slots[s];}
    void InterruptSpell(CurrentSpellTypes s, bool=true){++interrupts; slots[s]=nullptr;}
    const char* GetName(){return "test-healer";}
    float GetPositionX(){return 0;} float GetPositionY(){return 0;}
    bool IsInCombat(){return combat;} Unit* GetVictim(){return nullptr;}
    float GetHealthPercent(){return 100.0f*hp/maxHp;}
    uint32 GetMaxPower(int){return maxMana;} uint32 GetPower(int){return mana;}
    bool IsInWorld(){return true;}void* GetMap(){return this;}
    bool IsWithinDistInMap(Unit* u,float radius){return u&&u->sameMap&&u->distance<=radius;}
    bool IsNonMeleeSpellCasted(bool,bool,bool){return slots[0]||slots[1];}
    int getClass(){return cls;}
    PlayerbotAI* GetPlayerbotAI(){return nullptr;} uint32 GetInstanceId(){return 1;}
};
struct PlayerbotAI {
    bool issued=false,swiftness=false;
    static bool IsHeal(Player* p){return p->healer;} static bool IsTank(Player* p){return p->tank;}
    bool SkillIssuedThisTick(){return issued;} bool HasAura(char const*,Player*){return swiftness;}
};
struct BotMem {
    std::map<std::string,double> params;
    struct Pending { bool active=true, opening=true; } healPending;
    uint32 healPreemptNoteAt=0, lastCastId=0, spec=0, nalorakkBop=0; bool insideFsm=false;
    double tankDmgRate=0; State state=Emergency; uint32 castMs=2500;
};
struct Snapshot { healing::Strategy healing; Player* bot=nullptr; Unit* target=nullptr; bool casting=false; float selfHp=100,power=100; };
struct HealCfg {
    char const *shield="shield", *flashHeal=nullptr, *instantHeal=nullptr, *finisher=nullptr,
        *bigCdHeal=nullptr, *filler=nullptr, *hotFill=nullptr, *bigHeal="big",
        *emergencyA=nullptr, *emergencyB=nullptr, *linkHeal=nullptr, *groupHeal=nullptr, *pom=nullptr;
    bool disc=true;
};
double TP(BotMem* m,char const* key,double fallback){auto it=m->params.find(key);return it==m->params.end()?fallback:it->second;}
struct HealDuty {int role=0; Player* tank=nullptr;};
Player* gDutyTank=nullptr;
HealDuty HealDutyFor(Player*, BotMem* m,healing::Strategy const& strategy){return strategy.raidHealing?HealDuty{2,nullptr}:HealDuty{int(TP(m,"heal_role",0.0)+0.5),gDutyTank};}
bool gNoThreshold=false, gPause=false, gHazardSafe=true, gCastSuccess=true;
bool gPartyCombat=false;
bool PartyInCombat(Player* bot,bool){return bot->IsInCombat()||gPartyCombat;}
bool HealWithoutHealthThreshold(PlayerbotAI*,Player*){return gNoThreshold;}
uint32 CastMsWithMod(PlayerbotAI*,BotMem* m,Snapshot&,char const*,uint32){return m->castMs;}
namespace healingpause { bool Active(PlayerbotAI*){return gPause;} }
namespace partypos { bool SafeFromHazards(Player*,float,float){return gHazardSafe;} }
namespace WorldTimer { uint32 getMSTime(){return 10000;} uint32 getMSTimeDiff(uint32 a,uint32 b){return b-a;} }
uint32 HealSafeNow(){return 10000;}
struct Log { template<class...T> void outError(char const*,T... ){} } sLog;
std::map<uint32,SpellEntry> gSpells={{1,{1,0,true}},{2,{2,2500,true}},{3,{3,1500,true}}};
struct Facade { SpellEntry const* LookupSpellInfo(uint32 id){auto it=gSpells.find(id);return it==gSpells.end()?nullptr:&it->second;} } sServerFacade;
uint32 SpellId(PlayerbotAI*,Player*,BotMem*,char const* n,bool){return std::string(n)=="shield"?1:std::string(n)=="big"?2:std::string(n)=="flash"?3:std::string(n)=="consecration"?4:0;}
bool EmergencySpellReady(PlayerbotAI*,Player*,uint32 id,Unit*,bool instantOnly){auto e=sServerFacade.LookupSpellInfo(id);return e&&e->ready&&(!instantOnly||e->castMs==0);}
uint32 GetSpellCastTime(SpellEntry const* e,Player*,Spell*){return e->castMs;}
// Coverage is an explicit test seam: supply the actual intended native recipients.
// This harness does not claim to validate group/chain recipient enumeration.
bool HealCastCovers(Player*,Spell* s,Unit* u){return std::find(s->covered.begin(),s->covered.end(),u)!=s->covered.end();}
'''

AFTER_TYPES = r'''
std::vector<HealTgt> gPatients;
Unit* gLastPatient=nullptr; std::string gLastSpell; uint32 gCasts=0;
bool HealCastNamed(PlayerbotAI*,BotMem*,Snapshot&,char const* name,HealTgt const& h,State){gLastPatient=h.u;gLastSpell=name;++gCasts;return gCastSuccess;}
// This single-target priority fixture disables the group-recipient seam;
// PriestGroupHealTest executes the real group selectors and native DBC coverage.
bool HealPriestGroup(PlayerbotAI*,BotMem*,Snapshot&,HealCfg const*,std::vector<HealTgt> const&){return false;}
bool DiscShieldBlocked(Unit*){return false;}
int TargetAuraRemain(PlayerbotAI*,Player*,BotMem*,char const*,Unit*){return 0;}
bool CastChecked(PlayerbotAI*,BotMem*,Snapshot&,char const* n,Unit* u){gLastPatient=u;gLastSpell=n;++gCasts;return gCastSuccess;}
void DiscNote(Player*,BotMem*,char const*,HealTgt const*,char const*){}
void TankSampleTaken(BotMem*,Player*,uint32){}
bool TankIsBearForm(Player*){return false;}
namespace vexallus { bool OverloadBoss(Player*){return false;} }
namespace nightbane { Creature* CollectorRecoveryBoss(Player*){return nullptr;} }
// Other encounter protection uses an explicit inactive-world fixture here.
namespace nalorakk { template<class... Args> bool TryProtection(Args&&...){return false;} }
namespace janalai {
Player* HatchlingProtectionTarget(Player*){return nullptr;}
bool CollectingHatchlings(Player*){return false;}
bool CollectorBossTarget(Player*,Unit*){return false;}
std::vector<Creature*> Hatchlings(Player*){return {};}
}
// Entry collection is exercised by JanalaiAoeProtectionTest; inactive here.
bool JanalaiAoeReady(Player*){return true;}
bool PalBeginBossRecovery(PlayerbotAI*,BotMem*,Snapshot&,Unit*){return false;}
bool gConsecration=false, gEmergency=false;uint32 gEmergencyCalls=0;
std::vector<Unit*> gNearby;bool gConsecGcd=false,gConsecReady=true;
int CountHostilesNear(PlayerbotAI*,Player*,float radius,void*,bool){
    return std::count_if(gNearby.begin(),gNearby.end(),[=](Unit* u){
        return u&&u->alive&&u->combat&&u->sameMap&&u->distance<=radius;});
}
uint32 SpellIdAtRank(PlayerbotAI*,BotMem*,char const*,uint32,bool){return 4;}
bool CastSelfCenteredId(PlayerbotAI* ai,BotMem*,Snapshot& s,uint32,char const*){
    if(!gConsecration||gConsecGcd||!gConsecReady||ai->issued||s.bot->mana<100)return false;
    ai->issued=true;s.bot->mana-=100;gLastSpell="consecration";++gCasts;return true;
}
bool TickEmergencySkills(PlayerbotAI*,BotMem*,Player*,bool){++gEmergencyCalls;return gEmergency;}
HealCfg gCfg;
HealCfg const* RescueHealCfgFor(Player*,uint32){return &gCfg;}
void HealCollectTargets(PlayerbotAI*,BotMem*,Snapshot&,std::vector<HealTgt>& out,bool){out=gPatients;}
bool HealEmergencyCooldown(PlayerbotAI*,BotMem*,Snapshot&,HealCfg const*,HealTgt const&,bool){return false;}
bool EmergencyCast(PlayerbotAI*,BotMem* m,Snapshot& s,char const* name,Unit* target,bool){
    for(auto slot:{CURRENT_GENERIC_SPELL,CURRENT_CHANNELED_SPELL})if(s.bot->slots[slot])s.bot->InterruptSpell(slot);
    gLastPatient=target;gLastSpell=name;++gCasts;m->lastCastId=1;return true;
}
bool ShTickEncounterPoison(PlayerbotAI*,BotMem*,Snapshot&,uint32){return false;}
bool ShTickGroundingProtection(PlayerbotAI*,BotMem*,Snapshot&,uint32){return false;}
'''

TESTS = r'''
int failures=0,checks=0;
void check(std::string const& name,bool actual,bool expected=true){
    ++checks;bool pass=actual==expected;if(!pass)++failures;
    std::cout<<"{\"name\":\""<<name<<"\",\"passed\":"<<(pass?"true":"false")<<",\"actual\":"<<(actual?"true":"false")<<",\"expected\":"<<(expected?"true":"false")<<"}\n";
}
HealTgt ht(Unit& u,bool tank=false,float historicalRate=0){(void)historicalRate;HealTgt h{&u,100.0f*u.hp/u.maxHp,u.hp,u.maxHp,tank};
    h.emergencyHp=u.IsPlayer()?50.0f:35.0f;h.rescuePriority=u.IsPlayer()&&h.hpPct<50;
    h.priorityTank=tank&&h.hpPct<85;return h;}
struct Context {
    Player bot;PlayerbotAI ai;BotMem m;Snapshot s;SpellEntry entry{42,2500,true};Spell cast;
    Context(){s.bot=&bot;s.casting=true;cast.m_spellInfo=&entry;bot.slots[0]=&cast;gLastPatient=nullptr;gLastSpell.clear();gCasts=0;gCastSuccess=true;gNoThreshold=false;gPause=false;gHazardSafe=true;gSpells[1].ready=true;gSpells[2].ready=true;gSpells[3].ready=true;gCfg=HealCfg{};gDutyTank=nullptr;gConsecration=gEmergency=false;gEmergencyCalls=0;gNearby.clear();gConsecGcd=false;gConsecReady=true;}
    void cover(Unit& u,uint32 remain=1500){cast.covered={&u};cast.m_targets.target=&u;cast.remain=remain;}
};
int main(){
    for(uint32 remain:{250u,251u,1500u}) {
        Context c;Unit raid(1,100),tank(2,4900);c.cover(raid,remain);
        std::vector<HealTgt> p={ht(raid),ht(tank,true)};
        check("tank_emergency_preempts_lower_hp_raid_"+std::to_string(remain),
            HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[1],p),remain>250);
        check("cast_rescue_uses_tank_emergency_tier_"+std::to_string(remain),
            HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p),remain>250);
    }
    for(int kind:{0,1}) {
        Context c;Unit tank(1,8000),other(2,100,kind==0);c.ai.swiftness=true;
        std::vector<HealTgt> p={ht(other),ht(tank,true)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("active_swiftness_reserved_for_tank_"+std::to_string(kind),p.size()==1&&p[0].u==&tank);
        p={ht(other)};HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("active_swiftness_no_other_patient_fallback_"+std::to_string(kind),p.empty());
    }
    {
        Context c;c.m.params["heal_role"]=1;Unit tank(1,9000),dps(2,1);
        std::vector<HealTgt> p={ht(tank,true),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("primary_without_explicit_patient_still_only_heals_tanks",p.size()==1&&p[0].u==&tank);
        p={ht(dps)};HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("primary_without_live_tank_has_no_raid_fallback",p.empty());
    }
    {
        Context c;Unit tank(1,8000),raid(2,4900);auto t=ht(tank,true),r=ht(raid);
        std::vector<HealTgt> patients={t,r};float pct;
        check("raid_rescue_precedes_tank_topup",HealLowestCurrent(patients,pct)->u==&raid);
        check("disc_raid_rescue_precedes_tank_topup",DiscMostLethal(patients,55)->u==&raid);
        c.cover(tank);check("interrupts_topup_for_player_rescue",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,patients));
    }
    for(int slot:{0,1}) for(int combat:{0,1,2}) {
        Context c;Unit tank(1,2500);c.bot.combat=combat==1;gPartyCombat=combat==2;
        HealTgt patient=ht(tank,true);
        (slot?gCfg.emergencyB:gCfg.emergencyA)="pain suppression";
        auto result=DirectEmergencyProtectionCandidate(&c.ai,&c.m,c.s,&gCfg,&patient,0);
        check("direct_emergency_combat_gate_"+std::to_string(slot)+"_"+std::to_string(combat),
            combat?(result==ai::dpsfsm::TickResult::Acted&&gLastPatient==&tank&&gLastSpell=="pain suppression")
                  :(result==ai::dpsfsm::TickResult::Decline&&gCasts==0));
        gPartyCombat=false;
    }
    for(uint32 hp:{2500u,5000u}) for(int combat:{0,1,2}) {
        Context c;Unit tank(1,hp);c.bot.combat=combat==1;gPartyCombat=combat==2;
        std::vector<HealTgt> p={ht(tank,true)};gCfg.emergencyA="pain suppression";
        auto result=TickHealDiscLead(&c.ai,&c.m,c.s,&gCfg,p,10000);
        check("disc_ps_combat_gate_"+std::to_string(hp)+"_"+std::to_string(combat),
            result==ai::dpsfsm::TickResult::Acted&&gLastPatient==&tank
            &&gLastSpell==(combat?"pain suppression":"shield"));
        gPartyCombat=false;
    }
    for(uint32 tankHp:{4999u,5000u,7999u,8000u,8001u}) {
        for(uint32 raidHp:{4999u,5000u,9000u}) {
            Context c;Unit tank(1,tankHp),dps(2,raidHp);
            std::vector<HealTgt> p={ht(dps),ht(tank,true)};
            HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);float pct;
            bool expectTank=tankHp<5000||(raidHp>=5000&&tankHp<8000);
            if(tankHp>=8000&&raidHp==9000)expectTank=true;
            auto h=HealLowestCurrent(p,pct);
            auto d=DiscMostLethal(p,95);
            std::string tag=std::to_string(tankHp)+"_"+std::to_string(raidHp);
            check("triage_current_health_"+tag,h&&h->u==(expectTank?&tank:&dps));
            check("triage_disc_same_order_"+tag,d&&d->u==(expectTank?&tank:&dps));
        }
    }
    {
        Context c;Unit tank(1,8000),dps(2,1000);c.bot.hp=500;
        std::vector<HealTgt> p={ht(tank,true),ht(dps),ht(c.bot)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);float pct;auto h=HealLowestCurrent(p,pct);
        check("player_rescues_before_tank_regular",p.size()==2&&h&&h->u==&c.bot);
        check("same_rescue_tier_keeps_both_players",DiscHurtCount(p,85)==2);
    }
    for(int role:{0,2}) {
        Context c;c.m.params["heal_role"]=role;
        Unit tank(1,4900),dps(2,500);std::vector<HealTgt> p={ht(dps),ht(tank,true)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("raid_healer_obeys_tank_emergency_"+std::to_string(role),p.size()==1&&p[0].u==&tank);
    }
    {
        Context c;c.m.params["heal_role"]=1;Unit tank(1,10000),other(2,100),dps(3,50);
        gDutyTank=static_cast<Player*>(&c.bot);
        std::vector<HealTgt> p={ht(tank,true),ht(other,true),ht(dps),ht(c.bot,true)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("primary_stays_on_assigned_tank",p.size()==1&&p[0].u==&c.bot);
    }
    {
        Context c;c.bot.healer=false;Unit tank(1,1000),dps(2,500);
        std::vector<HealTgt> p={ht(tank,true),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("nonhealer_unchanged",p.size()==2);
    }
    {
        Context c;Unit tank(1,10000),dps(2,500);Aura hot;hot.caster=&c.bot;hot.mod.m_amount=1000;tank.auras={&hot};
        std::vector<HealTgt> p={ht(tank,true,800),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("full_tank_hot_does_not_hide_raid_rescue",p.size()==1&&p[0].u==&dps);
    }
    for(uint32 hp:{7999u,8000u,8001u}) {
        Context c;Unit tank(1,hp),dps(2,9000);std::vector<HealTgt> p={ht(tank,true),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("tank_regular_threshold_"+std::to_string(hp),p[0].priorityTank,hp<8000);
    }
    {
        Context c;Unit tank1(1,5000),tank2(2,6000),dps(3,9000);
        std::vector<HealTgt> p={ht(tank1,true),ht(dps),ht(tank2,true)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);float pct;
        check("regular_tanks_keep_lowest_health_order",p.size()==2&&HealLowestCurrent(p,pct)->u==&tank1&&DiscMostLethal(p,85)->u==&tank1);
    }
    {
        Context c;Unit tank(1,8000),dps(2,6000);std::vector<HealTgt> p={ht(tank,true),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);tank.hp=9000;p={ht(tank,true),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);float pct;
        check("healthy_tank_returns_to_regular_player_care",HealLowestCurrent(p,pct)->u==&dps);
    }
    {
        Context c;Unit tank(1,9000),dps(2,6000);gNoThreshold=true;
        std::vector<HealTgt> p={ht(tank,true),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);float pct;
        check("encounter_full_health_tank_goal_retained",p.size()==1&&HealLowestCurrent(p,pct)->u==&tank);
    }
    {
        Context c;Unit old(1,8000),tank(2,1000),dps(3,500);c.cover(old,3000);
        std::vector<HealTgt> p={ht(old,false,1000),ht(dps,false,1000),ht(tank,true,1000)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("rescue_other_priority_tank_over_faster_dying_dps",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p)&&gLastPatient==&tank);
    }
    {
        Context c;Unit tank(1,8000),pet(2,500,false);c.cover(tank);std::vector<HealTgt> p={ht(tank,true,1000),ht(pet,false,0)};
        check("tank_heal_pet_rate0_may_not_preempt",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[1],p),false);
        check("rescue_other_pet_rate0_retains_tank",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p),false);
        check("rescue_other_pet_did_not_interrupt",c.bot.interrupts==0&&c.m.healPending.active);
    }
    {
        Context c;Unit tank(1,8000),dps(2,500);c.cover(tank);std::vector<HealTgt> p={ht(tank,true,1000),ht(dps,false,1000)};
        check("regular_tank_heal_yields_to_dying_dps",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[1],p));
        check("rescue_other_dying_dps_precedes_regular_tank",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p));
    }
    for(uint32 hp:{4999u,5000u,5001u}){
        Context c;Unit tank(1,hp);c.cover(tank,1500);std::vector<HealTgt> p={ht(tank,true)};
        check("same_target_current_hp_"+std::to_string(hp),HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[0],p),hp<5000);
    }
    {
        Context c;Unit tank(1,1000);c.cover(tank,1500);c.entry.channel=true;std::vector<HealTgt> p={ht(tank,true)};
        check("same_patient_live_channel_is_preserved",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[0],p),false);
    }
    for(uint32 remain:{0u,249u,250u,251u}){
        Context c;Unit tank(1,1000);c.cover(tank,remain);std::vector<HealTgt> p={ht(tank,true,5000)};
        check("same_target_remaining_"+std::to_string(remain),HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[0],p),remain>250);
    }
    {
        Context c;Unit tank(1,1000);c.cover(tank,1500);c.cast.interruptible=false;std::vector<HealTgt> p={ht(tank,true,1000)};
        check("same_target_noninterruptible_retained",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[0],p),false);
    }
    {
        Context c;Unit dps(2,1000);std::vector<HealTgt> p={ht(dps,false,1000)};
        check("offensive_cast_allows_emergency",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[0],p));
        c.bot.slots[0]=nullptr;check("no_cast_allows_emergency",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[0],p));
    }
    {
        Context c;Unit old(1,8000),next(2,500);c.cover(old);std::vector<HealTgt> p={ht(old,false,1000),ht(next,false,1000)};
        check("non_tank_cast_more_endangered_patient_preempts",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[1],p));
        check("rescue_other_uses_ready_replacement",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p));
        check("rescue_other_interrupt_and_pending_reset",c.bot.interrupts==1&&!c.s.casting&&!c.m.healPending.active&&!c.m.healPending.opening&&gLastPatient==&next&&gLastSpell=="shield");
    }
    {
        Context c;Unit old(1,500),next(2,1000);c.cover(old);std::vector<HealTgt> p={ht(old,false,1000),ht(next,false,1000)};
        check("more_endangered_original_patient_retained",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[1],p),false);
        check("rescue_other_more_endangered_original_retained",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p),false);
    }
    {
        Context c;Unit old(1,8000),next(2,500);c.cover(old);std::vector<HealTgt> p={ht(old,false,1000),ht(next,false,1000)};gSpells[1].ready=false;
        check("rescue_other_unavailable_instant_no_cancel",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p),false);
        check("unavailable_replacement_keeps_current",c.bot.interrupts==0&&c.m.healPending.active);
    }
    {
        Context c;Unit old(1,8000),next(2,500);c.cover(old,250);std::vector<HealTgt> p={ht(old,false,1000),ht(next,false,1000)};
        check("rescue_other_250ms_keeps_current",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p),false);
    }
    {
        Context c;Unit old(1,8000),next(2,500);c.cover(old);std::vector<HealTgt> p={ht(old,false,1000),ht(next,false,1000)};gCastSuccess=false;
        check("rescue_cast_start_race_owns_cancelled_tick",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p));
        check("rescue_cast_start_race_pending_cleared",c.bot.interrupts==1&&!c.s.casting&&!c.m.healPending.active);
    }
    {
        Context c;Unit old(1,10000),next(2,500);c.cover(old);std::vector<HealTgt> p={ht(old,true,0),ht(next,false,1000)};
        check("full_stable_tank_cast_does_not_block_dying_dps",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,p[1],p));
    }
    {
        Context c;Unit old(1,8000),next(2,500);c.cover(old);std::vector<HealTgt> p={ht(old,false,1000),ht(next,false,1000)};gPause=true;
        check("rescue_obeys_healing_pause",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p),false);gPause=false;gHazardSafe=false;
        check("rescue_obeys_hazard_safety",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,p),false);
    }
    {
        Context c;Unit tank(1,8000),pet(2,500,false);c.cover(tank);gPatients={ht(tank,true,1000),ht(pet,false,0)};
        check("survival_integration_tank_cast_pet_no_interrupt",TickSurvivalInstants(&c.ai,&c.m,&c.bot),false);
        check("survival_integration_preserves_pending_and_fsm_scope",c.bot.interrupts==0&&c.m.healPending.active&&!c.m.insideFsm);
    }
    {
        Context c;Unit tank(1,1000),pet(2,500,false);c.cover(tank);gPatients={ht(tank,true,1000),ht(pet,false,0)};
        check("survival_integration_same_tank_rescue",TickSurvivalInstants(&c.ai,&c.m,&c.bot));
        check("survival_integration_rescued_tank_not_pet",gLastPatient==&tank&&c.bot.interrupts==1&&!c.m.insideFsm);
    }
    {
        Context c;Unit tank(1,9000),dps(2,500);c.cover(dps,1500);gPatients={ht(tank,true,0),ht(dps,false,1000)};
        check("survival_stable_tank90_allows_same_dps_rescue",TickSurvivalInstants(&c.ai,&c.m,&c.bot));
        check("survival_stable_tank90_targets_dps",gLastPatient==&dps);
    }
    {
        Context c;Unit old(1,8000),next(2,500);c.cover(old);gPatients={ht(old,false,1000),ht(next,false,1000)};c.bot.slots[0]=nullptr;c.bot.slots[1]=&c.cast;
        check("channel_slot_respects_same_preemption_policy",HealInstantMayPreempt(&c.ai,&c.m,&c.bot,gPatients[1],gPatients));
        check("rescue_other_interrupts_channel_slot",HealRescueOther(&c.ai,&c.m,c.s,&gCfg,gPatients)&&!c.bot.slots[1]&&c.bot.interrupts==1);
    }
    {
        Context c;c.bot.cls=CLASS_PALADIN;c.m.spec=Spec::Protection;
        c.bot.slots[0]=nullptr;c.bot.hp=1000;gConsecration=gEmergency=true;
        Unit first;gNearby={&first};
        check("prot_consecration_owns_before_emergency_protection",TickSurvivalInstants(&c.ai,&c.m,&c.bot)
            &&gLastSpell=="consecration"&&gCasts==1&&gEmergencyCalls==0);
        check("prot_consecration_restores_fsm_scope",!c.m.insideFsm);
    }
    {
        Context c;c.bot.cls=CLASS_PALADIN;c.m.spec=Spec::Protection;
        c.bot.slots[0]=nullptr;c.bot.hp=1000;
        check("unready_consecration_preserves_emergency_fallback",TickSurvivalInstants(&c.ai,&c.m,&c.bot)
            &&gLastSpell=="lay on hands");
    }
    {
        Context c;Unit far,first;far.distance=30;first.distance=8;
        c.s.target=&far;c.s.casting=false;gConsecration=true;gNearby={&first};
        check("first_nearby_enemy_casts_with_far_selected_target",PalConsecrate(&c.ai,&c.m,c.s)&&gCasts==1);
    }
    {
        Context c;Unit first;first.distance=8;c.s.casting=false;gConsecration=true;gNearby={&first};
        check("first_nearby_enemy_casts_without_selected_target",PalConsecrate(&c.ai,&c.m,c.s)&&gCasts==1);
    }
    for(int invalid=0;invalid<5;++invalid){
        Context c;Unit first;c.s.casting=false;gConsecration=true;gNearby={&first};
        if(invalid==0)first.distance=8.01f;
        if(invalid==1)first.combat=false;
        if(invalid==2)first.alive=false;
        if(invalid==3)first.sameMap=false;
        if(invalid==4)gNearby.clear();
        check("invalid_nearby_enemy_"+std::to_string(invalid),!PalConsecrate(&c.ai,&c.m,c.s)&&gCasts==0);
    }
    for(int gate=0;gate<5;++gate){
        Context c;Unit first;c.s.casting=false;gConsecration=true;gNearby={&first};
        if(gate==0)c.s.casting=true;
        if(gate==1)gConsecGcd=true;
        if(gate==2)gConsecReady=false;
        if(gate==3)c.ai.issued=true;
        if(gate==4)c.bot.mana=0;
        check("consecration_native_boundary_"+std::to_string(gate),!PalConsecrate(&c.ai,&c.m,c.s)&&gCasts==0);
    }
    for(uint32 hp:{8499u,8500u,8501u}) {
        Context c;c.m.params["heal_role"]=1;Unit tank(1,hp);
        std::vector<HealTgt> p={ht(tank,true)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);
        check("primary_tank_threshold_"+std::to_string(hp),p[0].priorityTank,hp<8500);
    }
    for(int phaseCase:{0,1,2,3}) {
        Context c;c.m.params["heal_role"]=1;
        c.s.healing.active=true;c.s.healing.raidHealing=true;c.s.healing.healthGoal=100;
        Unit tank(1,phaseCase==3?4900:9900),dps(2,phaseCase==2?4900:9000);
        std::vector<HealTgt> p={ht(tank,true),ht(dps)};
        HealPrioritizeTanks(&c.ai,&c.m,c.s,&gCfg,p);float pct;
        auto h=HealLowestCurrent(p,pct);
        check("air_primary_can_heal_whole_raid_"+std::to_string(phaseCase),h&&h->u==(phaseCase==3?&tank:&dps));
        check("air_has_no_regular_tank_priority_"+std::to_string(phaseCase),!p[0].priorityTank);
    }
    return failures?1:0;
}
'''


def run_fixture(source_path: Path, policy_path: Path, output_dir: Path) -> dict:
    source_bytes = source_path.read_bytes()
    policy_bytes = policy_path.read_bytes()
    source = source_bytes.decode('utf-8-sig')
    policy = policy_bytes.decode('utf-8-sig')
    metadata = []

    def get(name, text=source, struct=False):
        code, item = extract(text, name, struct)
        item['path'] = str(policy_path if text is policy else source_path)
        metadata.append(item)
        return code

    # Execute the exact generic protection branch in a thin wrapper. The rest
    # of TickHealFsm remains outside this production-function fixture.
    start = source.index('            if (role != 1', source.index('// Direct-heal specs get an immediate emergency action'))
    end = balanced(source, source.index('{', start))
    direct_protection = '''static ai::dpsfsm::TickResult DirectEmergencyProtectionCandidate(
        PlayerbotAI* ai,BotMem* m,Snapshot& s,HealCfg const* cfg,HealTgt const* lowest,int role) {
        using ai::dpsfsm::TickResult;
    ''' + source[start:end] + '\nreturn TickResult::Decline;\n}'
    definitions = [
        PREAMBLE, get('HealTgt', struct=True), get('HealTankTargetPct'), get('HealTriagePriority'), AFTER_TYPES, 'namespace policy {',
        get('RescueInput', policy, True), get('ShouldRescueOther', policy), '}',
        get('DiscHurtCount'), get('DiscMostLethal'), get('TickHealDiscLead'),
        get('HealPrioritizeTanks'), get('HealRescueOther'), get('HealInstantMayPreempt'),
        get('HealLowestCurrent'), get('PalConsecrationWorth'), get('PalConsecrate'),
        get('TickSurvivalInstants'), direct_protection, TESTS,
    ]
    fixture = output_dir / 'HealerTargetPriorityFixture.cpp'
    binary = output_dir / 'healer_target_priority_fixture'
    fixture.write_text('\n\n'.join(definitions), encoding='utf-8')
    compile_command = ['g++', '-std=c++17', '-I', str(MODULE), '-O0', '-Wall', '-Wextra', '-Werror',
                       str(fixture), '-o', str(binary)]
    build = subprocess.run(compile_command, text=True, encoding='utf-8',
                           errors='replace', capture_output=True, timeout=60)
    (output_dir / 'build.log').write_text(build.stdout + build.stderr, encoding='utf-8')
    report = {
        'created_at': dt.datetime.now(dt.timezone.utc).isoformat(),
        'source': str(source_path), 'policy_source': str(policy_path),
        'source_sha256': hashlib.sha256(source_bytes).hexdigest(),
        'policy_sha256': hashlib.sha256(policy_bytes).hexdigest(),
        'extracted': metadata, 'compile_command': compile_command,
        'build_exit': build.returncode, 'test_exit': None,
        'tests': [], 'static_checks': [], 'passed': 0, 'total': 64,
        'limitations': [
            'Native collection, spell coverage recipients, readiness and cast execution are controlled seams.',
            'Current-health triage and ShouldRescueOther policy are executed.',
            'Full TickHealDiscLead, TickSurvivalInstants, PalConsecrationWorth and PalConsecrate execute; hostile scanning and native cast admission are explicit doubles.',
            'The generic TickHealFsm protection conditional executes in a thin wrapper; the rest of TickHealFsm and HealCollectTargets routing are checked statically.',
            'This does not validate native channel tick timing, server builds, real spell hits or gameplay.',
        ],
        'review_notes': [
            'Player rescue starts below 50%; same-target preemption requires over 250ms remaining and retains channels.',
            'Tank rescue precedes player rescue, then regular tank care and regular other care.',
            'Primary tank healers retain only their assigned patient; raid healers follow the same triage order.',
            'Dispel collection and instant cast coverage retain the original complete patient set.',
            'Channel remaining duration is not the next healing tick; native channel preemption value needs gameplay evidence.',
        ],
    }
    if build.returncode:
        report['error'] = 'Fixture compilation failed; see build.log.'
        report['diagnostic'] = (build.stdout + build.stderr)[-6000:]
    else:
        result = subprocess.run([str(binary)], text=True, encoding='utf-8',
                                errors='replace', capture_output=True, timeout=20)
        (output_dir / 'tests.jsonl').write_text(result.stdout, encoding='utf-8')
        (output_dir / 'run.stderr.log').write_text(result.stderr, encoding='utf-8')
        tests = [json.loads(line) for line in result.stdout.splitlines() if line.strip()]
        collect, _ = extract(source, 'HealCollectTargets')
        tick, _ = extract(source, 'ExecuteHealing')
        entry, _ = extract(source, 'TickHealFsm')
        instant, _ = extract(source, 'TickSurvivalInstants')
        priority, _ = extract(source, 'HealPrioritizeTanks')
        static_checks = [
            dict(name='static_boss_dispatch_returns_before_generic_fallback', passed=
                 entry.index('healing::Dispatch(') < entry.index('return result;') < entry.index('return ExecuteHealing(ai, m, s, {});')),
            dict(name='static_encounter_goal_applies_to_all_players', passed=
                 'if (u->IsPlayer()) h.priorityHealGoal=std::max(h.priorityHealGoal,s.healing.healthGoal)' in collect),
            dict(name='static_vex_tank_excluded_before_collect_push', passed=
                 collect.index('if (h.tank && !vexallus::AllowsHealing(bot, u)) continue;') < collect.index('out.push_back(h);')),
            dict(name='static_main_priority_before_disc_and_triage', passed=
                 tick.index('HealPrioritizeTanks(') < tick.index('TickHealDiscLead(') < tick.index('bool const emergencyPending')),
            dict(name='static_main_priority_between_collection_and_cast_rescue', passed=
                 tick.index('HealCollectTargets(') < tick.index('HealPrioritizeTanks(') < tick.index('HealRescueOther(')),
            dict(name='static_survival_preserves_all_patients', passed=
                 instant.index('allPatients = patients') < instant.index('HealPrioritizeTanks(') < instant.index('HealInstantMayPreempt(')
                 and '*patient, allPatients' in instant),
            dict(name='static_dispel_retains_original_patients', passed=
                 tick.index('dispelPatients = list') < tick.index('HealPrioritizeTanks(')
                 and 'HealTryDispel(ai, m, s, cfg, dispelPatients)' in tick),
        ]
        report.update(test_exit=result.returncode, tests=tests, static_checks=static_checks,
                      passed=sum(item['passed'] for item in tests + static_checks),
                      total=len(tests) + len(static_checks))
        if len(tests) != 134 or len(static_checks) != 7:
            report['error'] = 'Expected all 134 dynamic and 7 static checks to run.'
    report['source_unchanged_during_run'] = (
        source_path.read_bytes() == source_bytes and policy_path.read_bytes() == policy_bytes)
    if not report['source_unchanged_during_run']:
        report['error'] = 'Production source changed during this run; rerun against a stable/frozen source.'
    return report


def write_reports(report: dict, output_dir: Path) -> None:
    (output_dir / 'results.json').write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    rows = [
        '# Healer target-priority source fixture', '',
        '- Created: ' + report['created_at'],
        '- Source: `' + report['source'] + '`',
        '- Source SHA-256: `' + report['source_sha256'] + '`',
        '- Policy source: `' + report['policy_source'] + '`',
        '- Policy SHA-256: `' + report['policy_sha256'] + '`',
        '- Result: {passed}/{total}; build exit {build_exit}; test exit {test_exit}.'.format(**report),
        '- Inputs remained unchanged during run: ' + str(report['source_unchanged_during_run']), '',
    ]
    if report.get('error'):
        rows += ['Error: ' + report['error'], '']
    rows += ['## Dynamic checks', '', '| Check | Result |', '|---|---|']
    rows += ['| ' + item['name'] + ' | ' + ('PASS' if item['passed'] else 'FAIL') + ' |'
             for item in report['tests']]
    rows += ['', '## Static routing checks', '']
    rows += ['- ' + item['name'] + ': ' + ('PASS' if item['passed'] else 'FAIL')
             for item in report['static_checks']]
    rows += ['', '## Limits', ''] + ['- ' + item for item in report['limitations']]
    rows += ['', '## Semantics and review notes', ''] + ['- ' + item for item in report['review_notes']]
    (output_dir / 'results.md').write_text('\n'.join(rows) + '\n', encoding='utf-8')


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--source', type=Path, default=DEFAULT_SOURCE,
                        help='Alternate/frozen DpsFsm.cpp (default: module production source).')
    parser.add_argument('--output-dir', type=Path,
                        help='Retain fixture, binary, logs and reports here; default is an auto-removed temporary directory.')
    args = parser.parse_args()
    source_path = args.source.expanduser().resolve()
    companion_policy = source_path.with_name('EmergencyFsmPolicy.h')
    policy_path = companion_policy if companion_policy.is_file() else DEFAULT_POLICY

    def run(output_dir: Path, retained: bool) -> int:
        output_dir.mkdir(parents=True, exist_ok=True)
        report = run_fixture(source_path, policy_path, output_dir)
        write_reports(report, output_dir)
        summary = {
            'passed': report['passed'], 'total': report['total'],
            'dynamic_checks': len(report['tests']), 'static_checks': len(report['static_checks']),
            'source': report['source'], 'source_sha256': report['source_sha256'],
            'policy_source': report['policy_source'], 'policy_sha256': report['policy_sha256'],
            'source_unchanged_during_run': report['source_unchanged_during_run'],
            'failed': [item['name'] for item in report['tests'] + report['static_checks'] if not item['passed']],
        }
        if retained:
            summary['report'] = str(output_dir / 'results.json')
        else:
            summary['artifacts'] = 'TemporaryDirectory; automatically removed after this run.'
        if report.get('error'):
            summary['error'] = report['error']
        print(json.dumps(summary, ensure_ascii=False))
        if report.get('diagnostic'):
            print(report['diagnostic'], file=sys.stderr)
        return 0 if (report['build_exit'] == 0 and report['test_exit'] == 0
                     and report['passed'] == report['total'] and report['total'] > 0
                     and not report.get('error')) else 1

    try:
        if args.output_dir is not None:
            return run(args.output_dir.expanduser().resolve(), retained=True)
        with tempfile.TemporaryDirectory(prefix='playerbots-healer-priority-') as temporary:
            return run(Path(temporary), retained=False)
    except (OSError, ValueError, subprocess.TimeoutExpired) as error:
        print('Healer target-priority fixture failed: ' + str(error), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
