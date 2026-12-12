#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>
using uint8=uint8_t; using uint32=uint32_t;
enum SpellEffectIndex {EFFECT_INDEX_0, EFFECT_INDEX_1, EFFECT_INDEX_2, MAX_EFFECT_INDEX};
enum {TYPEID_UNIT,TYPEID_PLAYER,TARGET_UNIT_ENEMY=6,
    TARGET_ENUM_UNITS_ENEMY_IN_CONE_24=24,TARGET_ENUM_UNITS_ENEMY_IN_CONE_54=54,
    SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING=1};
struct SpellEntry {
    uint32 Id=15284,rangeIndex=2;
    std::array<char const*,16> SpellName{{"Cleave"}};
    uint32 Effect[3]{31,0,0},EffectImplicitTargetA[3]{6,0,0},EffectImplicitTargetB[3]{};
    uint32 EffectChainTarget[3]{3,0,0},EffectRadiusIndex[3]{};
    bool frontal=true;
    bool HasAttribute(int)const{return frontal;}
};
bool IsSpellEffectDamage(SpellEntry const& s,SpellEffectIndex i){return s.Effect[i]==31||s.Effect[i]==2;}
struct SpellRangeEntry{float maxRange=5;};struct SpellRadiusEntry{float radius=12;};
struct RangeStore{SpellRangeEntry range;SpellRangeEntry const* LookupEntry(uint32 id){return id==2?&range:nullptr;}}sSpellRangeStore;
struct RadiusStore{SpellRadiusEntry radius;SpellRadiusEntry const* LookupEntry(uint32 id){return id==1?&radius:nullptr;}}sSpellRadiusStore;
float GetSpellMaxRange(SpellRangeEntry const* r){return r?r->maxRange:0;}
float GetSpellRadius(SpellRadiusEntry const* r){return r?r->radius:0;}
struct SpellStore{std::map<uint32,SpellEntry> spells;
    template<class T>T const* LookupEntry(uint32 id){auto it=spells.find(id);return it==spells.end()?nullptr:&it->second;}}sSpellTemplate;
