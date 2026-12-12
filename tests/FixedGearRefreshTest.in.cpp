#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <optional>
#include <string>
using uint8=std::uint8_t;using uint32=std::uint32_t;using int32=std::int32_t;
constexpr unsigned EQUIPMENT_SLOT_END=4,EQUIPMENT_SLOT_BODY=2,EQUIPMENT_SLOT_TABARD=3;
constexpr unsigned MAX_GEM_SOCKETS=3,INVENTORY_SLOT_BAG_0=0,DEFAULT_MAX_LEVEL=70;
enum EnchantmentSlot {SOCK_ENCHANTMENT_SLOT=0};
struct ItemPrototype {struct {unsigned Color=0;} Socket[MAX_GEM_SOCKETS];};
struct Item {
 unsigned entry=0;bool broken=false;std::array<unsigned,MAX_GEM_SOCKETS> gems{11,0,0};ItemPrototype proto;
 Item(){proto.Socket[0].Color=1;}
 unsigned GetEntry()const{return entry;}bool IsBroken()const{return broken;}
 unsigned GetEnchantmentId(EnchantmentSlot slot)const{return gems[unsigned(slot)];}
 ItemPrototype const* GetProto()const{return &proto;}
};
struct Player {
 unsigned guid=42,level=70,phase=0,tab=2,saves=0,metadataWrites=0;
 bool fixed=true,alive=true,combat=false,taxi=false,teleport=false,casting=false,quarantined=false,meta=true;
 bool canFill=true,transactionFails=false,talentsChanged=false;
 std::array<Item,2> items;
 Player(){items[0].entry=100;items[1].entry=200;}
 unsigned GetGUIDLow()const{return guid;}unsigned GetLevel()const{return level;}
 bool IsAlive()const{return alive;}bool IsInCombat()const{return combat;}
 bool IsTaxiFlying()const{return taxi;}bool IsBeingTeleported()const{return teleport;}
 bool IsNonMeleeSpellCasted(bool)const{return casting;}
 Item* GetItemByPos(unsigned,unsigned slot){return slot<items.size()?&items[slot]:nullptr;}
 void SaveToDB(){++saves;}
};
struct Manager {
 unsigned GetValue(Player* p,std::string const& key){return key=="specQuarantine"?p->quarantined:p->meta;}
 void SetValue(Player* p,std::string const&,unsigned value,std::string const&,int){p->meta=value;++p->metadataWrites;}
} sRandomPlayerbotMgr;
unsigned gemCalls=0,transactions=0,replans=0,scopes=0,weight=1;
struct RandomItemMgr {
 struct SpecScope {SpecScope(Player*,unsigned){++scopes;}};
 unsigned GetSpecId(unsigned,char const*){return weight;}
} sRandomItemMgr;
struct BotSpecialization {unsigned classId=8;char const* gearName="mage";} profile;
struct FixedGearLoadout {std::array<int,4> items{100,200,0,0};unsigned gemRevision=0;};
std::map<unsigned,FixedGearLoadout> loadouts{{2,{}},{3,{{300,400,0,0}}}};
bool UsesFixedBotGear(Player* p){return p->fixed;}
uint8 FixedBotGearPhase(Player* p){return p->phase;}
uint8 FixedEquipmentTab(Player* p,BotSpecialization const&){return p->tab;}
BotSpecialization const* GearSpecialization(Player*){return &profile;}
bool SyncRogueExposeTalents(Player* p,std::string&,bool& changed){changed=p->talentsChanged;return true;}
std::optional<FixedGearLoadout> FindFixedGearLoadout(unsigned,unsigned,unsigned tab){
 auto found=loadouts.find(tab);if(found==loadouts.end())return {};return found->second;
}
struct PlayerbotFactory {
 static unsigned FillGems(Player* p,bool,bool meta){
  ++gemCalls;replans+=meta;unsigned changed=0;
  if(p->canFill)for(auto& item:p->items)if(!item.broken&&!item.gems[0]){item.gems[0]=11;++changed;}
  return changed;
 }
};
struct SpecializationTransaction {
 Player* p;SpecializationTransaction(Player* p,BotSpecialization const&,unsigned,char const*):p(p){}
 bool RunGear(std::string& error){
  ++transactions;if(p->transactionFails){error="transaction rejected";return false;}
  for(unsigned i=0;i<p->items.size();++i){p->items[i].entry=loadouts.at(p->tab).items[i];p->items[i].gems[0]=11;}
  ++p->saves;return true;
 }
};
@PRODUCTION@
unsigned checks=0;
void Check(bool ok,char const* reason){++checks;if(!ok){std::fprintf(stderr,"FAIL %u %s\n",checks,reason);std::abort();}}
int main(){
 Player bot;std::string error;
 Check(!UpdateFixedBotGear(&bot,error)&&error.empty(),"first matching equipment validates gems");
 Check(gemCalls==1&&transactions==0,"first validation only");
 for(unsigned i=0;i<100;++i)Check(!UpdateFixedBotGear(&bot,error)&&error.empty(),"unchanged refresh");
 Check(gemCalls==1&&transactions==0&&bot.saves==0&&bot.metadataWrites==0&&scopes==1,"100 unchanged refreshes do no gem planning, transaction or database save");
 bot.phase=1;UpdateFixedBotGear(&bot,error);Check(gemCalls==2,"phase change revalidates even with same items");
 UpdateFixedBotGear(&bot,error);Check(gemCalls==2,"unchanged phase reused");
 bot.items[0].gems[0]=22;UpdateFixedBotGear(&bot,error);Check(gemCalls==3,"nonempty socket change invalidates refresh cache");
 UpdateFixedBotGear(&bot,error);Check(gemCalls==3,"unchanged socket reused");
 bot.items[0].gems[0]=0;Check(UpdateFixedBotGear(&bot,error),"empty socket filled");
 unsigned calls=gemCalls;UpdateFixedBotGear(&bot,error);Check(gemCalls==calls,"cache records post-fill equipment");
 bot.meta=false;UpdateFixedBotGear(&bot,error);Check(replans==1&&bot.metadataWrites==1,"meta plan invalidates cache");
 calls=gemCalls;UpdateFixedBotGear(&bot,error);Check(gemCalls==calls,"meta plan only once");
 bot.tab=3;Check(UpdateFixedBotGear(&bot,error)&&transactions==1&&bot.items[0].entry==300,"new locked duty selects new gear");
 UpdateFixedBotGear(&bot,error);calls=gemCalls;
 for(unsigned i=0;i<20;++i)UpdateFixedBotGear(&bot,error);
 Check(gemCalls==calls&&transactions==1,"new role settles and reuses refresh");
 bot.tab=2;Check(UpdateFixedBotGear(&bot,error)&&transactions==2&&bot.items[0].entry==100,"next Boss restores ordinary set");
 UpdateFixedBotGear(&bot,error);bot.items[0].gems[0]=0;bot.items[0].broken=true;
 UpdateFixedBotGear(&bot,error);calls=gemCalls;UpdateFixedBotGear(&bot,error);
 Check(gemCalls==calls,"unchanged broken item requires no gem work");
 bot.items[0].broken=false;Check(UpdateFixedBotGear(&bot,error)&&gemCalls==calls+1,"repair rechecks and fills sockets");
 bot.items[0].gems[0]=0;bot.canFill=false;calls=gemCalls;
 UpdateFixedBotGear(&bot,error);UpdateFixedBotGear(&bot,error);
 Check(gemCalls==calls+2,"unfinished socket work retains retry behavior");
 bot.canFill=true;UpdateFixedBotGear(&bot,error);calls=gemCalls;
 bot.combat=true;Check(!UpdateFixedBotGear(&bot,error)&&!error.empty()&&gemCalls==calls,"combat gate precedes refresh cache");bot.combat=false;
 weight=0;Check(!UpdateFixedBotGear(&bot,error)&&!error.empty(),"missing weight remains an error");weight=1;
 loadouts[2].items[0]=500;Check(UpdateFixedBotGear(&bot,error)&&bot.items[0].entry==500,"changed target loadout cannot reuse old refresh");
 UpdateFixedBotGear(&bot,error);calls=gemCalls;
 loadouts[2].gemRevision=1234;UpdateFixedBotGear(&bot,error);
 Check(gemCalls==calls+1,"changed gem plan revalidates unchanged equipment and existing nonempty sockets");
 calls=gemCalls;UpdateFixedBotGear(&bot,error);Check(gemCalls==calls,"unchanged gem plan settles");
 std::printf("PASS %u fixed-gear refresh checks; 100 unchanged requests: gem_plans=0 transactions=0 saves=0; inventory/gem execution are doubles\n",checks);
}
