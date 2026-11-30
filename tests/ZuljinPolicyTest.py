"""Compile actual shared heal/phase predicates against native spell fixtures. Run in local WSL."""
from pathlib import Path
import json,re,subprocess,tempfile
B=Path(tempfile.mkdtemp(prefix="zuljin-policy-"))
S=Path(__file__).resolve().parents[3]
def function(text,name):
 at=text.index(name+'(');start=text.rfind('\n',0,at)+1;brace=text.index('{',at);depth=1;i=brace+1
 while depth:
  if text[i]=='{':depth+=1
  if text[i]=='}':depth-=1
  i+=1
 return text[start:i]
z=(S/'modules/PlayerBots/playerbot/ZuljinTactics.h').read_text()
d=(S/'modules/PlayerBots/playerbot/strategy/DpsFsm.cpp').read_text()
p=(S/'modules/PlayerBots/playerbot/BossHealPriority.h').read_text()
functions='\n'.join(function(z,n) for n in ['CastFits','EagleSoakRole','EagleNeedsDirectHeal','EagleBigHealName','EagleBigHeal','DispelCenters','HealingSpell','PureHot','AllowsEagleSpell'])
functions+='\nnamespace bosshealpriority {\n'+function(p,'Goal')+'\n}\n'
functions+='\n'+function(d,'HealPriorityTarget')
enum_text='\n'.join((S/n).read_text() for n in ['game/Globals/SharedDefines.h','game/Spells/SpellAuraDefines.h','game/Spells/SpellEffectDefines.h'])
constants=set(re.findall(r'\b(?:SPELL_EFFECT|SPELL_AURA|SPELL_DAMAGE_CLASS|CLASS)_[A-Z_]+\b',functions))
constants.update(['CLASS_DRUID','CLASS_PRIEST','CLASS_MAGE','CLASS_ROGUE'])
enums=[]
for name in sorted(constants):
 m=re.search(r'\b'+name+r'\s*=\s*([0-9xXa-fA-F]+)',enum_text);assert m,name
 enums.append(name+'='+str(int(m[1],0)))
