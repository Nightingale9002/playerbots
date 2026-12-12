#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>
using uint8=std::uint8_t; using uint32=std::uint32_t;
constexpr uint32 EQUIPMENT_SLOT_START=0,EQUIPMENT_SLOT_END=5,EQUIPMENT_SLOT_BODY=3,EQUIPMENT_SLOT_TABARD=4;
constexpr uint32 MAX_GEM_SOCKETS=3,SOCKET_COLOR_META=1,INVENTORY_SLOT_BAG_0=0,ITEM_FLAG_UNIQUE_EQUIPPABLE=0x80000;
constexpr unsigned ITEM_CHANGED=1,EQUIP_ERR_OK=0;
enum EnchantmentSlot {SOCK_ENCHANTMENT_SLOT=0,BONUS_ENCHANTMENT_SLOT=3};
struct SpellItemEnchantmentConditionEntry {uint8 Color[5]{},Comparator[5]{},CompareColor[5]{};uint32 Value[5]{};};
struct SpellItemEnchantmentEntry {uint32 GemID=0,EnchantmentCondition=0;};
struct GemPropertiesEntry {uint32 spellitemenchantement=0,color=0;};
template<class T> struct Store {std::map<unsigned,T> data;T const* LookupEntry(unsigned id)const{auto p=data.find(id);return p==data.end()?nullptr:&p->second;}};
Store<SpellItemEnchantmentEntry> sSpellItemEnchantmentStore;
Store<SpellItemEnchantmentConditionEntry> sSpellItemEnchantmentConditionStore;
Store<GemPropertiesEntry> sGemPropertiesStore;
struct ItemPrototype {uint32 GemProperties=0,Flags=0,socketBonus=0;struct {uint32 Color=0;} Socket[3];};
struct ObjectMgr {static std::map<unsigned,ItemPrototype> items;static ItemPrototype const* GetItemPrototype(unsigned id){auto i=items.find(id);return i==items.end()?nullptr:&i->second;}};
std::map<unsigned,ItemPrototype> ObjectMgr::items;
struct Item {
 uint32 entry=0;bool broken=false;std::array<unsigned,4> enchant{};unsigned changes=0;
 uint32 GetEntry()const{return entry;}bool IsBroken()const{return broken;}
 ItemPrototype const* GetProto()const{return ObjectMgr::GetItemPrototype(entry);}
 uint32 GetEnchantmentId(EnchantmentSlot i)const{return enchant[i];}
 void SetEnchantment(EnchantmentSlot i,uint32 value,unsigned,unsigned,unsigned){enchant[i]=value;}
 void SetState(unsigned,void*){++changes;}
 bool GemsFitSockets()const{
  for(unsigned i=0;i<3;++i)if(GetProto()->Socket[i].Color){auto e=sSpellItemEnchantmentStore.LookupEntry(enchant[i]);
   auto p=e?ObjectMgr::GetItemPrototype(e->GemID):nullptr;auto g=p?sGemPropertiesStore.LookupEntry(p->GemProperties):nullptr;
   if(!g || !(g->color&GetProto()->Socket[i].Color))return false;
  }return true;
 }
};
struct Player {
 std::array<Item,3> items;bool canUse=true;unsigned togglesOff=0,togglesOn=0,removes=0,adds=0;
 Item* GetItemByPos(unsigned,unsigned slot){return slot<items.size()?&items[slot]:nullptr;}
 unsigned CanUseItem(ItemPrototype const*)const{return canUse?0:1;}
 void ToggleMetaGemsActive(unsigned,bool active){active?++togglesOn:++togglesOff;}
 void ApplyEnchantment(Item*,EnchantmentSlot,bool apply){apply?++adds:++removes;}
 unsigned GetObjectGuid()const{return 1;}char const* GetName()const{return "fixture";}
};
namespace playerbot {
struct Loadout {unsigned items[5]{100,101,102,0,0};unsigned gems[5][3]{{10,0,0},{20,0,0},{20,0,0}};unsigned gemRevision=1;};
std::optional<Loadout> desired=Loadout{};
std::optional<Loadout> FindFixedGearGemLoadout(Player*,unsigned){return desired;}
}
struct Log {template<class...T>void outString(char const*,T...){}template<class...T>void outError(char const*,T...){}}sLog;
using GemColorCounts=std::array<uint8,4>;
using GemPlan=std::map<std::pair<uint8,uint8>,uint32>;
@CONDITION@
@HELPERS@
unsigned Apply(Player* bot,GemPlan const& planned,bool legacy=false){
 unsigned cls=8,specId=24;bool gemLog=false,onlyEmpty=true;
 std::vector<uint8> ordinarySlots{1,2},metaSlots{0};
 auto chooseFallback=[&](Item*,uint8,uint8,bool meta)->uint32{
  if(!legacy)return 0;
  if(!meta)return 20;
  return bot->items[1].enchant[0]==20&&bot->items[2].enchant[0]==20?10:0;
 };
@APPLY@
unsigned checks=0;
void Check(bool ok,char const* reason){++checks;if(!ok){std::fprintf(stderr,"FAIL %u %s\n",checks,reason);std::abort();}}
int main(){
 for(unsigned id:{100u,101u,102u})ObjectMgr::items[id]=ItemPrototype{};
 ObjectMgr::items[100].Socket[0].Color=1;
 for(unsigned id:{101u,102u}){ObjectMgr::items[id].Socket[0].Color=8;ObjectMgr::items[id].socketBonus=30;}
 for(auto pair:{std::pair<unsigned,unsigned>{200,1},{201,8},{202,2}}){ObjectMgr::items[pair.first].GemProperties=pair.first;sGemPropertiesStore.data[pair.first]={pair.first==200?10u:pair.first==201?20u:21u,pair.second};}
 sSpellItemEnchantmentStore.data[10]={200,1};sSpellItemEnchantmentStore.data[20]={201,0};sSpellItemEnchantmentStore.data[21]={202,0};
 auto& requirement=sSpellItemEnchantmentConditionStore.data[1];requirement.Color[0]=4;requirement.Comparator[0]=5;requirement.Value[0]=2;
 Player bot;for(unsigned i=0;i<3;++i){bot.items[i].entry=100+i;bot.items[i].enchant[0]=21;}
 auto plan=FixedGemPlan(&bot,24);Check(bool(plan)&&plan->size()==3,"complete matching gear activates meta with two blue gems");
 bot.items[1].entry=102;Check(!FixedGemPlan(&bot,24),"stale item binding rejected before changing gems");bot.items[1].entry=101;
 playerbot::desired->gems[2][0]=21;Check(!FixedGemPlan(&bot,24),"inactive meta rejected using whole planned colors");playerbot::desired->gems[2][0]=20;
 bot.canUse=false;Check(!FixedGemPlan(&bot,24),"unusable gem rejected");bot.canUse=true;
 ObjectMgr::items[201].Flags=ITEM_FLAG_UNIQUE_EQUIPPABLE;Check(!FixedGemPlan(&bot,24),"duplicate unique gems rejected");ObjectMgr::items[201].Flags=0;
 playerbot::desired->gems[0][0]=20;Check(!FixedGemPlan(&bot,24),"ordinary gem in meta slot rejected");playerbot::desired->gems[0][0]=10;
 bot.items[1].broken=true;Check(!FixedGemPlan(&bot,24),"broken socket-bearing item cannot invalidate planned color assumption");bot.items[1].broken=false;
 Check(Apply(&bot,*plan)>0,"nonempty wrong gems replaced");
 Check(bot.items[0].enchant[0]==10&&bot.items[1].enchant[0]==20&&bot.items[2].enchant[0]==20,"full target plan applied");
 Check(bot.items[1].enchant[3]==30&&bot.items[2].enchant[3]==30,"exact native socket bonuses applied");
 Check(bot.togglesOff==1&&bot.togglesOn==1,"conditional effects toggled once around all color changes");
 unsigned const before=bot.adds+bot.removes;Check(Apply(&bot,*plan)==0,"same plan is idempotent");Check(bot.adds+bot.removes==before,"unchanged plan applies no stat effects twice");
 bot.items[1].enchant[3]=0;Check(Apply(&bot,*plan)==1&&bot.items[1].enchant[3]==30,"missing bonus repaired even when gem colors do not change");
 playerbot::desired.reset();Check(!FixedGemPlan(&bot,24),"missing table plan keeps legacy path available");
 for(auto& item:bot.items)item.enchant={};
 Check(Apply(&bot,{},true)>0&&bot.items[0].enchant[0]==10,"legacy empty sockets select meta after ordinary colors have been applied");
 std::printf("PASS %u checks; production plan validation and enchant application; inventory/effects are doubles\n",checks);
}
