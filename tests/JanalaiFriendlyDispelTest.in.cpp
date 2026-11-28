#include <cstdint>
#include <iostream>
using uint32 = uint32_t;
using uint8 = uint8_t;
enum { TYPEID_PLAYER = 4, TYPEID_UNIT = 3, MAX_EFFECT_INDEX = 3,
       SPELL_EFFECT_DISPEL = 38, TYPE_JANALAI = 1, IN_PROGRESS = 1 };
struct SpellEntry { uint32 Id = 0, Effect[3]{}; };
struct Item {};
struct Group {};
struct PlayerbotAI {};
struct InstanceData { virtual ~InstanceData() = default; };
struct instance_zulaman : InstanceData {
    bool active = true;
    uint32 GetData(uint32) { return active ? IN_PROGRESS : 0; }
};
struct Map {
    InstanceData* instance = nullptr;
    InstanceData* GetInstanceData() { return instance; }
};
struct Unit {
    int type = TYPEID_UNIT;
    bool friendly = true;
    int GetTypeId() { return type; }
};
struct Player : Unit {
    Player() { type = TYPEID_PLAYER; }
    bool world = true, combat = true;
    uint32 mapId = 568, cls = 2;
    Group* group = nullptr;
    Map* map = nullptr;
    PlayerbotAI* ai = nullptr;
    bool IsInWorld() { return world; }
    bool IsInCombat() { return combat; }
    bool IsFriend(Unit* target) { return target == this || target->friendly; }
    uint32 GetMapId() { return mapId; }
    Group* GetGroup() { return group; }
    Map* GetMap() { return map; }
    PlayerbotAI* GetPlayerbotAI() { return ai; }
};
namespace ai::janalai {
    // REAL_JANALAI_POLICY
}
namespace ai::targetadmission {
    bool manual = false;
    bool AllowsAoePrimary(Player*, SpellEntry const*, Unit*) { return true; }
    bool IsManualOpening(Player*, Unit*, SpellEntry const*, Unit*) { return manual; }
    bool AllowsVexallusSpell(Player*, Unit*, SpellEntry const*, Unit*, uint8) { return true; }
    bool AssignedControl(Player*, Unit*, SpellEntry const*, Unit*) { return false; }
    bool CanPrecastBanish(Player*, Unit*, SpellEntry const*, Unit*) { return false; }
}
namespace ai::vexallus { bool AllowsHealing(Player*, Unit*) { return true; } }
namespace ai::PossibleAttackTargetsValue { bool AllowsTarget(Unit*, Player*) { return true; } }
namespace ai::spelladmission { bool CanAffect(Player*, SpellEntry const*, Unit*) { return true; } }
bool IsPositiveSpell(SpellEntry const*, Player*, Unit*) { return true; }
namespace ai::bossburst {
    bool OffensiveSpell(SpellEntry const*, bool) { return false; }
    int ForEncounter(Player*) { return 0; }
    bool Allows(int, bool) { return true; }
    // REAL_CAST_GATE
}
unsigned checks = 0, failures = 0;
void check(bool passed, char const* name) {
    ++checks;
    if (!passed) { ++failures; std::cerr << "FAIL " << name << '\n'; }
}
struct Fixture {
    instance_zulaman instance;
    Map map;
    Group group;
    PlayerbotAI ai;
    Player bot;
    Unit friendly, enemy;
    SpellEntry cleanse, protection, heal;
    Fixture() {
        map.instance = &instance;
        bot.map = &map; bot.group = &group; bot.ai = &ai;
        enemy.friendly = false;
        cleanse.Id = 4987; protection.Id = 10278;
        // REPOSITORY_SPELL_EFFECTS
        ai::targetadmission::manual = false;
    }
};
int main() {
    using ai::janalai::AllowsFriendlyDispel;
    using ai::bossburst::AllowCast;
    for (uint32 cls : {2u, 5u, 7u, 11u}) {
        Fixture f;
        f.bot.cls = cls;
        check(!AllowsFriendlyDispel(&f.bot, &f.cleanse, &f.friendly),
              "all healer classes reject actual Cleanse effect on a friend in active Janalai");
        check(!AllowCast(&f.bot, &f.cleanse, nullptr, &f.friendly),
              "actual shared gate blocks friendly dispel before ordinary native startup");
        check(AllowsFriendlyDispel(&f.bot, &f.protection, &f.friendly)
              && AllowCast(&f.bot, &f.protection, nullptr, &f.friendly),
              "actual BoP aura effects remain admitted for every class fixture");
    }
    { Fixture f;
      check(!AllowCast(&f.bot, &f.cleanse, nullptr, &f.bot), "self-cleanse is a friendly dispel");
      check(AllowsFriendlyDispel(&f.bot, &f.cleanse, &f.enemy)
            && AllowCast(&f.bot, &f.cleanse, nullptr, &f.enemy), "enemy dispel keeps existing admission");
      check(AllowsFriendlyDispel(&f.bot, &f.heal, &f.friendly)
            && AllowCast(&f.bot, &f.heal, nullptr, &f.friendly), "ordinary healing without DISPEL effect remains admitted");
      check(AllowsFriendlyDispel(&f.bot, nullptr, &f.friendly)
            && AllowsFriendlyDispel(&f.bot, &f.cleanse, nullptr)
            && AllowsFriendlyDispel(nullptr, &f.cleanse, &f.friendly), "missing inputs inherit existing native validity gates");
      ai::targetadmission::manual = true;
      check(!AllowCast(&f.bot, &f.cleanse, nullptr, &f.friendly), "manual-opening route cannot bypass encounter dispel rule");
      Item item;
      check(!AllowCast(&f.bot, &f.cleanse, &item, &f.friendly), "item-assisted ordinary cast shares friendly-dispel admission");
    }
    for (unsigned effect : {0u, 1u, 2u}) {
        Fixture f;
        SpellEntry mixed;
        mixed.Effect[effect] = SPELL_EFFECT_DISPEL;
        check(!AllowsFriendlyDispel(&f.bot, &mixed, &f.friendly), "DISPEL is recognized in every effect slot");
    }
    for (int inactive : {0, 1, 2, 3, 4, 5}) {
        Fixture f;
        if (inactive == 0) f.instance.active = false;
        if (inactive == 1) f.bot.mapId = 532;
        if (inactive == 2) f.bot.combat = false;
        if (inactive == 3) f.bot.world = false;
        if (inactive == 4) f.bot.group = nullptr;
        if (inactive == 5) f.map.instance = nullptr;
        check(AllowsFriendlyDispel(&f.bot, &f.cleanse, &f.friendly)
              && AllowCast(&f.bot, &f.cleanse, nullptr, &f.friendly),
              "inactive encounter or other dungeon retains friendly dispel behavior");
    }
    { Fixture f; f.bot.ai = nullptr;
      check(AllowCast(&f.bot, &f.cleanse, nullptr, &f.friendly), "real player with no bot AI keeps native behavior");
      Unit creature;
      check(AllowCast(&creature, &f.cleanse, nullptr, &f.friendly), "nonplayer cast retains existing behavior");
    }
    std::cout << checks << " Janalai friendly-dispel production checks, " << failures
              << " failures; world and unrelated gates are fixtures, not live spell effects\n";
    return failures ? 1 : 0;
}
