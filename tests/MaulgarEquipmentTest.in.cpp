#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>
using uint8 = unsigned char;
constexpr unsigned CLASS_MAGE=8, CLASS_DRUID=11;
enum Role { Damage, Tank };
struct BotSpecialization { unsigned classId=CLASS_MAGE; uint8 talentTab=1; Role role=Damage; };
struct Creature
{
    unsigned entry=18832; bool world=true, alive=true, sameMap=true;
    unsigned GetEntry() const { return entry; }
    bool IsInWorld() const { return world; }
    bool IsAlive() const { return alive; }
    template<class T> bool IsInMap(T*) const { return sameMap; }
};
struct Objects : std::map<unsigned, Creature*>
{
    template<class T> auto begin() { return std::map<unsigned, Creature*>::begin(); }
    template<class T> auto end() { return std::map<unsigned, Creature*>::end(); }
};
struct Map { Objects objects; Objects& GetObjectsStore() { return objects; } };
struct Player
{
    unsigned guid=42, mapId=565; uint8 phase=0; bool world=true, grouped=true; Map map;
    unsigned GetGUIDLow() const { return guid; }
    unsigned GetMapId() const { return mapId; }
    bool IsInWorld() const { return world; }
    Player* GetGroup() { return grouped ? this : nullptr; }
    Map* GetMap() { return &map; }
};
uint8 FixedBotGearPhase(Player* p) { return p->phase; }
namespace ai::encountergroup
{
    struct Plan { std::map<unsigned, unsigned> owners; };
    Plan duties; bool locked=true;
    bool ReadyPlan(Player*, Plan& plan) { if(!locked)return false; plan=duties; return true; }
}
// INSERT_PRODUCTION
unsigned checks=0;
void Check(bool value) { ++checks; if(!value) { std::fprintf(stderr,"failed equipment check %u\n",checks); std::abort(); } }
int main()
{
    Player mage; Creature krosh; BotSpecialization spec;
    mage.map.objects.emplace(1,&krosh);
    auto& duties=ai::encountergroup::duties;
    duties.owners[18832]=mage.guid;
    // The lock already represents the full raid, including human members and
    // flexible DPS composition. Equipment must honor it without rebuilding it.
    Check(FixedEquipmentTab(&mage,spec)==3);
    duties.owners[18832]=77; Check(FixedEquipmentTab(&mage,spec)==spec.talentTab);
    mage.guid=77; Check(FixedEquipmentTab(&mage,spec)==3);
    spec.talentTab=2; Check(FixedEquipmentTab(&mage,spec)==3); Check(spec.talentTab==2);
    ai::encountergroup::locked=false; Check(FixedEquipmentTab(&mage,spec)==2);
    ai::encountergroup::locked=true; duties.owners.erase(18832); Check(FixedEquipmentTab(&mage,spec)==2);
    duties.owners[18832]=77; duties.owners[19044]=99; Check(FixedEquipmentTab(&mage,spec)==2);
    duties.owners.erase(19044);
    krosh.alive=false; Check(FixedEquipmentTab(&mage,spec)==2); krosh.alive=true;
    krosh.world=false; Check(FixedEquipmentTab(&mage,spec)==2); krosh.world=true;
    krosh.sameMap=false; Check(FixedEquipmentTab(&mage,spec)==2); krosh.sameMap=true;
    krosh.entry=18831; Check(FixedEquipmentTab(&mage,spec)==2); krosh.entry=18832;
    mage.map.objects.clear(); Check(FixedEquipmentTab(&mage,spec)==2); mage.map.objects.emplace(1,&krosh);
    mage.mapId=530; Check(FixedEquipmentTab(&mage,spec)==2); mage.mapId=565;
    mage.world=false; Check(FixedEquipmentTab(&mage,spec)==2); mage.world=true;
    mage.grouped=false; Check(FixedEquipmentTab(&mage,spec)==2); mage.grouped=true;
    mage.phase=1; Check(FixedEquipmentTab(&mage,spec)==2); mage.phase=0;
    spec.classId=CLASS_DRUID; spec.role=Tank; Check(FixedEquipmentTab(&mage,spec)==3);
    spec.role=Damage; Check(FixedEquipmentTab(&mage,spec)==2);
    std::printf("PASS %u equipment checks: locked Krosh owner, reassignment, stale duties, live boss, Gruul restore, unchanged talents\n",checks);
}