facts=json.loads(Path(__file__).with_name('ZuljinSpellFacts.json').read_text())
prefix=r'''
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <iostream>
#include <map>
#include <set>
#include <vector>
using uint32=uint32_t;using uint8=uint8_t;
namespace G3D {struct Vector3 {float x=0,y=0,z=0;Vector3(float a=0,float b=0,float c=0):x(a),y(b),z(c){}
Vector3 operator-(Vector3 const& p) const{return {x-p.x,y-p.y,z-p.z};}
Vector3& operator+=(Vector3 const& p){x+=p.x;y+=p.y;z+=p.z;return *this;}
Vector3& operator/=(float f){x/=f;y/=f;z/=f;return *this;}
float squaredLength() const{return x*x+y*y+z*z;}};}
struct SpellEntry {uint32 Id=0,DmgClass=0,Effect[3]{},EffectApplyAuraName[3]{};};
struct Unit {float hp=100; std::set<uint32> auras;bool IsAlive() const{return true;}bool HasAura(uint32 id) const{return auras.count(id);}uint32 GetGUIDLow() const{return 1;}};
struct Player:Unit {std::set<uint32> known;bool HasSpell(uint32 id){return known.count(id);}};
struct Manager {std::map<uint32,uint32> next,first;uint32 GetNextSpellInChain(uint32 id){return next[id];}uint32 GetFirstSpellInChain(uint32 id){return first.count(id)?first[id]:id;}} sSpellMgr;
bool eagle=true;bool Eagle(Player*){return eagle;}
bool healer=false,window=true;uint32 spellCastMs=2500;
struct PlayerbotAI{static bool IsHeal(Player*){return healer;}};
struct Spell{Spell(Player*,SpellEntry const*,bool){}};
bool IsChanneledSpell(SpellEntry const*){return false;}
int GetSpellDuration(SpellEntry const*){return 8000;}
uint32 GetSpellCastTime(SpellEntry const*,Player*,Spell*){return spellCastMs;}
bool CastWindow(Player*,uint32){return window;}
struct BotMem{uint32 lastCastId=1;};struct Snapshot{bool casting=false;Player* bot;};
struct HealCfg{bool hotModel=false;char const* hotFill="regrowth";char const* flashHeal="flash heal";};
struct HealTgt{Unit* u;float hpPct=100,priorityHealGoal=0;};
enum class State{Raid};
double TP(BotMem*,char const*,double def){return def;}
Unit* healed=nullptr;
bool HealCastNamed(PlayerbotAI*,BotMem*,Snapshot&,char const*,HealTgt const& p,State){healed=p.u;return true;}
bool HealOneTarget(PlayerbotAI*,BotMem*,Snapshot&,HealCfg const*,HealTgt const&,double,double,bool,State){return false;}
struct Logger {template<class...T>void outError(T...) {}}sLog;
int failures=0;
void check(bool value,char const* why){if(!value){std::cerr<<why<<"\n";++failures;}}
'''
prefix+='enum {MAX_EFFECT_INDEX=3,'+','.join(enums)+'};\n'
main=['int main(){Player bot; PlayerbotAI ai;BotMem mem;Snapshot snap{false,&bot};HealCfg cfg;']
for row in facts['spells']:
 healing=any(row.get('Effect'+str(i)) in (10,67,75) or row.get('EffectApplyAuraName'+str(i))==8 for i in range(1,4))
 pure=row['SpellName'] in ['Rejuvenation','Renew','Lifebloom']
 roots={'Greater Heal':2060,'Healing Touch':5185,'Holy Light':635,'Healing Wave':331}
 allowed=pure or row['SpellName'] in roots or row['DmgClass'] in (2,3) or row['SpellName'].lower() in ['corruption','curse of agony','arcane missiles','mind flay','vampiric touch','shadow word: pain','drain life','shoot','life tap','evocation','aspect of the viper','mass dispel']
 main.append('{ SpellEntry s; s.Id=%d;s.DmgClass=%d;'%(row['Id'],row['DmgClass']))
 if row['SpellName'] in roots:main.append('sSpellMgr.first[s.Id]=%d;'%roots[row['SpellName']])
 for i in range(3):main.append('s.Effect[%d]=%d;s.EffectApplyAuraName[%d]=%d;'%(i,row['Effect'+str(i+1)],i,row['EffectApplyAuraName'+str(i+1)]))
 main.append('check(AllowsEagleSpell(&bot,&s)==%s,%s);'%('true' if allowed else 'false',json.dumps(row['SpellName'])))
 main.append('check(PureHot(&s)==%s,%s);}'%('true' if pure else 'false',json.dumps('HoT only: '+row['SpellName'])))
