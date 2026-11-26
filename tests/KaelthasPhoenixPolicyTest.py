#!/usr/bin/env python3
"""Compile extracted Kael'thas Phoenix policy with explicit world/API stubs.

Run in WSL from the PlayerBots module: python3 tests/KaelthasPhoenixPolicyTest.py
The generated C++ executes production functions and separately identified FSM
fragments. It does not exercise real spells, threat, navigation or the full FSM.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


def block(source, marker):
    """Extract one balanced C++ block, ignoring comments and string literals."""
    start = source.index(marker)
    brace = source.index('{', start)
    depth, pos, mode = 1, brace + 1, ''
    while depth:
        if pos >= len(source):
            raise ValueError('Unclosed C++ block: ' + marker)
        c, pair = source[pos], source[pos:pos + 2]
        if mode == '//':
            if c == '\n':
                mode = ''
        elif mode == '/*':
            if pair == '*/':
                mode = ''
                pos += 1
        elif mode in ('"', "'"):
            if c == '\\':
                pos += 1
            elif c == mode:
                mode = ''
        elif pair in ('//', '/*'):
            mode = pair
            pos += 1
        elif c in ('"', "'"):
            mode = c
        elif c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
        pos += 1
    return source[start:pos]


def between(source, first, after):
    start = source.index(first)
    return source[start:source.index(after, start)]


def declaration(source, name):
    found = re.findall(r'^\s*constexpr\s+[^;\n]+\b' + name + r'\s*=\s*[^;]+;', source, re.M)
    if len(found) != 1:
        raise ValueError('Expected one constexpr declaration: ' + name)
    return found[0].strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path)
    parser.add_argument('--cxx', default='g++')
    args = parser.parse_args()
    module = Path(__file__).resolve().parents[1]
    out = args.output_dir or Path(tempfile.mkdtemp(prefix='kaelthas-phoenix-policy-'))
    out.mkdir(parents=True, exist_ok=True)
    paths = {
        'kaelthas': module / 'playerbot/KaelthasTactics.h',
        'hazards': module / 'playerbot/strategy/values/HazardsValue.cpp',
        'model': module / 'playerbot/HazardModel.h',
        'fsm': module / 'playerbot/strategy/DpsFsm.cpp',
    }
    sources = {key: path.read_text(encoding='utf-8') for key, path in paths.items()}
    extracted = {}
    for name in ('MeleeDamage', 'PhoenixBoss', 'MayFocusPhoenix', 'PhoenixOf',
                 'PhoenixCleanupRequired', 'TankPhoenix', 'AllowsTarget'):
        extracted['kaelthas::' + name] = block(sources['kaelthas'], '    inline ' + {
            'PhoenixBoss': 'Creature* ', 'TankPhoenix': 'Creature* ',
        }.get(name, 'bool ') + name + '(')
    for name, result in (('SourceUnit', 'Unit*'), ('RoleMask', 'uint8'),
                         ('EffectiveDodgeRoles', 'uint8')):
        extracted['hazard::' + name] = block(sources['hazards'], result + ' ' + name + '(')
    fsm = sources['fsm']
    extracted['TankFocusTarget'] = block(fsm, '    static bool TankFocusTarget(')
    extracted['TickTankFsm.focus-entry'] = between(
        fsm, '        Creature* const phoenixFocus = kaelthas::TankPhoenix(bot);',
        '        if (s.target && (!ai::kargath::AllowsTarget')
    extracted['TickTankFsm.state-selection'] = between(
        fsm, '        State st = State::Maintain;\n        if (survivalNeeded)',
        '        if (st == State::Prep && TickUpkeep')
    extracted['TickTankFsm.add-filter'] = block(fsm, '            if (phoenixFocus && u != phoenixFocus)')
    extracted['TickTankFsm.phoenix-rescue'] = re.search(
        r'bool const phoenixRescue = phoenixFocus \|\| \(tankPickupAdds >= 1\.0 && rescue\s*'
        r'&& rescue->GetMapId\(\) == 585 && rescue->GetEntry\(\) == 24674\);', fsm).group(0)
    pal_taunt = block(fsm, '    bool PalTaunt(')
    extracted['PalTaunt.admission'] = pal_taunt[pal_taunt.index('{') + 1:
        pal_taunt.index('if (kaelthas::PhoenixBoss(enemy)) return false;')
        + len('if (kaelthas::PhoenixBoss(enemy)) return false;')]
    recovery = block(fsm, '    bool PalBeginBossRecovery(')
    extracted['PalBeginBossRecovery.phoenix-guard'] = re.search(
        r'if \(kaelthas::TankPhoenix\(bot\)\) return false;', recovery).group(0)

    # Placement checks are reported separately from compiled executable tests.
    placement_checks = {
        'phoenix focus suppresses skull approach': bool(re.search(
            r'if \(!acted && !phoenixFocus && !needPrep && !rescue[^;]+TryTankSkullApproach', fsm)),
        'phoenix focus suppresses low-threat retarget': bool(re.search(
            r'if \(!phoenixFocus && lowThreat && !rescue && bot->CanReachWithMeleeAttack\(lowThreat\)\)\s*'
            r'TankFocusTarget\(ai, m, s, lowThreat\);', fsm)),
        'phoenix rescue reaches PalMaintain': 'PalMaintain(ai, m, s, phoenixRescue)' in fsm,
        'phoenix focus suppresses rescue area taunt': bool(re.search(
            r'if \(!phoenixFocus && !survivalNeeded[^;]+TankRescueAreaTaunt', fsm)),
    }
    if not all(placement_checks.values()):
        raise AssertionError(placement_checks)

    constants = '\n'.join(declaration(sources['kaelthas'], name)
                          for name in ('BossCleanupHealth', 'PhoenixFocusHealth'))
    model = '\n'.join((block(sources['model'], '    enum class HazardKind') + ';',
                       block(sources['model'], '    enum DodgeBits') + ';',
                       block(sources['model'], '    struct Hazard\n') + ';',
                       declaration(sources['model'], 'HAZARD_MARGIN')))

    stub = r'''
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>
using uint8=uint8_t; using uint32=uint32_t; using uint64=uint64_t;
struct Unit; struct Creature; struct Player; struct PlayerbotAI; struct Map;
constexpr int TYPEID_UNIT=1, TYPEID_PLAYER=2, TYPEID_DYNAMICOBJECT=3;
constexpr uint32 UNIT_STAT_NO_COMBAT_MOVEMENT=1, UNIT_STAT_MELEE_ATTACKING=2;
constexpr int CHASE_MOTION_TYPE=1;
struct ObjectGuid {
    uint64 value=0; bool dynamic=false;
    ObjectGuid()=default; ObjectGuid(uint64 v,bool d=false):value(v),dynamic(d){}
    bool IsEmpty() const {return !value;} bool IsDynamicObject() const{return dynamic;}
    bool operator==(ObjectGuid o) const{return value==o.value && dynamic==o.dynamic;}
    bool operator!=(ObjectGuid o) const{return !(*this==o);}
    bool operator<(ObjectGuid o) const{return value<o.value || (value==o.value && dynamic<o.dynamic);}
};
struct WorldObject {
    Map* map=nullptr; ObjectGuid guid; float x=0,y=0,z=0; bool world=true;
    virtual ~WorldObject()=default;
    virtual int GetTypeId() const{return TYPEID_DYNAMICOBJECT;}
    bool IsInWorld() const{return world;} Map* GetMap() const{return map;}
    uint32 GetMapId() const; ObjectGuid GetObjectGuid() const{return guid;}
    bool IsInMap(WorldObject const* o) const{return o && map && map==o->map;}
    float GetPositionX() const{return x;} float GetPositionY() const{return y;}
    float GetPositionZ() const{return z;}
    float GetDistance(WorldObject const* o) const {
        return std::sqrt((x-o->x)*(x-o->x)+(y-o->y)*(y-o->y)+(z-o->z)*(z-o->z));
    }
    bool IsWithinDistInMap(WorldObject const* o,float d) const{return IsInMap(o) && GetDistance(o)<=d;}
};
struct MovementGenerator {virtual ~MovementGenerator()=default; virtual int GetMovementGeneratorType() const{return 0;}};
struct ChaseMovementGenerator : MovementGenerator {
    Unit const* target=nullptr; explicit ChaseMovementGenerator(Unit const* t):target(t){}
    int GetMovementGeneratorType() const override{return CHASE_MOTION_TYPE;}
    Unit const* GetCurrentTarget() const{return target;}
};
struct MotionMaster : std::vector<MovementGenerator const*> {};
struct Unit : WorldObject {
    uint32 entry=0,state=0; bool alive=true,combat=true,attackable=true,hostile=true;
    float health=100; ObjectGuid spawner; Unit* victim=nullptr; std::set<uint32> auras;
    mutable MotionMaster motion;
    int GetTypeId() const override{return TYPEID_UNIT;}
    virtual bool IsCreature() const{return true;}
    uint32 GetEntry() const{return entry;} bool IsAlive() const{return alive;}
    bool IsInCombat() const{return combat;} float GetHealthPercent() const{return health;}
    ObjectGuid GetSpawnerGuid() const{return spawner;} Unit* GetVictim() const{return victim;}
    bool HasAura(uint32 spell) const{return auras.count(spell)!=0;}
    bool hasUnitState(uint32 bits) const{return (state&bits)!=0;}
    MotionMaster* GetMotionMaster() const{return &motion;}
    void _removeAttacker(Player*){}
};
struct Creature : Unit {};
struct Store {
    std::map<ObjectGuid,Creature*> creatures;
    template<class T> auto begin(){return creatures.begin();}
    template<class T> auto end(){return creatures.end();}
};
struct Map {
    uint32 id=585; Store objects; std::map<ObjectGuid,WorldObject*> dynamic;
    Creature* GetCreature(ObjectGuid guid) const {
        auto i=objects.creatures.find(guid);return i==objects.creatures.end()?nullptr:i->second;
    }
    WorldObject* GetDynamicObject(ObjectGuid guid) const {
        auto i=dynamic.find(guid);return i==dynamic.end()?nullptr:i->second;
    }
    Store& GetObjectsStore(){return objects;}
    void Add(Creature& c,uint64 guid){c.map=this;c.guid=ObjectGuid(guid);objects.creatures[c.guid]=&c;}
};
uint32 WorldObject::GetMapId() const{return map?map->id:0;}
struct Player : Unit {
    PlayerbotAI* ai=nullptr; bool tank=false,heal=false,melee=false,mounted=false,attackSucceeds=true;
    std::set<ObjectGuid> reachable; mutable int reachQueries=0;
    float enemyGroundRadius=0; ObjectGuid selection; int attackCalls=0,stops=0;
    int GetTypeId() const override{return TYPEID_PLAYER;} bool IsCreature() const override{return false;}
    PlayerbotAI* GetPlayerbotAI() const{return ai;}
    bool CanAttack(Unit const* u) const{return u && u->alive && u->world && IsInMap(u) && u->attackable && u->hostile;}
    // Explicit core API response, deliberately independent of GetDistance.
    bool CanReachWithMeleeAttack(Unit const* u) const{++reachQueries;return u && reachable.count(u->guid);}
    void SetSelectionGuid(ObjectGuid g){selection=g;} bool IsMounted() const{return mounted;}
    bool Attack(Unit* u,bool){++attackCalls;if(!attackSucceeds)return false;victim=u;state|=UNIT_STAT_MELEE_ATTACKING;return true;}
    void MeleeAttackStop(Unit*){} void AttackStop(){++stops;victim=nullptr;state&=~UNIT_STAT_MELEE_ATTACKING;}
};
struct PlayerbotAI {
    Player* bot=nullptr; std::map<ObjectGuid,Unit*> units; std::map<std::string,ObjectGuid> values;
    explicit PlayerbotAI(Player* p):bot(p){p->ai=this;}
    static bool IsTank(Player const* p){return p && p->tank;}
    static bool IsHeal(Player const* p){return p && p->heal;}
    bool IsMelee(Player const* p) const{return p && p->melee;}
    Unit* GetUnit(ObjectGuid guid){auto i=units.find(guid);return i==units.end()?nullptr:i->second;}
    std::map<std::string,ObjectGuid>* GetAiObjectContext(){return &values;}
};
template<class T> void AiSetValue(std::map<std::string,ObjectGuid>* c,char const* key,T value){(*c)[key]=value;}
namespace enemyground {float TankRadius(Player* bot,WorldObject*,float){return bot?bot->enemyGroundRadius:0;}}
namespace WorldTimer {uint32 getMSTime(){return 1000;}}
namespace ai::kargath {
    bool allowed=true,defer=false;
    bool AllowsTarget(Player*,Unit*){return allowed;} bool DeferRearPickup(Player*,Unit*){return defer;}
}
'''
    production = '\nnamespace hazard {\n' + model + '\n' + '\n'.join(
        extracted['hazard::' + name] for name in ('SourceUnit', 'RoleMask', 'EffectiveDodgeRoles')) + '\n}\n'
    production += '\nnamespace kaelthas {\n' + constants + '\n' + '\n'.join(
        extracted['kaelthas::' + name] for name in ('MeleeDamage', 'PhoenixBoss', 'MayFocusPhoenix',
        'PhoenixOf', 'PhoenixCleanupRequired', 'TankPhoenix', 'AllowsTarget')) + '\n}\n'
    integration = r'''
namespace integration {
struct BotMem {bool scanCacheValid=true; ObjectGuid scanCacheTarget{999};};
struct Snapshot {Player* bot=nullptr; Unit* target=nullptr; float targetHp=0,dist=0;};
int published=0; Unit* groupFocus=nullptr;
void PublishGroupFocus(Map*,Unit* target,uint32){++published;groupFocus=target;}
'''+extracted['TankFocusTarget']+r'''
Creature* TickFocus(PlayerbotAI* ai,BotMem* m,Snapshot& s) {
    Player* bot=s.bot;
'''+extracted['TickTankFsm.focus-entry']+r'''
    return phoenixFocus;
}
enum class State {Maintain,Survival,Idle,Prep,Pickup,Taunt};
State SelectState(bool survivalNeeded,bool empty,bool needPrep,Creature* phoenixFocus,
                  bool fresh,double tankPickupAdds,Unit* rescue,Unit* lost) {
    std::vector<Unit*> adds;if(!empty)adds.push_back(rescue);
'''+extracted['TickTankFsm.state-selection']+r'''
    return st;
}
std::vector<Unit*> FilterAdds(Player* bot,Creature* phoenixFocus,std::vector<Unit*> const& adds,int& onMe) {
    std::vector<Unit*> accepted;
    for(Unit* u:adds) {
'''+extracted['TickTankFsm.add-filter']+r'''
        accepted.push_back(u);
    }
    return accepted;
}
bool PhoenixRescue(Creature* phoenixFocus,double tankPickupAdds,Unit* rescue) {
'''+extracted['TickTankFsm.phoenix-rescue']+r'''
    return phoenixRescue;
}
bool PalTauntAdmission(BotMem* m,Unit* enemy) {
'''+extracted['PalTaunt.admission']+r'''
    return true; // Only marks entry to the existing spell path; no spell is simulated.
}
bool PalRecoveryPhoenixAdmission(Player* bot) {
'''+extracted['PalBeginBossRecovery.phoenix-guard']+r'''
    return true; // The remainder of recovery and its native spell checks are not executed.
}
}
'''
    tests = r'''
int checks=0,failures=0;std::map<std::string,int> groups;std::string group;
void check(char const* label,bool ok){++checks;++groups[group];if(!ok){++failures;std::cout<<"FAIL "<<group<<": "<<label<<'\n';}}
struct Scene {
    Map map,otherMap;Player bot,peer;PlayerbotAI ai{&bot},peerAI{&peer};Creature boss,phoenix,egg,second,stranger;
    Scene(){
        otherMap.id=1;bot.map=peer.map=&map;bot.guid=ObjectGuid(100);peer.guid=ObjectGuid(101);
        bot.tank=true;peer.melee=false;boss.entry=24664;phoenix.entry=second.entry=24674;egg.entry=24675;stranger.entry=999;
        map.Add(boss,1);map.Add(phoenix,2);map.Add(egg,3);map.Add(second,4);map.Add(stranger,5);
        phoenix.spawner=second.spawner=boss.guid;egg.spawner=phoenix.guid;
        phoenix.victim=&bot;second.victim=&peer;phoenix.x=20;second.x=30;
        // Start with one Phoenix only. Register other units only in tests that need them.
        map.objects.creatures.erase(egg.guid);map.objects.creatures.erase(second.guid);map.objects.creatures.erase(stranger.guid);
        ai.units[phoenix.guid]=&phoenix;bot.reachable.insert(boss.guid);
        ai::kargath::allowed=true;ai::kargath::defer=false;integration::published=0;integration::groupFocus=nullptr;
    }
    void melee(){bot.tank=false;bot.melee=true;}
    void ranged(){bot.tank=false;bot.melee=false;}
    void addEgg(){map.objects.creatures[egg.guid]=&egg;}
    void addSecond(){map.objects.creatures[second.guid]=&second;}
    hazard::Hazard burn(){hazard::Hazard h;h.kind=hazard::HazardKind::SelfAuraAoe;h.source=phoenix.guid;h.spell=44197;phoenix.auras.insert(44197);return h;}
};
int main(){
    using namespace kaelthas;
    group="roles-and-lineage";
    check("melee null",!MeleeDamage(nullptr));
    for(int tank=0;tank<2;++tank)for(int heal=0;heal<2;++heal)for(int melee=0;melee<2;++melee){
        Scene s;s.bot.tank=tank;s.bot.heal=heal;s.bot.melee=melee;
        check("melee damage excludes tanks and healers",MeleeDamage(&s.bot)==(!tank&&!heal&&melee));
    }
    {Scene s;s.melee();s.bot.ai=nullptr;check("melee without AI",!MeleeDamage(&s.bot));}
    check("no Phoenix",PhoenixBoss(nullptr)==nullptr);
    for(int invalid=0;invalid<11;++invalid){Scene s;
        if(invalid==0)s.map.id=1;if(invalid==1)s.phoenix.entry=24675;
        if(invalid==2)s.phoenix.alive=false;if(invalid==3)s.phoenix.world=false;
        if(invalid==4)s.phoenix.spawner=ObjectGuid(999);
        if(invalid==5)s.boss.entry=999;if(invalid==6)s.boss.alive=false;
        if(invalid==7)s.boss.world=false;if(invalid==8)s.boss.combat=false;
        if(invalid==9)s.phoenix.spawner=s.egg.guid;
        check("PhoenixBoss validity",(PhoenixBoss(&s.phoenix)==&s.boss)==(invalid==10));
    }
    {Scene s;check("Phoenix lineage",PhoenixOf(&s.phoenix,&s.boss));check("null lineage",!PhoenixOf(nullptr,&s.boss));
      check("egg lineage",PhoenixOf(&s.egg,&s.boss));s.phoenix.alive=false;
      check("egg survives dead parent",PhoenixOf(&s.egg,&s.boss));
      s.egg.alive=false;check("dead egg excluded",!PhoenixOf(&s.egg,&s.boss));}
    for(int invalid=0;invalid<7;++invalid){Scene s;
        if(invalid==0)s.phoenix.alive=false;if(invalid==1)s.phoenix.world=false;
        if(invalid==2)s.phoenix.spawner=ObjectGuid(999);if(invalid==3)s.egg.spawner=ObjectGuid(999);
        if(invalid==4)s.phoenix.entry=999;if(invalid==5)s.phoenix.spawner=ObjectGuid(999);
        if(invalid==6)s.stranger.spawner=s.boss.guid;
        Unit* actor=invalid==6?&s.stranger:invalid>=3?&s.egg:&s.phoenix;
        check("invalid Phoenix/egg lineage",!PhoenixOf(actor,&s.boss));
    }
    group="tank-selection";
    check("tank null",TankPhoenix(nullptr)==nullptr);
    for(int invalid=0;invalid<6;++invalid){Scene s;
        if(invalid==0)s.bot.tank=false;if(invalid==1)s.bot.alive=false;if(invalid==2)s.bot.world=false;
        if(invalid==3)s.bot.combat=false;if(invalid==4)s.map.id=1;
        check("tank prerequisites",(TankPhoenix(&s.bot)==&s.phoenix)==(invalid==5));
    }
    {Scene s;s.addSecond();s.phoenix.x=2;s.second.x=70;
      check("unheld before nearby held",TankPhoenix(&s.bot)==&s.second);
      s.second.victim=&s.bot;check("held tie selects closest",TankPhoenix(&s.bot)==&s.phoenix);
      s.map.objects.creatures.erase(s.second.guid);
      for(int tick=0;tick<8;++tick)check("continues holding sole Phoenix",TankPhoenix(&s.bot)==&s.phoenix);}
    for(int invalid=0;invalid<11;++invalid){Scene s;s.addSecond();s.phoenix.x=1;s.phoenix.victim=&s.peer;s.second.victim=&s.bot;
        if(invalid==0)s.phoenix.alive=false;if(invalid==1)s.phoenix.world=false;
        if(invalid==2)s.phoenix.attackable=false; // Includes alive/unattackable death-prevention interval.
        if(invalid==3)s.phoenix.hostile=false;if(invalid==4)s.phoenix.entry=24675;
        if(invalid==5)s.phoenix.spawner=ObjectGuid(999);
        if(invalid==6){s.otherMap.Add(s.stranger,6);s.stranger.entry=24664;s.phoenix.map=&s.otherMap;s.phoenix.spawner=s.stranger.guid;}
        if(invalid==7){s.otherMap.id=585;s.otherMap.Add(s.stranger,6);s.stranger.entry=24664;s.phoenix.map=&s.otherMap;s.phoenix.spawner=s.stranger.guid;}
        if(invalid==8){s.map.Add(s.stranger,6);s.stranger.entry=999;s.phoenix.spawner=s.stranger.guid;}
        if(invalid==9){s.map.Add(s.stranger,6);s.stranger.entry=24664;s.stranger.x=101;s.phoenix.spawner=s.stranger.guid;}
        check("reject invalid closer/unheld Phoenix",TankPhoenix(&s.bot)==(invalid==10?&s.phoenix:&s.second));
    }
    group="focus-and-cleanup";
    check("thresholds remain 60 percent",PhoenixFocusHealth==60.f && BossCleanupHealth==60.f);
    for(float bh:{59.99f,60.f,60.01f,100.f})for(float ph:{0.01f,59.99f,60.f,60.01f,100.f})
      for(int role=0;role<4;++role){Scene s;s.boss.health=bh;s.phoenix.health=ph;s.bot.tank=role==0;s.bot.melee=role==1;s.bot.heal=role==3;
        bool expected=role==0 || (role!=1 && (bh<=60.f || ph<=60.f));
        check("production focus health/role matrix",MayFocusPhoenix(&s.bot,&s.phoenix)==expected);
        check("egg allowed independently",MayFocusPhoenix(&s.bot,&s.egg));
      }
    {Scene s;s.melee();check("null bot admission",MayFocusPhoenix(nullptr,&s.phoenix));
      check("null target admission",MayFocusPhoenix(&s.bot,nullptr));s.bot.map=&s.otherMap;
      check("cross-map admission is neutral",MayFocusPhoenix(&s.bot,&s.phoenix));}
    check("null cleanup",!PhoenixCleanupRequired(nullptr));
    for(int variant=0;variant<13;++variant){Scene s;s.boss.health=60;
      if(variant==0)s.boss.health=60.01f;if(variant==1)s.map.id=1;if(variant==2)s.boss.entry=999;
      if(variant==3)s.boss.alive=false;if(variant==4)s.boss.world=false;if(variant==5)s.boss.combat=false;
      if(variant==6)s.phoenix.alive=false;if(variant==7)s.phoenix.world=false;
      if(variant==8)s.phoenix.spawner=ObjectGuid(999);if(variant==9)s.phoenix.attackable=false;
      if(variant==10){s.phoenix.alive=false;s.addEgg();}if(variant==11){s.phoenix.alive=false;s.addEgg();s.egg.alive=false;}
      check("cleanup validity and death-prevention hold",PhoenixCleanupRequired(&s.boss)==(variant==9||variant==10||variant==12));
    }
    group="boss-melee-admission";
    for(int role=0;role<4;++role)for(float bh:{60.f,60.01f,100.f})for(float distance:{0.f,9.99f,10.f,10.001f,25.f})
      for(bool reachable:{false,true}){Scene s;s.bot.tank=role==0;s.bot.melee=role==1;s.bot.heal=role==3;
        s.boss.health=bh;s.phoenix.x=distance;s.bot.reachable.clear();if(reachable)s.bot.reachable.insert(s.boss.guid);
        bool expected=bh>60.f && (role!=1 || (reachable && distance>10.f));
        check("Burn 10-yard and actual melee API gate",AllowsTarget(&s.bot,&s.boss)==expected);
        if(role==1 && bh>60.f)check("melee core API consulted",s.bot.reachQueries>0);
        check("egg remains direct target",AllowsTarget(&s.bot,&s.egg));
      }
    {Scene s;s.melee();s.phoenix.x=0;s.phoenix.z=100;check("Burn boundary is planar",!AllowsTarget(&s.bot,&s.boss));}
    for(int variant=0;variant<7;++variant){Scene s;s.melee();s.bot.reachable.clear();
      if(variant==0)s.phoenix.alive=false;if(variant==1)s.phoenix.world=false;if(variant==2)s.phoenix.spawner=ObjectGuid(999);
      if(variant==3){s.phoenix.alive=false;s.addEgg();}if(variant==4)s.boss.entry=999;
      if(variant==5)s.bot.map=&s.otherMap;
      check("no related live Phoenix permits normal boss target",AllowsTarget(&s.bot,&s.boss)==(variant!=6));
    }
    {Scene s;check("null bot target admission",AllowsTarget(nullptr,&s.boss));check("null target admission",AllowsTarget(&s.bot,nullptr));}
    group="hazard-roles";
    using namespace hazard;
    for(int role=0;role<4;++role)for(int mask=0;mask<16;++mask)for(int victim=0;victim<3;++victim){
        Scene s;s.bot.tank=role==0;s.bot.melee=role==1;s.bot.heal=role==3;auto h=s.burn();h.dodgeRoles=uint8(mask);
        s.phoenix.victim=victim==0?&s.bot:victim==1?&s.peer:nullptr;
        uint8 roles=uint8(mask?mask:DODGE_ALL),expected=roles&~DODGE_TANK;
        check("Phoenix Burn removes only tank bit",EffectiveDodgeRoles(&s.bot,h)==expected);
        uint8 bit=role==0?DODGE_TANK:role==1?DODGE_MELEE:role==2?DODGE_RANGED:DODGE_HEALER;
        check("all non-tank roles retain Burn dodge",(EffectiveDodgeRoles(&s.bot,h)&RoleMask(&s.bot))==(expected&bit));
    }
    for(int invalid=0;invalid<6;++invalid){Scene s;auto h=s.burn();
        if(invalid==0)h.source=ObjectGuid(999);if(invalid==1)s.phoenix.alive=false;if(invalid==2)s.phoenix.world=false;
        if(invalid==3)s.phoenix.map=&s.otherMap;if(invalid==4)s.phoenix.auras.clear();
        check("invalid self-aura source disabled",EffectiveDodgeRoles(&s.bot,h)==(invalid==5?uint8(DODGE_ALL&~DODGE_TANK):0));
    }
    for(int kind=0;kind<7;++kind)if(kind!=int(HazardKind::SelfAuraAoe))for(int mask=0;mask<16;++mask){
        Scene s;Hazard h;h.kind=HazardKind(kind);h.dodgeRoles=uint8(mask);
        check("other non-aura hazards unchanged",EffectiveDodgeRoles(&s.bot,h)==uint8(mask?mask:DODGE_ALL));
    }
    for(int variant=0;variant<7;++variant){Scene s;auto h=s.burn();s.phoenix.entry=999;
        ChaseMovementGenerator chaseBot(&s.bot),chasePeer(&s.peer);s.phoenix.victim=&s.bot;
        if(variant==1)s.phoenix.victim=&s.peer;
        if(variant>=2)s.phoenix.state=UNIT_STAT_NO_COMBAT_MOVEMENT;
        if(variant==3)s.phoenix.motion.push_back(&chaseBot);
        if(variant==4)s.phoenix.motion.push_back(&chasePeer);
        if(variant==5){s.phoenix.entry=24674;h.spell=123;s.phoenix.auras.insert(123);s.phoenix.victim=&s.peer;}
        if(variant==6){s.phoenix.entry=24674;s.map.id=1;s.phoenix.victim=&s.peer;}
        check("generic aura holding/stationary/chase behavior",EffectiveDodgeRoles(&s.bot,h)==uint8(variant==0||variant==3?DODGE_ALL&~DODGE_TANK:DODGE_ALL));
    }
    for(int variant=0;variant<5;++variant){Scene s;auto h=s.burn();h.kind=HazardKind::EnemyBuffGround;s.bot.enemyGroundRadius=1;
        if(variant==0)s.bot.enemyGroundRadius=0;if(variant==1)s.phoenix.auras.clear();
        if(variant==2)h.source=ObjectGuid(999);if(variant==3){h.source=ObjectGuid(500,true);s.map.dynamic[h.source]=&s.bot;}
        check("enemy buff ground branch unchanged",EffectiveDodgeRoles(&s.bot,h)==(variant>=3?DODGE_TANK:0));
    }
    group="compiled-fsm-fragments";
    using namespace integration;
    for(int mask=0;mask<256;++mask){Scene s;
        bool survival=mask&1,empty=mask&2,prep=mask&4,focus=mask&8,fresh=mask&16,pickup=mask&32,rescue=mask&64,lost=mask&128;
        State expected=survival?State::Survival:empty?State::Idle:prep?State::Prep:focus?State::Maintain:
            (fresh||(pickup&&rescue))?State::Pickup:lost?State::Taunt:State::Maintain;
        check("real state branch keeps priority and Phoenix Maintain",SelectState(survival,empty,prep,focus?&s.phoenix:nullptr,
            fresh,pickup?1.0:0.0,rescue?&s.second:nullptr,lost?&s.boss:nullptr)==expected);
    }
    {Scene s;BotMem m;Snapshot snap;snap.bot=&s.bot;snap.target=&s.boss;s.bot.victim=&s.boss;
      check("entry selects held Phoenix",TickFocus(&s.ai,&m,snap)==&s.phoenix);
      check("real TankFocusTarget updates all focus surfaces",snap.target==&s.phoenix&&s.bot.victim==&s.phoenix
          &&s.ai.values["current target"]==s.phoenix.guid&&s.bot.selection==s.phoenix.guid
          &&!m.scanCacheValid&&m.scanCacheTarget.IsEmpty()&&groupFocus==&s.phoenix);
      check("old target preserved",s.ai.values["old target"]==s.boss.guid);
      int attacks=s.bot.attackCalls,pubs=published;
      for(int tick=0;tick<8;++tick)check("persistent Phoenix entry remains stable",TickFocus(&s.ai,&m,snap)==&s.phoenix
          &&snap.target==&s.phoenix&&s.bot.victim==&s.phoenix);
      check("stable target avoids repeated attack/focus publication",s.bot.attackCalls==attacks&&published==pubs);
      snap.target=&s.boss;m.scanCacheValid=true;TickFocus(&s.ai,&m,snap);
      check("snapshot mismatch repaired when victim already Phoenix",snap.target==&s.phoenix&&!m.scanCacheValid&&s.bot.attackCalls==attacks);
      s.addSecond();s.second.x=40;s.second.victim=&s.peer;TickFocus(&s.ai,&m,snap);
      check("new unheld Phoenix supersedes held focus",snap.target==&s.second&&s.bot.victim==&s.second);
      s.second.victim=&s.bot;s.phoenix.victim=&s.peer;TickFocus(&s.ai,&m,snap);
      check("changed ownership reprioritizes real focus",snap.target==&s.phoenix);}
    {Scene s;BotMem m;Snapshot snap;snap.bot=&s.bot;snap.target=&s.boss;s.bot.victim=&s.boss;
      ai::kargath::allowed=false;check("native focus admission remains enforced",!TankFocusTarget(&s.ai,&m,snap,&s.phoenix)&&snap.target==&s.boss);
      ai::kargath::allowed=true;s.phoenix.map=&s.otherMap;
      check("cross-map focus refused",!TankFocusTarget(&s.ai,&m,snap,&s.phoenix));}
    {Scene s;int held=0;auto a=FilterAdds(&s.bot,&s.phoenix,{&s.boss,&s.phoenix,&s.second},held);
      check("add filter retains only focused Phoenix",a.size()==1&&a[0]==&s.phoenix);
      s.boss.victim=&s.bot;held=0;FilterAdds(&s.bot,&s.phoenix,{&s.boss,&s.phoenix},held);
      check("filtered held add still counted",held==1);
      check("without focus add filter is neutral",FilterAdds(&s.bot,nullptr,{&s.boss,&s.phoenix},held).size()==2);}
    for(bool focus:{false,true})for(bool pickup:{false,true})for(int rescue=0;rescue<4;++rescue){Scene s;
      Unit* u=rescue==0?nullptr:rescue==1?&s.phoenix:rescue==2?&s.boss:&s.second;
      if(rescue==3)s.second.map=&s.otherMap;
      check("phoenix rescue persists beyond pickup",PhoenixRescue(focus?&s.phoenix:nullptr,pickup?1.0:0.0,u)==(focus||(pickup&&rescue==1)));
    }
    {Scene s;BotMem m;check("PalTaunt rejects active Phoenix before spell path",!PalTauntAdmission(&m,&s.phoenix));
      check("PalTaunt keeps ordinary path",PalTauntAdmission(&m,&s.boss));
      check("PalTaunt null memory",!PalTauntAdmission(nullptr,&s.boss));check("PalTaunt null enemy",!PalTauntAdmission(&m,nullptr));
      s.boss.alive=false;check("PalTaunt dead enemy",!PalTauntAdmission(&m,&s.boss));s.boss.alive=true;
      check("recovery guard blocks shield while holding Phoenix",!PalRecoveryPhoenixAdmission(&s.bot));
      s.phoenix.alive=false;check("recovery guard releases after Phoenix gone",PalRecoveryPhoenixAdmission(&s.bot));}
    std::cout<<"CHECKS "<<checks<<" FAILURES "<<failures<<'\n';
    for(auto const& g:groups)std::cout<<"GROUP "<<g.first<<' '<<g.second<<'\n';
    return failures?1:0;
}
'''
    cpp = out / 'KaelthasPhoenixPolicyTest.cpp'
    executable = out / 'KaelthasPhoenixPolicyTest'
    cpp.write_text(stub + production + integration + tests, encoding='utf-8')
    fingerprints = {name: hashlib.sha256(code.encode('utf-8')).hexdigest()
                    for name, code in extracted.items()}
    report = {
        'production_sha256_normalized_utf8': fingerprints,
        'source_file_sha256': {str(path): hashlib.sha256(path.read_bytes()).hexdigest()
                               for path in paths.values()},
        'static_placement_checks': placement_checks,
        'limitations': [
            'World/map/role/aura/motion, core melee-reach response, attack and focus storage use explicit stubs.',
            'Full production policy functions and TankFocusTarget execute; FSM state/focus/filter/guard fragments execute separately.',
            'Placement checks are static only and are not executable coverage.',
            'No real spells, immunity, threat generation, native navigation, full FSM timing, server, database or game test.',
        ],
    }
    command = [args.cxx, '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
               '-g', '-O1', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
               '-fno-pie', '-no-pie', str(cpp), '-o', str(executable)]
    report['compile_command'] = command
    compiled = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'compile.log').write_text(compiled.stdout, encoding='utf-8')
    if compiled.returncode:
        report['compile_exit'] = compiled.returncode
        (out / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
        print(compiled.stdout)
        raise SystemExit(compiled.returncode)
    ran = subprocess.run([str(executable)], text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (out / 'run.log').write_text(ran.stdout, encoding='utf-8')
    report['compile_exit'] = compiled.returncode
    report['run_exit'] = ran.returncode
    report['run_output'] = ran.stdout
    count = re.search(r'CHECKS (\d+) FAILURES (\d+)', ran.stdout)
    if count:
        report['checks'], report['failures'] = map(int, count.groups())
    report['generated_cpp_sha256'] = hashlib.sha256(cpp.read_bytes()).hexdigest()
    (out / 'report.json').write_text(json.dumps(report, indent=2), encoding='utf-8')
    print(ran.stdout, end='')
    print('STATIC_PLACEMENT_CHECKS', len(placement_checks))
    print('REPORT', out / 'report.json')
    raise SystemExit(ran.returncode)


if __name__ == '__main__':
    main()