struct ObjectGuid{uint32 id=0;uint32 GetEntry()const{return id;}bool operator==(ObjectGuid const& other)const{return id==other.id;}};
struct Player;
struct Unit{
    uint32 map=555,instance=1,entry=123,guid=1,type=TYPEID_UNIT;
    bool alive=true,combat=true,attackable=true,melee=true,tank=false;
    float x=0,y=0,z=0,orientation=0,reach=1.5f;Unit* victim=nullptr;Player* owner=nullptr;
    uint32 GetMapId()const{return map;}uint32 GetEntry()const{return entry;}uint32 GetTypeId()const{return type;}
    ObjectGuid GetObjectGuid()const{return {guid};}Player* GetBeneficiaryPlayer(){return owner;}
    bool IsInMap(Unit* other){return map==other->map&&instance==other->instance;}
    bool IsAlive()const{return alive;}bool IsInCombat()const{return combat;}bool IsInWorld()const{return true;}
    Unit* GetVictim(){return victim;}float GetCombatReach()const{return reach;}
    float GetCombinedCombatReach(Unit*,bool)const{return 5;}
    float GetPositionX()const{return x;}float GetPositionY()const{return y;}float GetPositionZ()const{return z;}
    float GetOrientation()const{return orientation;}char const* GetName()const{return "observer";}
    bool CanAttackSpell(Unit* enemy){return enemy->attackable;}
};
struct Player:Unit{Player(){type=TYPEID_PLAYER;}};
struct PlayerbotAI{static bool IsTank(Player* bot){return bot->tank;}bool IsMelee(Player*){return true;}void* GetAiObjectContext(){return nullptr;}};
using AiObjectContext=void;
struct Logger{template<class...T>void outString(char const*,T...){}template<class...T>void outError(char const*,T...) {}}sLog;
struct Field{uint32 v=0;uint32 GetUInt32(){return v;}};
using Row=std::array<Field,3>;
struct Rows{std::vector<Row> rows;size_t cursor=0;Field* Fetch(){return rows[cursor].data();}bool NextRow(){return ++cursor<rows.size();}};
struct Database{
    std::map<std::tuple<uint32,uint32,uint32>,bool> records;uint32 writes=0;
    std::unique_ptr<Rows> Query(char const*){
        if(records.empty())return nullptr;
        auto out=std::make_unique<Rows>();
        for(auto const& record:records){auto const [map,entry,spell]=record.first;out->rows.push_back({Field{map},Field{entry},Field{spell}});}return out;}
    void PExecute(char const* sql,uint32 map,uint32 entry,uint32 spell){
        assert(std::string(sql).find("INSERT IGNORE")!=std::string::npos);
        ++writes;records.emplace(std::make_tuple(map,entry,spell),true);}
}CharacterDatabase;
namespace hazard{
enum class HazardKind:uint8{GroundAoe,FrontCone,SelfAuraAoe};
enum{DODGE_MELEE=2,DODGE_RANGED=4,DODGE_HEALER=8};
constexpr float HAZARD_MARGIN=1;
struct Hazard{HazardKind kind=HazardKind::GroundAoe;ObjectGuid source;uint32 spell=0;
    float x=0,y=0,z=0,radius=0;uint8 dodgeRoles=0;uint32 expiresAt=0;int warning=0;};
uint8 KindBit(HazardKind kind){return 1u<<uint8(kind);}float Reach(Hazard const& h){return h.radius;}
bool FrontConeHazard(Player*,Unit*,Hazard&);
}
@LEARNER@
namespace hazard{
namespace nightbane{bool Active(Player*){return true;}}
namespace vexallus{constexpr uint32 MapId=585,PureEnergy=24745;}
namespace ai{struct PossibleAttackTargetsValue{static bool IsMeleeAttacker(Unit* enemy,bool){return enemy->melee;}};
    namespace cleave=::ai::cleave;}
@FRONT@
@BLOCKS@
}
struct WorldPosition{
    uint32 map=0;float x=0,y=0,z=0;WorldPosition()=default;
    WorldPosition(uint32 m,float a,float b,float c):map(m),x(a),y(b),z(c){}
    float getX()const{return x;}float getY()const{return y;}float getZ()const{return z;}
};
namespace ai{
struct Hazard{
    bool IsValid(PlayerbotAI*){return false;}bool GetPosition(PlayerbotAI*,WorldPosition&){return false;}
    float GetCenterRadius(Player*){return 0;}hazard::HazardKind GetKind(){return hazard::HazardKind::GroundAoe;}
    ObjectGuid GetGuid(){return {};}uint32 GetSpell(){return 0;}float GetRadius(){return 0;}
    int GetWarning(){return 0;}uint8 GetDodgeRoles(){return 0;}
};
struct HazardPosition{WorldPosition first;float second=0;hazard::Hazard info;};
namespace shareddamage{bool IsExclusionAura(uint32,uint32,uint32){return false;}}
struct HazardsValue{Player* bot;PlayerbotAI* ai;std::list<HazardPosition> Calculate();};
std::list<Hazard> stored;
#define AI_VALUE(type,name) stored
#define SET_AI_VALUE(type,name,value) stored=value
}
std::vector<Unit*> cellUnits;unsigned gridQueries=0;
namespace hazard{
uint32 BuildHazards(Player* bot,std::list<Hazard>& out,uint8 kinds){
    assert(kinds==KindBit(HazardKind::FrontCone));++gridQueries;
    for(Unit* enemy:cellUnits){Hazard front;if(FrontConeHazard(bot,enemy,front))out.push_back(front);}return out.size();}
}
namespace ai{
@SNAPSHOT@
}
unsigned checks=0;
void Check(bool value,char const* label){++checks;if(!value){std::cerr<<"FAIL "<<label<<'\n';std::abort();}}
void Reset(){ai::cleave::learned.clear();CharacterDatabase.records.clear();CharacterDatabase.writes=0;cellUnits.clear();gridQueries=0;}
int main(){
    SpellEntry spell;sSpellTemplate.spells[spell.Id]=spell;
    Player bot,person;Unit enemy;person.guid=99;bot.guid=100;
    Check(ai::cleave::IsCleaveSpell(&spell),"native melee-chain cleave");
    Check(!ai::cleave::IsCleaveSpell(nullptr),"no fatal spell is not evidence");
    SpellEntry other=spell;other.SpellName[0]="Shadow Cleave";
    Check(ai::cleave::IsCleaveSpell(&other),"named cleave variant");
    other.SpellName[0]="CLEAVE";Check(ai::cleave::IsCleaveSpell(&other),"case independent");
    other.SpellName[0]=nullptr;other.SpellName[4]="顺劈斩";
    Check(ai::cleave::IsCleaveSpell(&other),"localized spell");
    other=spell;other.SpellName[0]="Cleave Armor";other.Effect[0]=6;
    Check(!ai::cleave::IsCleaveSpell(&other),"armor debuff does not teach");
    other=spell;other.frontal=false;other.EffectImplicitTargetA[0]=22;other.EffectImplicitTargetB[0]=7;
    Check(!ai::cleave::IsCleaveSpell(&other),"same-name full circle is not frontal");
    other=spell;other.SpellName[0]="Chain Lightning";
    Check(!ai::cleave::IsCleaveSpell(&other),"other chain damage is not cleave");
    other=spell;other.EffectChainTarget[0]=1;Check(!ai::cleave::IsCleaveSpell(&other),"single-target damage");
    other.frontal=false;other.EffectImplicitTargetA[0]=24;other.EffectRadiusIndex[0]=1;
    Check(ai::cleave::IsCleaveSpell(&other),"actual cone damage qualifies");
    Reset();hazard::Hazard front;
    Check(!ai::cleave::HasSources(555),"no learning before death");
    Check(hazard::FrontConeHazard(&bot,&enemy,front)&&front.spell==0&&front.radius==6,"unlearned default retained");
    ai::cleave::ObserveDeath(&enemy,&person,nullptr);
    ai::cleave::ObserveDeath(&enemy,&enemy,&spell);
    enemy.owner=&person;ai::cleave::ObserveDeath(&enemy,&bot,&spell);enemy.owner=nullptr;
    enemy.type=TYPEID_PLAYER;ai::cleave::ObserveDeath(&enemy,&person,&spell);enemy.type=TYPEID_UNIT;
    person.instance=2;ai::cleave::ObserveDeath(&enemy,&person,&spell);person.instance=1;
    Check(CharacterDatabase.writes==0,"swings, pets, players, nonplayers and other instances rejected");
    ai::cleave::ObserveDeath(&enemy,&person,&spell);
    Check(CharacterDatabase.writes==1&&ai::cleave::HasSources(555),"human death teaches immediately");
    for(int i=0;i<20;++i)ai::cleave::ObserveDeath(&enemy,&bot,&spell);
    Check(CharacterDatabase.writes==1,"later bot deaths deduplicate");
    Check(hazard::FrontConeHazard(&bot,&enemy,front)&&front.spell==15284&&front.radius==9,"learned spell extends native envelope");
    Check(hazard::FrontConeBlocks(&bot,front,&enemy,7,0),"danger beyond ordinary melee reach");
    Check(!hazard::FrontConeBlocks(&bot,front,&enemy,-7,0),"rear safe");
    Check(!hazard::FrontConeBlocks(&bot,front,&enemy,0,7),"side safe");
    Check(!hazard::FrontConeBlocks(&bot,front,&enemy,10,0),"outside reach safe");
    enemy.orientation=float(M_PI);
    Check(hazard::FrontConeBlocks(&bot,front,&enemy,-7,0),"live facing overrides cached snapshot");
    enemy.orientation=0;enemy.x=10;
    Check(hazard::FrontConeBlocks(&bot,front,&enemy,17,0),"live source position overrides snapshot");
    enemy.x=0;enemy.alive=false;Check(!hazard::FrontConeBlocks(&bot,front,&enemy,7,0),"dead source releases snapshot");
    enemy.alive=true;enemy.combat=false;Check(!hazard::FrontConeBlocks(&bot,front,&enemy,7,0),"combat end releases snapshot");enemy.combat=true;
    bot.tank=true;Check(!hazard::FrontConeHazard(&bot,&enemy,front),"tank exempt");bot.tank=false;
    enemy.victim=&bot;Check(!hazard::FrontConeHazard(&bot,&enemy,front),"pursued player retains receiving-tank escape policy");enemy.victim=nullptr;
    enemy.melee=false;Check(hazard::FrontConeHazard(&bot,&enemy,front),"observed cleave beats default ranged classification");enemy.melee=true;
    enemy.entry=124;Check(!ai::cleave::Apply(&bot,&enemy,front),"other creature template not learned");enemy.entry=123;
    enemy.map=bot.map=person.map=0;Check(!ai::cleave::HasSources(0),"map-zero not a wildcard");
    ai::cleave::ObserveDeath(&enemy,&bot,&spell);Check(ai::cleave::HasSources(0),"bot death teaches Eastern Kingdoms");
    Check(CharacterDatabase.writes==2,"map keyed separately");
    enemy.instance=bot.instance=7;Check(hazard::FrontConeHazard(&bot,&enemy,front),"same template reused in later instance");
    ai::cleave::learned.clear();ai::cleave::Load();
    Check(ai::cleave::HasSources(0)&&ai::cleave::HasSources(555),"restart load retains both exact maps");
    Check(CharacterDatabase.writes==2,"startup does not rewrite observations");
    spell.Id=40504;sSpellTemplate.spells[spell.Id]=spell;ai::cleave::ObserveDeath(&enemy,&bot,&spell);
    Check(CharacterDatabase.writes==3,"second lethal spell retained");
    PlayerbotAI brain;ai::HazardsValue value{&bot,&brain};Unit unlearned=enemy;unlearned.entry=999;unlearned.guid=2;
    cellUnits={&enemy,&unlearned};
    auto snapshot=value.Calculate();Check(snapshot.size()==1&&snapshot.front().info.spell,"learned fronts join ordinary hazard snapshot");
    Check(snapshot.front().info.dodgeRoles==14,"snapshot covers melee, ranged and healers");
    bot.tank=true;Check(value.Calculate().empty(),"tank snapshot has no frontal avoidance");bot.tank=false;
    bot.map=enemy.map=111;unsigned queries=gridQueries;Check(value.Calculate().empty()&&gridQueries==queries,"no grid scan on maps without learning");
    Reset();enemy.map=person.map=555;enemy.instance=person.instance=1;
    std::vector<std::thread> threads;
    for(int i=0;i<8;++i)threads.emplace_back([&]{ai::cleave::ObserveDeath(&enemy,&person,&spell);});
    for(auto& t:threads)t.join();
    Check(CharacterDatabase.writes==1,"concurrent deaths write once per source/spell");
    std::cout<<"PASS "<<checks<<" production cleave learning/snapshot checks; SQL and world/grid APIs are doubles\n";
}