main.append(r'''
SpellEntry heal;heal.Id=1;heal.Effect[0]=SPELL_EFFECT_HEAL;sSpellMgr.first[1]=sSpellMgr.first[2]=2060;sSpellMgr.next[1]=2;bot.known.insert(2);
check(!AllowsEagleSpell(&bot,&heal),"lower learned healing rank blocked");
heal.Id=2;check(AllowsEagleSpell(&bot,&heal),"top healing rank allowed");
healer=true;window=false;
check(!AllowsEagleSpell(&bot,&heal),"healer cannot start an unsafe cast");
spellCastMs=0;check(AllowsEagleSpell(&bot,&heal),"instant large heal remains available");
spellCastMs=2500;window=true;check(AllowsEagleSpell(&bot,&heal),"safe top rank heal allowed");healer=false;
heal.Id=25235;check(!AllowsEagleSpell(&bot,&heal),"shadow priest highest Flash Heal is blocked");
heal.Id=27137;check(!AllowsEagleSpell(&bot,&heal),"highest Flash of Light is blocked");
heal.Id=25420;check(!AllowsEagleSpell(&bot,&heal),"highest Lesser Healing Wave is blocked");
heal.Id=2;window=false;check(!AllowsEagleSpell(&bot,&heal),"hybrid large heal also needs a safe cast window");window=true;
check(std::string(EagleBigHealName(CLASS_PRIEST))=="greater heal","priest rescue selects Greater Heal");
check(std::string(EagleBigHealName(CLASS_DRUID))=="healing touch","druid rescue selects Healing Touch");
check(std::string(EagleBigHealName(CLASS_PALADIN))=="holy light","paladin rescue selects Holy Light");
check(std::string(EagleBigHealName(CLASS_SHAMAN))=="healing wave","shaman rescue selects Healing Wave");

check(!CastFits(26,5,6,2500,1000),"cast requires strict completion margin");
check(CastFits(26.1f,5,6,2500,1000),"cast beyond margin allowed");
check(EagleSoakRole(true,false,CLASS_PALADIN),"holy paladin soaks");
check(EagleSoakRole(true,false,CLASS_SHAMAN),"restoration shaman soaks");
check(!EagleSoakRole(true,false,CLASS_DRUID),"restoration druid dodges");
check(!EagleSoakRole(true,false,CLASS_PRIEST),"healing priest dodges");
check(EagleSoakRole(false,false,CLASS_PRIEST),"shadow priest is ranged DPS and soaks");
check(EagleSoakRole(false,false,CLASS_MAGE),"ranged DPS soaks");
check(!EagleSoakRole(false,true,CLASS_ROGUE),"melee temporarily dodges");
check(!EagleNeedsDirectHeal(35,35),"ordinary health uses HoT only");
check(EagleNeedsDirectHeal(34.99f,35),"low current health admits direct rescue");
check(EagleNeedsDirectHeal(39,40),"configured emergency threshold is preserved");
std::vector<G3D::Vector3> patients{{0,0,0},{0,2,0},{2,0,0},{50,0,0}};
unsigned covered=0;for(auto const& center:DispelCenters(patients,1.9f)){
unsigned n=0;for(auto const& p:patients)if((p-center).squaredLength()<4)++n;covered=std::max(covered,n);}
check(covered==3,"mass dispel covers cluster despite a distant outlier");
eagle=false;heal.Id=1;check(AllowsEagleSpell(&bot,&heal),"other phases retain ranks");
Unit marked,ordinary;marked.auras.insert(43093);std::set<uint32> rules{42583,43093,43153};
check(bosshealpriority::Goal(&marked,rules)==100,"every marked goal is full");
check(bosshealpriority::Goal(&ordinary,rules)==0,"unlisted target is ordinary");
for(float hp:{35.0f,85.0f,95.0f,99.99f}){
healed=nullptr;std::vector<HealTgt> patients{{&marked,hp,100},{&ordinary,60,0}};
check(HealPriorityTarget(&ai,&mem,snap,&cfg,patients)&&healed==&marked,"marked target keeps priority below full");}
healed=nullptr;std::vector<HealTgt> full{{&marked,100,100},{&ordinary,60,0}};
check(!HealPriorityTarget(&ai,&mem,snap,&cfg,full)&&!healed,"full target stops");
std::vector<HealTgt> emergency{{&marked,99,100},{&ordinary,20,0}};
check(!HealPriorityTarget(&ai,&mem,snap,&cfg,emergency),"critical patient rescue retained");
std::cout<<"failures="<<failures<<" actual_spell_rows=@SPELL_ROWS@ priority_health_cases=7 soak_role_cases=7 emergency_cases=3\n";return failures?1:0;}
''')
(B/'offline.cpp').write_text((prefix+functions+'\n'+'\n'.join(main)).replace('@SPELL_ROWS@',str(len(facts['spells']))))
subprocess.run(['g++','-std=c++17','-O0',str(B/'offline.cpp'),'-o',str(B/'offline')],check=True)
r=subprocess.run([str(B/'offline')],capture_output=True,text=True)
(B/'offline_receipt.json').write_text(json.dumps({'exit_code':r.returncode,'stdout':r.stdout,'stderr':r.stderr,'native_spell_rows':len(facts['spells']),'source_functions':['AllowsEagleSpell','HealingSpell','PureHot','EagleSoakRole','EagleNeedsDirectHeal','Goal','HealPriorityTarget']},indent=2))
print(r.stdout,r.stderr);raise SystemExit(r.returncode)
