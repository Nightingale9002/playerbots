#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/playerbot.h"
#include "BotSpecialization.h"
#include "FixedGearLoadouts.h"
#include "EncounterGroupPlan.h"
#include "PlayerbotFactory.h"
#include "RandomItemMgr.h"
#include "Talentspec.h"
#include "strategy/DpsFsm.h"
#include "Entities/Bag.h"
#include "Entities/Pet.h"
#include "Maps/Map.h"
#include "Quests/QuestDef.h"
#include <algorithm>
#include <array>
#include <ctime>
#include <map>
#include <memory>
#include <mutex>
#include <set>

namespace playerbot
{
namespace
{
    BotSpecialization const specs[] = {
        {1,0,"武器战","arms","arms",Damage,"pve arms","arms"},
        {1,1,"狂暴战","fury","fury",Damage,"pve fury","fury"},
        {1,2,"防战","prot","prot",Tank,"pve prot","protection"},
        {2,0,"奶骑","hpal","holy",Healer,"pve holy","holy"},
        {2,1,"防骑","protpal","prot",Tank,"pve prot","protection"},
        {2,2,"惩戒骑","ret","retrib",Damage,"pve dps ret","retribution"},
        {3,0,"兽王猎","bm","beast",Damage,"pve dps bm","beast mastery"},
        {3,1,"射击猎","marks","marks",Damage,"pve dps mm","marksmanship"},
        {3,2,"生存猎","surv","surv",Damage,"pve survival","survival"},
        {4,0,"刺杀贼","assassination","assas",Damage,"pve assassination","assassination"},
        {4,1,"战斗贼","combat","combat",Damage,"pve dps combat","combat"},
        {4,2,"敏锐贼","subtlety","subtle",Damage,"pvp dps sub (shadowstep)","subtlety"},
        {5,0,"戒律牧","discipline","disc",Healer,"pve heal disc","discipline"},
        {5,1,"神牧","holy","holy",Healer,"pve heal holy","holy"},
        {5,2,"暗牧","shadow","shadow",Damage,"pve dps shadow","shadow"},
        {7,0,"元素萨","elemental","elem",Damage,"pve dps elem","elemental"},
        {7,1,"增强萨","enhance","enhance",Damage,"pve dps enh","enhancement"},
        {7,2,"奶萨","rsham","resto",Healer,"pve resto","restoration"},
        {8,0,"奥法","arcane","arcane",Damage,"pve dps arcane","arcane"},
        {8,1,"火法","fire","fire",Damage,"pve dps fire","fire"},
        {8,2,"冰法","frost","frost",Damage,"pve dps frost","frost"},
        {9,0,"痛苦术","affliction","afflic",Damage,"pve dps affli","affliction"},
        {9,1,"恶魔术","demonology","demo",Damage,"pvp dps demo","demonology"},
        {9,2,"毁灭术","destro","destro",Damage,"pve dps destro","destruction"},
        {11,0,"鸟德","balance","balance",Damage,"pve dps balance","balance"},
        {11,1,"猫德","feral","feraldps",Damage,"pve dps feral cat","dps feral"},
        {11,1,"熊德","bear","feraltank",Tank,"pve dps feral tank","tank feral"},
        {11,2,"奶德","rdruid","resto",Healer,"pve resto","restoration"}
    };
    struct Alias { char const* text; char const* key; };
    Alias const aliases[] = {
        {"武器","arms"},{"狂暴","fury"},{"防护战","prot"},{"防护骑","protpal"},
        {"神圣骑","hpal"},{"神圣骑士","hpal"},{"惩戒","ret"},{"兽王","bm"},
        {"射击","marks"},{"生存","surv"},{"刺杀","assassination"},{"战斗","combat"},
        {"敏锐","subtlety"},{"戒律","discipline"},{"神圣牧","holy"},{"暗影","shadow"},
        {"恢复萨","rsham"},{"元素","elemental"},{"增强","enhance"},{"奥术","arcane"},
        {"火焰","fire"},{"冰霜","frost"},{"痛苦","affliction"},{"恶魔","demonology"},
        {"毁灭","destro"},{"平衡德","balance"},{"平衡","balance"},{"野性输出","feral"},
        {"野性坦克","bear"},{"熊T","bear"},{"熊t","bear"},{"熊坦","bear"},{"恢复德","rdruid"},{"奶牧","holy"}
    };
    std::string Trim(std::string value)
    {
        auto first = value.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return "";
        return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
    }
    BotSpecialization const* ExplicitProfile(Player* bot)
    {
        uint32 const weight = sRandomItemMgr.GetExplicitSpecId(bot);
        if (!weight) return nullptr;
        for (auto const& spec : specs)
            if (spec.classId == bot->getClass() && sRandomItemMgr.GetSpecId(spec.classId, spec.gearName) == weight)
                return &spec;
        return nullptr;
    }
    // Specialization roots for this class only. Used where removing a *role* strategy would be wrong:
    // MeleeCombatStrategy ("close") and RangedCombatStrategy ("ranged") are the native base combat
    // strategies that IsRanged() reads through STRATEGY_TYPE_RANGED, so they must survive an
    // "install this specialization" pass and only be swapped according to the target spec type.
    bool IsSpecRootStrategy(std::string const& name, uint8 cls)
    {
        for (auto const& spec : specs)
        {
            if (spec.classId != cls) continue;
            std::string root = spec.strategy;
            if (name == root || name.compare(0, root.size() + 1, root + " ") == 0)
                return true;
        }
        return false;
    }
    // Broad filter for replaying saved player strategies: also drops any legacy role marker so an
    // old specialization's "close"/"ranged"/role words are never re-added on top of the new profile.
    bool IsSpecStrategy(std::string const& name, uint8 cls)
    {
        if (IsSpecRootStrategy(name, cls)) return true;
        return name == "tank" || name == "heal" || name == "dps" || name == "ranged" || name == "close" || name == "melee";
    }
    void SetExactTalents(Player* bot, TalentSpec const& spec)
    {
        // Two passes are important: removal of a higher rank can restore a lower rank.
        for (auto const& entry : spec.talents)
            for (int rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
                if (uint32 id = entry.talentInfo->RankID[rank])
                    if (bot->HasSpell(id) && rank != entry.rank - 1)
                        bot->removeSpell(id, false, false);
        for (auto const& entry : spec.talents)
            if (entry.rank)
                bot->learnSpell(entry.talentInfo->RankID[entry.rank - 1], false);
        bot->UpdateFreeTalentPoints(false);
    }
    bool SameTalents(Player* bot, TalentSpec const& desired)
    {
        for (auto const& entry : desired.talents)
            for (int rank = 0; rank < MAX_TALENT_RANK; ++rank)
                if (uint32 id = entry.talentInfo->RankID[rank])
                    if (bot->HasSpell(id) != (rank == entry.rank - 1)) return false;
        return true;
    }
    struct Enchants
    {
        std::array<std::array<uint32,3>, MAX_ENCHANTMENT_SLOT> values{};
        explicit Enchants(Item* item)
        {
            for (int i = 0; i < MAX_ENCHANTMENT_SLOT; ++i)
            {
                auto slot = EnchantmentSlot(i);
                values[i] = {{item->GetEnchantmentId(slot), item->GetEnchantmentDuration(slot), item->GetEnchantmentCharges(slot)}};
            }
        }
        void Restore(Item* item) const
        {
            for (int i = 0; i < MAX_ENCHANTMENT_SLOT; ++i)
                item->SetEnchantment(EnchantmentSlot(i), values[i][0], values[i][1], values[i][2]);
        }
        bool Matches(Item* item) const
        {
            for (int i = 0; i < MAX_ENCHANTMENT_SLOT; ++i)
                if (values[i] != std::array<uint32,3>{{item->GetEnchantmentId(EnchantmentSlot(i)), item->GetEnchantmentDuration(EnchantmentSlot(i)), item->GetEnchantmentCharges(EnchantmentSlot(i))}}) return false;
            return true;
        }
    };
    struct OldGear
    {
        Item* item;
        uint8 slot;
        uint16 storage;
        Enchants enchants;
        // Player::RemoveItem clears main-hand only enchants and the suffix (PROP) enchant slots of a
        // main-hand item, but it never rewrites the suffix factor / random property id fields. Keep
        // both so a rollback can prove the item came back as the very same instance, not a lookalike.
        uint32 suffixFactor;
        int32 randomPropertyId;
        OldGear(Item* i, uint8 s, uint16 p) : item(i), slot(s), storage(p), enchants(i),
            suffixFactor(i->GetItemSuffixFactor()), randomPropertyId(i->GetItemRandomPropertyId()) {}
        bool IdentityMatches(Item* current) const
        {
            return current->GetItemSuffixFactor() == suffixFactor && current->GetItemRandomPropertyId() == randomPropertyId;
        }
    };
    struct SkillSnapshot { uint16 value, maximum, step; };
    struct InventorySnapshot { Item* item; uint32 count; uint8 bag, slot; };
    std::vector<InventorySnapshot> Inventory(Player* bot)
    {
        std::vector<InventorySnapshot> items;
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)) items.push_back({item,item->GetCount(),INVENTORY_SLOT_BAG_0,slot});
        for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
            if (Bag* container = static_cast<Bag*>(bot->GetItemByPos(INVENTORY_SLOT_BAG_0,bag)))
                for (uint8 slot = 0; slot < container->GetBagSize(); ++slot)
                    if (Item* item = container->GetItemByPos(slot)) items.push_back({item,item->GetCount(),bag,slot});
        return items;
    }
    void ClearRetiredGear(Player* bot)
    {
        if (!UsesFixedBotGear(bot)) return;
        uint32 removed = 0;
        for (auto const& old : Inventory(bot))
        {
            if (old.item->GetProto()->Class != ITEM_CLASS_WEAPON && old.item->GetProto()->Class != ITEM_CLASS_ARMOR) continue;
            std::string const marker = "specRetired:" + std::to_string(old.item->GetGUIDLow());
            if (!sRandomPlayerbotMgr.GetValue(bot,marker)) continue;
            bot->DestroyItem(old.bag,old.slot,true);
            sRandomPlayerbotMgr.SetValue(bot,marker,0);
            ++removed;
        }
        if (removed)
        {
            bot->SaveToDB();
            sLog.outString("[BOTSPEC] guid=%u retired gear cleared=%u", bot->GetGUIDLow(), removed);
        }
    }
    bool RequiredSlot(uint8 slot, uint32 level)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD) return false;
        if (slot == EQUIPMENT_SLOT_HEAD || slot == EQUIPMENT_SLOT_SHOULDERS || slot == EQUIPMENT_SLOT_NECK || slot == EQUIPMENT_SLOT_FINGER1 || slot == EQUIPMENT_SLOT_FINGER2) return level >= 20;
        if (slot == EQUIPMENT_SLOT_TRINKET1 || slot == EQUIPMENT_SLOT_TRINKET2) return level >= 40;
        return true;
    }
}

BotSpecialization const* FindBotSpecialization(std::string const& text)
{
    std::string key = Trim(text);
    // Ambiguous names such as 神圣/防护/恢复/野性 intentionally have no alias.
    for (auto const& alias : aliases) if (key == alias.text) { key = alias.key; break; }
    for (auto const& spec : specs) if (key == spec.name || key == spec.key) return &spec;
    return nullptr;
}

bool HasExplicitBotSpecialization(Player* bot)
{
    return bot && ExplicitProfile(bot) != nullptr;
}

std::string BotSpecializationHelp()
{
    std::string help;
    for (auto const& spec : specs) { if (!help.empty()) help += "、"; help += spec.name; }
    return help;
}

void EnforceBotSpecializationStrategies(Player* bot)
{
    if (!bot || !bot->GetPlayerbotAI()) return;
    BotSpecialization const* spec = ExplicitProfile(bot);
    if (!spec) return;
    PlayerbotAI* ai = bot->GetPlayerbotAI();
    for (uint8 state = 0; state < uint8(BotState::BOT_STATE_ALL); ++state)
    {
        BotState engine = BotState(state);
        std::vector<std::string> old;
        for (auto name : ai->GetStrategies(engine)) old.emplace_back(name);
        for (auto const& name : old)
            if (IsSpecRootStrategy(name, spec->classId) || name == "tank" || name == "heal" || name == "dps"
                || (name == "tank assist" && spec->role != Tank)) ai->ChangeStrategy("-" + name, engine);
        ai->ChangeStrategy(std::string("+") + spec->strategy, engine);
        // Tank base strategies are part of the specialization, not optional
        // per-bot tuning. A stale saved profile or a previous spec's strategy
        // table must never leave a tank without its pull/assist controls.
        bool const combat = engine == BotState::BOT_STATE_COMBAT;
        bool const nonCombat = engine == BotState::BOT_STATE_NON_COMBAT;
        if (spec->role == Tank)
        {
            if ((combat || nonCombat) && !ai->HasStrategy("tank assist", engine))
                ai->ChangeStrategy("+tank assist", engine);
            if (combat && !ai->HasStrategy("pull", engine))
                ai->ChangeStrategy("+pull", engine);
            if (!combat && ai->HasStrategy("pull", engine))
                ai->ChangeStrategy("-pull", engine);
        }
        else
        {
            if (ai->HasStrategy("tank assist", engine))
                ai->ChangeStrategy("-tank assist", engine);
            if (ai->HasStrategy("pull", engine))
                ai->ChangeStrategy("-pull", engine);
        }
        // Base combat strategy must follow the target spec's native StrategyType, not the old one.
        // The default StrategyContext does not register "close"/"ranged" as siblings, so a saved
        // legacy config (or a relog after a cross-spec switch) can carry both; removing the
        // opposite base explicitly is the only thing that keeps IsRanged() truthful.
        if (Strategy* strategy = ai->GetStrategy<Strategy>(spec->strategy, engine))
        {
            int const type = strategy->GetType();
            bool const ranged = (type & STRATEGY_TYPE_RANGED) != 0;
            bool const melee = (type & STRATEGY_TYPE_MELEE) != 0;
            if (ranged && !melee)
            {
                if (!ai->HasStrategy("ranged", engine)) ai->ChangeStrategy("+ranged", engine);
                if (ai->HasStrategy("close", engine)) ai->ChangeStrategy("-close", engine);
            }
            else if (melee && !ranged)
            {
                if (!ai->HasStrategy("close", engine)) ai->ChangeStrategy("+close", engine);
                if (ai->HasStrategy("ranged", engine)) ai->ChangeStrategy("-ranged", engine);
            }
        }
    }
}

// Equipment role is separate from talents. The advertised ready-check duties
// also select Krosh's stamina set; never rebuild the retired bot-only roster.
static constexpr uint8 HydrossFrostTab = 4;
static constexpr uint8 HydrossNatureTab = 5;

static constexpr uint8 HydrossCollectorTab = 6;

// Equipment tab 3 is class-specific. Do not apply fire enchants to
// the normal bear set or to Krosh's mage tank.
static constexpr uint8 WarlockFireTab = 3;
// Preserve the original specialization for weapons and all unchanged slots.
static constexpr uint8 SolarianFirstTab = 7;
static constexpr uint8 SolarianTankTab = 10;
static constexpr uint8 HyjalFireTab = 11;
static bool ArcaneSet(unsigned tab)
{
    return (tab >= SolarianFirstTab && tab < SolarianFirstTab + 3u) || tab == SolarianTankTab;
}

static bool IsResistanceTab(unsigned classId, unsigned tab)
{
    if (ArcaneSet(tab)) return true;
    if (tab == HyjalFireTab) return classId == CLASS_DRUID;
    if (classId == CLASS_WARLOCK) return tab == WarlockFireTab;
    return tab == HydrossFrostTab || tab == HydrossNatureTab || tab == HydrossCollectorTab;
}

struct ResistanceGearEnchant
{
    uint32 spell;
    uint32 enchant;
};

static ResistanceGearEnchant ResistanceEnchant(uint8 slot, uint8 tab, uint8 phase)
{
    if (ArcaneSet(tab)) return {}; // keep normal caster enchants
    if (tab == WarlockFireTab)
    {
        switch (slot)
        {
            case EQUIPMENT_SLOT_HEAD: return {35456, 3007};
            case EQUIPMENT_SLOT_SHOULDERS: return {35441, 2998};
            case EQUIPMENT_SLOT_CHEST:
            case EQUIPMENT_SLOT_FEET:
            case EQUIPMENT_SLOT_HANDS: return {35416, 2985};
            case EQUIPMENT_SLOT_LEGS: return {31371, 2747};
            case EQUIPMENT_SLOT_WRISTS: return {27914, 2649};
            case EQUIPMENT_SLOT_BACK: return {25081, 2619};
            case EQUIPMENT_SLOT_MAINHAND: return {27975, 2669};
            default: return {};
        }
    }
    if (tab == HydrossCollectorTab)
    {
        switch (slot)
        {
            case EQUIPMENT_SLOT_HEAD: return {35454, 3005};
            case EQUIPMENT_SLOT_SHOULDERS: return {35441, 2998};
            case EQUIPMENT_SLOT_CHEST: return {33992, 2933};
            case EQUIPMENT_SLOT_LEGS: return {35495, 3013};
            case EQUIPMENT_SLOT_FEET: return {35418, 2987};
            case EQUIPMENT_SLOT_WRISTS: return {27906, 2648};
            case EQUIPMENT_SLOT_HANDS: return {35419, 2988};
            case EQUIPMENT_SLOT_FINGER1:
            case EQUIPMENT_SLOT_FINGER2: return {27926, 2930};
            case EQUIPMENT_SLOT_BACK: return {27962, 2664};
            case EQUIPMENT_SLOT_OFFHAND: return {44383, 3229};
            default: return {};
        }
    }
    // The 128-tier bears trade the resistance neck for threat. Keep boot speed
    // for crossings and preserve the head/chest crit immunity budget.
    if ((phase == 1 && (tab == HydrossFrostTab || tab == HydrossNatureTab)) || (phase == 2 && tab == HyjalFireTab))
    {
        if (tab == HyjalFireTab && slot == EQUIPMENT_SLOT_HANDS) return {35416, 2985};
        bool const allResistance = tab != HydrossNatureTab;
        switch (slot)
        {
            case EQUIPMENT_SLOT_SHOULDERS: return {35441, 2998};
            case EQUIPMENT_SLOT_BACK: return allResistance ? ResistanceGearEnchant{27962, 2664} : ResistanceGearEnchant{25082, 2620};
            case EQUIPMENT_SLOT_HANDS: return tab == HydrossFrostTab ? ResistanceGearEnchant{35418, 2987} : ResistanceGearEnchant{35419, 2988};
            default: break;
        }
    }
    switch (slot)
    {
        case EQUIPMENT_SLOT_HEAD: return {35453, 3004}; // Glyph of the Gladiator
        case EQUIPMENT_SLOT_CHEST: return {33992, 2933}; // Major Resilience
        default: return {};
    }
}

// Phase 1 Hydross uses the same leather, cape and band for both schools.
// The property is part of the loadout identity, including on a tank swap.
static int32 ResistanceSuffix(uint32 entry, uint8 tab, uint8 phase)
{
    if (phase == 1 && ArcaneSet(tab))
        return entry == 24689 || entry == 24685 || entry == 24690 || entry == 25057 ? -31 : 0;
    if (!(phase == 2 && tab == HyjalFireTab)
        && (phase != 1 || (tab != HydrossFrostTab && tab != HydrossNatureTab))) return 0;
    switch (entry)
    {
        case 24800: case 24801: case 24802: case 24803: case 24804: case 24805:
        case 25043: case 25057:
            return tab == HyjalFireTab ? -32 : tab == HydrossFrostTab ? -33 : -34;
        default: return 0;
    }
}

static bool MatchesResistanceSuffix(Item const* item, uint8 tab, uint8 phase)
{
    int32 const suffix = item ? ResistanceSuffix(item->GetEntry(), tab, phase) : 0;
    return !suffix || (item->GetItemRandomPropertyId() == suffix && item->GetItemSuffixFactor());
}

static bool HasResistanceEnchant(Item const* item, uint8 slot, uint8 tab, uint8 phase)
{
    uint32 const expected = ResistanceEnchant(slot, tab, phase).enchant;
    return !expected || (item && item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) == expected);
}

static uint8 FixedEquipmentTab(Player* bot, BotSpecialization const& spec)
{
    if (spec.classId == CLASS_DRUID && spec.role == Tank && bot->IsInWorld() && bot->GetMapId() == 534
        && FixedBotGearPhase(bot) == 2 && ai::hyjal::FireGearFor(bot)) return HyjalFireTab;
    if (spec.role == Tank && bot->IsInWorld()
        && bot->GetMapId() == 550 && FixedBotGearPhase(bot) == 1 && ai::solarian::ArcaneGearFor(bot))
        return SolarianTankTab;
    if (spec.classId == CLASS_WARLOCK && FixedBotGearPhase(bot) == 1
        && ai::encountercombat::HasFireResistanceDuty(bot)) return WarlockFireTab;
    ai::encountergroup::Plan ready;
    if (spec.classId == CLASS_MAGE && bot->IsInWorld() && bot->GetMapId() == 565
        && FixedBotGearPhase(bot) == 0 && bot->GetGroup()
        && ai::encountergroup::ReadyPlan(bot,ready) && !ready.owners.count(19044))
    {
        bool kroshAlive = false;
        auto& objects = bot->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
        {
            Creature* actor = it->second;
            if (actor && actor->GetEntry() == 18832 && actor->IsInWorld()
                && actor->IsAlive() && actor->IsInMap(bot))
            { kroshAlive = true; break; }
        }
        if (!kroshAlive) return spec.talentTab;
        auto const owner = ready.owners.find(18832);
        if (owner != ready.owners.end() && owner->second == bot->GetGUIDLow()) return 3;
    }
    if (spec.classId == CLASS_PALADIN && spec.role == Tank && bot->IsInWorld()
        && bot->GetGroup() && ai::hydross::IsCollector(bot))
        return HydrossCollectorTab;
    if (spec.classId == CLASS_DRUID && spec.role == Tank)
    {
        switch (ai::hydross::GearFor(bot))
        {
            case ai::hydross::ResistanceGear::Frost: return HydrossFrostTab;
            case ai::hydross::ResistanceGear::Nature: return HydrossNatureTab;
            default: return 3;
        }
    }
    return spec.talentTab;
}

class SpecializationTransaction
{
public:
    SpecializationTransaction(Player* player, BotSpecialization const& profile, uint32 id, std::string const& link)
        : bot(player), ai(player->GetPlayerbotAI()), spec(profile), weight(id), customLink(link), factory(player,player->GetLevel()), originalTalents(player), originalSpells(player->GetSpellMap()), originalInventory(Inventory(player)), oldAmmo(player->GetUInt32Value(PLAYER_AMMO_ID)), oldPet(player->GetPet()), oldHealth(player->GetHealth())
    {
        for (uint8 power=0;power<MAX_POWERS;++power) oldPowers[power]=bot->GetPower(Powers(power));
        if (oldPet)
        {
            oldPetEntry = oldPet->GetEntry();
            oldPetHealth = oldPet->GetHealth();
            oldPetPowerType = oldPet->GetPowerType();
            oldPetPower = oldPet->GetPower(oldPetPowerType);
            oldPetSpells = oldPet->m_spells;   // PetSpell::active carries the autocast toggle state
            // Autocast is stored twice: the active flag above AND this independent list exposed by
            // GetPetAutoSpellSize()/GetPetAutoSpellOnPos(). Snapshot both; either can be changed.
            oldPetAutospells.reserve(oldPet->GetPetAutoSpellSize());
            for (uint8 i = 0; i < oldPet->GetPetAutoSpellSize(); ++i)
                oldPetAutospells.push_back(oldPet->GetPetAutoSpellOnPos(i));
        }
        for (uint8 state = 0; state < uint8(BotState::BOT_STATE_ALL); ++state)
            for (auto name : ai->GetStrategies(BotState(state))) originalStrategies[state].emplace_back(name);
        for (uint32 id = 0; id < sSkillLineStore.GetNumRows(); ++id)
            if (bot->HasSkill(id)) originalSkills[id] = {bot->GetSkillValuePure(id),bot->GetSkillMaxPure(id),bot->GetSkillStep(id)};
        for (auto aura : bot->GetAurasByType(SPELL_AURA_MOD_SHAPESHIFT)) oldForms.push_back(aura->GetId());
        oldFury = bot->HasAura(25780);
    }
    bool Run(std::string& error)
    {
        if (!ChooseTalents(error) || !PlanGear(error)) return false;
        bool okay;
        {
            RandomItemMgr::SpecScope profile(bot, weight);
            mutated = true;
            // Do not resetTalents: it dismisses/saves the player's existing pet.
            SetExactTalents(bot, desired);
            ai->UpdateTalentSpec();
            factory.InitSpells();
            factory.InitSkills(); // only this class's legal skills, never the dummy all-weapon list
            if (!SameTalents(bot,desired)) { error = "天赋分配校验失败，已恢复原状态"; okay = false; }
            else okay = InstallGear(error) && PrepareCompanions(error) && ApplyStrategies(error) && Verify(error);
        }
        if (!okay)
        {
            if (!Rollback())
            {
                // Persist the quarantine marker, not a fake success or a reusable half-prepared bot.
                sRandomPlayerbotMgr.SetValue(bot,"specQuarantine",1);
                ai->ChangeStrategy("+stay,-follow",BotState::BOT_STATE_ALL);
                ai->SetActionDuration(60000);
                error += "；恢复校验失败，角色已隔离，禁止再次招募，请管理员处理";
                sLog.outError("[BOTSPEC] rollback failed guid=%u spec=%s",bot->GetGUIDLow(),spec.key);
            }
            return false;
        }
        // Only the fully validated result is published to persistent profile selectors.
        sRandomPlayerbotMgr.SetValue(bot,"specWeight",weight);
        sRandomPlayerbotMgr.SetValue(bot,"specNo",customLink.empty() ? pathId + 1 : 0);
        sRandomPlayerbotMgr.SetValue(bot,"specLink",1,desired.GetTalentLink());
        for (Item* item : installed)
            if (item) sRandomPlayerbotMgr.SetValue(bot,"specRetired:" + std::to_string(item->GetGUIDLow()),0);
        for (auto const& old : oldGear)
            if (std::find(installed.begin(), installed.end(), old.item) == installed.end())
                sRandomPlayerbotMgr.SetValue(bot,"specRetired:" + std::to_string(old.item->GetGUIDLow()),1);
        ClearRetiredGear(bot);
        ai::dpsfsm::InvalidateSpecialization(bot->GetGUIDLow());
        bot->UpdateAllStats();
        TalentSpec::SetPublicNote(bot);
        if (bot->GetPet())
        {
            bot->GetPet()->CastOwnerTalentAuras();
            bot->GetPet()->UpdateAllStats();
            if (bot->GetPet() != oldPet) bot->GetPet()->SavePetToDB(PET_SAVE_AS_CURRENT,bot);
        }
        // SaveToDB is the existing async API, not a database commit acknowledgement.
        bot->SaveToDB();
        return true;
    }
    bool RunGear(std::string& error)
    {
        desired = originalTalents;
        if (!PlanFixedGear(error)) return false;
        RandomItemMgr::SpecScope profile(bot, weight);
        mutated = true;
        factory.InitSkills(); // Class-legal weapon/armor skills precede CanEquipItem; rollback snapshots them.
        if (!InstallGear(error) || !Verify(error))
        {
            if (!Rollback())
            {
                sRandomPlayerbotMgr.SetValue(bot,"specQuarantine",1);
                error += "；装备恢复失败，已隔离";
            }
            return false;
        }
        Item* ranged = bot->GetItemByPos(INVENTORY_SLOT_BAG_0,EQUIPMENT_SLOT_RANGED);
        if (ranged && ranged->GetProto()->Class == ITEM_CLASS_WEAPON &&
            ranged->GetProto()->SubClass != ITEM_SUBCLASS_WEAPON_THROWN &&
            (spec.classId == CLASS_HUNTER || spec.classId == CLASS_WARRIOR || spec.classId == CLASS_ROGUE))
        {
            bot->RemoveAmmo();
            factory.InitAmmo();
        }
        for (Item* item : installed)
            if (item) sRandomPlayerbotMgr.SetValue(bot,"specRetired:" + std::to_string(item->GetGUIDLow()),0);
        for (auto const& old : oldGear)
            if (std::find(installed.begin(), installed.end(), old.item) == installed.end())
                sRandomPlayerbotMgr.SetValue(bot,"specRetired:" + std::to_string(old.item->GetGUIDLow()),1);
        ClearRetiredGear(bot);
        bot->SaveToDB();
        sLog.outString("[FIXED-GEAR] guid=%u spec=%s phase=%u tab=%u ilvl=%u gs=%u",
            bot->GetGUIDLow(),spec.key,FixedBotGearPhase(bot),FixedEquipmentTab(bot, spec),
            ai->GetEquippedAverageItemLevel(bot),ai->GetGearScoreLite(bot));
        return true;
    }
private:
    bool PlanFixedGear(std::string& error)
    {
        uint8 const phase = FixedBotGearPhase(bot);
        uint8 const tab = FixedEquipmentTab(bot, spec);
        auto const loadout = FindFixedGearLoadout(phase,spec.classId,tab,*bot);
        if (!loadout) { error = "缺少已审核的固定装备套装"; return false; }
        resistanceTab = IsResistanceTab(spec.classId, loadout->tab) ? tab : 0;
        resistancePhase = phase;
        std::set<uint32> unique;
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD) continue;
            int32 const entry = loadout->items[slot];
            if (entry < 0) { error = "固定装备清单缺失，部位=" + std::to_string(slot); return false; }
            if (!entry)
            {
                if (slot != EQUIPMENT_SLOT_OFFHAND) { error = "固定装备必需槽为空，部位=" + std::to_string(slot); return false; }
                continue;
            }
            ItemPrototype const* proto = sObjectMgr.GetItemPrototype(entry);
            if (!proto || (proto->Flags & ITEM_FLAG_DEPRECATED) || proto->Duration || proto->RequiredLevel > bot->GetLevel() ||
                ((proto->Flags & ITEM_FLAG_UNIQUE_EQUIPPABLE) && !unique.insert(entry).second))
            { error = "固定装备数据非法，物品=" + std::to_string(entry); return false; }
            int32 const suffix = ResistanceSuffix(entry, resistanceTab, phase);
            // Random properties queue owner updates immediately. Keep candidates
            // ownerless until EquipItem assigns the slot and owner in VisualizeItem;
            // retained, borrowed and rejected candidates can be destroyed unsaved.
            newGear[slot].reset(Item::CreateItem(entry, 1, nullptr, uint32(suffix)));
            if (!newGear[slot]) { error = "固定装备创建失败"; return false; }
            if (suffix && !MatchesResistanceSuffix(newGear[slot].get(), resistanceTab, phase))
            { error = "抗性装词缀生成失败"; return false; }
            if (Item* current = bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot))
                if (current->GetEntry() == uint32(entry) && MatchesResistanceSuffix(current, resistanceTab, phase))
                    retainedGear[slot] = current;
        }
        ItemPrototype const* main = newGear[EQUIPMENT_SLOT_MAINHAND]->GetProto();
        if ((main->InventoryType == INVTYPE_2HWEAPON) == bool(newGear[EQUIPMENT_SLOT_OFFHAND]))
        { error = "固定装备主副手组合不完整"; return false; }
        std::size_t required = 0;
        for (uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD
                && !retainedGear[slot] && bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot)) ++required;
        std::vector<uint16> free;
        if (!PrepareStorage(required ? required + 6 : 0, free, error)) return false;
        std::size_t pos=0;
        for (uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)
                if (Item* old=bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot))
                {
                    if (retainedGear[slot])
                    {
                        oldGear.emplace_back(old,slot,uint16(INVENTORY_SLOT_BAG_0)<<8|slot);
                        continue;
                    }
                    uint16 const storage=free[pos++]; ItemPosCountVec destinations; uint8 bagSlot=0;
                    if (bot->CanUnequipItem(uint16(INVENTORY_SLOT_BAG_0)<<8|slot,false) != EQUIP_ERR_OK ||
                        bot->CanStoreItem(storage>>8,storage&255,destinations,old,bagSlot,false) != EQUIP_ERR_OK)
                    { error = "旧装备无法安全暂存"; return false; }
                    oldGear.emplace_back(old,slot,storage);
                }
        return true;
    }
    bool ChooseTalents(std::string& error)
    {
        TalentPath const* path = nullptr;
        if (!customLink.empty())
        {
            TalentSpec base(bot);
            std::ostringstream details;
            if (!base.CheckTalentLink(customLink,&details)) { error = "天赋链接无效：" + details.str(); return false; }
            desired = TalentSpec(bot,customLink);
            desired.CropTalents(bot);
            desired.points = 0;
            for (auto const& entry : desired.talents) desired.points += entry.rank;
            if (!desired.CheckTalents(bot,&details) || desired.points != bot->CalculateTalentsPoints() || desired.highestTree() != spec.talentTab)
            { error = "天赋链接不能完整对应指定专精和当前等级：" + details.str(); return false; }
            return true;
        }
        for (auto const& candidate : sPlayerbotAIConfig.classSpecs[spec.classId].talentPath)
            if (candidate.name == spec.premade) { path = &candidate; break; }
        if (!path || path->talentSpec.empty()) { error = std::string("缺少指定专精天赋模板：") + spec.name; return false; }
        TalentSpec const* selected = nullptr;
        for (auto const& candidate : path->talentSpec)
            if (!selected || candidate.points > selected->points) selected = &candidate;
        desired = *selected;
        desired.CropTalents(bot);
        desired.points = 0;
        for (auto const& entry : desired.talents) desired.points += entry.rank;
        std::ostringstream details;
        if (!desired.CheckTalents(bot,&details) || desired.points != bot->CalculateTalentsPoints() || desired.highestTree() != spec.talentTab)
        { error = "指定天赋模板不适合当前等级：" + details.str(); return false; }
        pathId = path->id;
        return true;
    }
    bool TwoHand() const
    {
        return (spec.classId == CLASS_WARRIOR && spec.talentTab == 0) ||
            (spec.classId == CLASS_PALADIN && spec.talentTab == 2) ||
            spec.classId == CLASS_DRUID || spec.classId == CLASS_HUNTER ||
            spec.classId == CLASS_MAGE || spec.classId == CLASS_PRIEST || spec.classId == CLASS_WARLOCK;
    }
    bool Shield() const { return spec.classId == CLASS_PALADIN || spec.classId == CLASS_SHAMAN || (spec.classId == CLASS_WARRIOR && spec.role == Tank); }
    bool WantsOffhand() const
    {
        return !TwoHand() && (Shield() || spec.classId == CLASS_ROGUE || spec.classId == CLASS_WARRIOR || (spec.classId == CLASS_SHAMAN && spec.talentTab == 1 && bot->GetLevel() >= 40));
    }
    bool WeaponMatches(uint8 slot, ItemPrototype const* proto) const
    {
        if (slot == EQUIPMENT_SLOT_MAINHAND)
        {
            if (TwoHand() != (proto->InventoryType == INVTYPE_2HWEAPON)) return false;
            if (spec.classId == CLASS_ROGUE && spec.talentTab == 0 && proto->SubClass != ITEM_SUBCLASS_WEAPON_DAGGER) return false;
        }
        if (slot == EQUIPMENT_SLOT_OFFHAND)
        {
            bool wantShield = Shield() && !(spec.classId == CLASS_SHAMAN && spec.talentTab == 1 && bot->GetLevel() >= 40);
            if (wantShield != (proto->InventoryType == INVTYPE_SHIELD)) return false;
            if (!wantShield && proto->Class != ITEM_CLASS_WEAPON) return false;
        }
        return true;
    }
    std::vector<uint16> FreeStorage() const
    {
        std::vector<uint16> free;
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            if (!bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot)) free.push_back(uint16(INVENTORY_SLOT_BAG_0)<<8|slot);
        for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
            if (Bag* container = static_cast<Bag*>(bot->GetItemByPos(INVENTORY_SLOT_BAG_0,bag)))
                if (container->GetProto()->BagFamily == 0)
                    for (uint8 slot = 0; slot < container->GetBagSize(); ++slot)
                        if (!container->GetItemByPos(slot)) free.push_back(uint16(bag)<<8|slot);
        return free;
    }
    bool PrepareStorage(std::size_t required, std::vector<uint16>& free, std::string& error)
    {
        factory.InitBags();
        if (UsesFixedBotGear(bot))
        {
            factory.CleanInventory();
            originalInventory.erase(std::remove_if(originalInventory.begin(), originalInventory.end(),
                [&](InventorySnapshot const& old) { return bot->GetItemByPos(old.bag, old.slot) != old.item; }),
                originalInventory.end());
            for (auto& old : originalInventory) old.count = old.item->GetCount();
            free = FreeStorage();
            if (free.size() >= required) return true;
            error = "自动清理后通用背包空间仍缺" + std::to_string(required - free.size()) + "格";
            return false;
        }
        free = FreeStorage();
        if (free.size() >= required) return true;

        struct Candidate { InventorySnapshot slot; bool retired; uint64 value; };
        std::vector<Candidate> candidates;
        bool const fixedGear = UsesFixedBotGear(bot);
        std::set<uint32> questItems;
        for (uint8 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
            if (Quest const* quest = sObjectMgr.GetQuestTemplate(bot->GetQuestSlotQuestId(slot)))
            {
                questItems.insert(quest->GetSrcItemId());
                questItems.insert(std::begin(quest->ReqItemId), std::end(quest->ReqItemId));
                questItems.insert(std::begin(quest->ReqSourceId), std::end(quest->ReqSourceId));
            }
        for (auto const& slot : originalInventory)
        {
            Item* item = slot.item;
            ItemPrototype const* proto = item->GetProto();
            if (slot.bag != INVENTORY_SLOT_BAG_0
                && bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot.bag)->GetProto()->BagFamily)
                continue;
            if (item->IsBag() || item->IsInTrade() || item->HasFlag(ITEM_FIELD_FLAGS, ITEM_DYNFLAG_WRAPPED)
                || (proto->Flags & ITEM_FLAG_NO_USER_DESTROY) || proto->Class == ITEM_CLASS_QUEST
                || proto->Bonding == BIND_QUEST_ITEM || proto->StartQuest || questItems.count(item->GetEntry()))
                continue;
            bool const retired = fixedGear && (proto->Class == ITEM_CLASS_WEAPON || proto->Class == ITEM_CLASS_ARMOR)
                && sRandomPlayerbotMgr.GetValue(bot, "specRetired:" + std::to_string(item->GetGUIDLow()));
            if (retired && std::any_of(newGear.begin(), newGear.end(), [&](auto const& planned)
                { return planned && planned->GetEntry() == item->GetEntry(); }))
                continue;
            if (retired || proto->Quality == ITEM_QUALITY_POOR)
                candidates.push_back({slot, retired, uint64(proto->SellPrice) * item->GetCount()});
        }
        std::size_t const missing = required - free.size();
        if (candidates.size() < missing)
        {
            error = "背包空间不足，安全清理后仍缺" + std::to_string(missing - candidates.size()) + "格通用背包空间";
            return false;
        }

        std::stable_sort(candidates.begin(), candidates.end(), [](Candidate const& a, Candidate const& b)
        {
            if (a.retired != b.retired) return a.retired;
            return a.value < b.value;
        });
        for (std::size_t i = 0; i < missing; ++i)
        {
            Candidate const& entry = candidates[i];
            Item* item = entry.slot.item;
            if (entry.retired)
                sRandomPlayerbotMgr.SetValue(bot, "specRetired:" + std::to_string(item->GetGUIDLow()), 0);
            originalInventory.erase(std::remove_if(originalInventory.begin(), originalInventory.end(),
                [item](InventorySnapshot const& old) { return old.item == item; }), originalInventory.end());
            bot->DestroyItem(entry.slot.bag, entry.slot.slot, true);
        }
        free = FreeStorage();
        if (free.size() < required)
        {
            error = "自动清理后通用背包空间仍不足";
            return false;
        }
        bot->SaveToDB();
        sLog.outString("[BOTSPEC] cleared %u bag slots guid=%u spec=%s", uint32(missing), bot->GetGUIDLow(), spec.key);
        return true;
    }
    bool PlanGear(std::string& error)
    {
        if (UsesFixedBotGear(bot) && bot->GetLevel() >= DEFAULT_MAX_LEVEL)
            return PlanFixedGear(error);
        std::set<uint32> unique;
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD) continue;
            if (slot == EQUIPMENT_SLOT_OFFHAND && !WantsOffhand()) continue;
            bool relic = slot == EQUIPMENT_SLOT_RANGED && (spec.classId == CLASS_PALADIN || spec.classId == CLASS_DRUID || spec.classId == CLASS_SHAMAN);
            if (relic && bot->GetLevel() < 60) continue;
            uint32 best = 0, score = 0;
            for (uint32 quality = ITEM_QUALITY_NORMAL; quality <= ITEM_QUALITY_EPIC; ++quality)
                for (uint32 entry : sRandomItemMgr.Query(bot->GetLevel(),spec.classId,weight,slot,quality))
                {
                    ItemPrototype const* proto = sObjectMgr.GetItemPrototype(entry);
                    if (!proto || proto->RequiredLevel > bot->GetLevel() || proto->Duration || !WeaponMatches(slot,proto)) continue;
                    if ((proto->Flags & ITEM_FLAG_UNIQUE_EQUIPPABLE) && unique.count(entry)) continue;
                    if (proto->Class == ITEM_CLASS_WEAPON && !sRandomItemMgr.CanEquipWeapon(spec.classId,proto)) continue;
                    if (proto->Class == ITEM_CLASS_ARMOR && proto->SubClass != ITEM_SUBCLASS_ARMOR_MISC && proto->InventoryType != INVTYPE_RELIC &&
                        !sRandomItemMgr.CanEquipArmor(spec.classId,weight,bot->GetLevel(),proto)) continue;
                    if (proto->MaxCount > 0 && bot->HasItemCount(entry,proto->MaxCount,true)) continue;
                    // [2026-12-10 站长口径] 取实时权重：低装等坦克的血/甲加权和命中/精准减权
                    //   只存在于现场计算路径（缓存的 weights[] 与角色状态无关）。
                    uint32 const current = sRandomItemMgr.GetLiveStatWeight(bot,entry,weight);
                    if (current > score) { best = entry; score = current; }
                }
            if (!best)
            {
                if (!RequiredSlot(slot,bot->GetLevel())) continue;
                error = "指定专精缺少合法装备，部位=" + std::to_string(slot) + "，原装备未动";
                return false;
            }
            Item* item = Item::CreateItem(best, 1, nullptr);
            if (!item) { error = "新装备创建失败，原装备未动"; return false; }
            newGear[slot].reset(item);
            if (item->GetProto()->Flags & ITEM_FLAG_UNIQUE_EQUIPPABLE) unique.insert(best);
        }
        std::size_t required = 0;
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD && bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot)) ++required;
        std::vector<uint16> free;
        if (!PrepareStorage(required + 6, free, error)) return false;
        std::size_t pos = 0;
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)
                if (Item* old = bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot))
                {
                    ItemPosCountVec destinations;
                    uint8 bagSlot = 0;
                    uint16 storage = free[pos++];
                    if (bot->CanUnequipItem(uint16(INVENTORY_SLOT_BAG_0)<<8|slot,false) != EQUIP_ERR_OK ||
                        bot->CanStoreItem(storage>>8,storage&255,destinations,old,bagSlot,false) != EQUIP_ERR_OK)
                    { error = "旧装备无法安全暂存，未更改角色"; return false; }
                    oldGear.emplace_back(old,slot,storage);
                }
        return true;
    }
    bool InstallGear(std::string& error)
    {
        for (auto& old : oldGear)
        {
            if (retainedGear[old.slot] == old.item) continue;
            bot->RemoveItem(INVENTORY_SLOT_BAG_0,old.slot,true);
            old.enchants.Restore(old.item); // RemoveItem can strip held enchants/property prefixes
            ItemPosCountVec destination;
            destination.push_back(ItemPosCount(old.storage,1));
            if (bot->StoreItem(destination,old.item,true) != old.item) { error = "旧装备暂存失败"; return false; }
        }
        factory.LoadEnchantContainer();
        for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
            if (newGear[slot])
            {
                if (retainedGear[slot])
                {
                    installed[slot] = retainedGear[slot];
                    newGear[slot].reset();
                    if (!EnchantForWeight(installed[slot],slot,error)) return false;
                    continue;
                }
                Item* item = newGear[slot].get();
                // MaxCount includes bag/bank ownership, so creating a second copy fails even
                // after the old set was unequipped. Reuse the original instance instead.
                if (item->GetProto()->MaxCount > 0)
                {
                    Item* owned = nullptr;
                    for (auto const& candidate : Inventory(bot))
                        if (candidate.item->GetEntry() == item->GetEntry()) { owned = candidate.item; break; }
                    if (owned)
                    {
                        uint16 const source = uint16(owned->GetBagSlot()) << 8 | owned->GetSlot();
                        borrowedGear.emplace_back(owned, slot, source);
                        bot->RemoveItem(owned->GetBagSlot(), owned->GetSlot(), true);
                        borrowedGear.back().enchants.Restore(owned);
                        newGear[slot].reset();
                        item = owned;
                    }
                }
                uint16 destination = 0;
                InventoryResult const result = bot->CanEquipItem(slot,destination,item,false);
                if (result != EQUIP_ERR_OK || (destination&255) != slot)
                { error = "新专精装备合法性校验失败，部位=" + std::to_string(slot) + " 物品=" + std::to_string(item->GetEntry()) + " 错误=" + std::to_string(uint32(result)); return false; }
                if (bot->EquipItem(destination,item,true) != item) { error = "新专精穿装失败"; return false; }
                installed[slot] = newGear[slot] ? newGear[slot].release() : item;
                if (!EnchantForWeight(installed[slot],slot,error)) return false;
            }
        PlayerbotFactory::FillGems(bot,false);
        bot->UpdateAllStats();
        return true;
    }
    bool EnchantForWeight(Item* item, uint8 slot, std::string& error)
    {
        if (resistanceTab)
        {
            ResistanceGearEnchant const required = ResistanceEnchant(slot, resistanceTab, resistancePhase);
            if (required.spell)
            {
                if (!HasResistanceEnchant(item, slot, resistanceTab, resistancePhase))
                    ai->EnchantItemT(required.spell, slot, item);
                if (HasResistanceEnchant(item, slot, resistanceTab, resistancePhase))
                    return true;
                error = "抗性装附魔未能应用，部位=" + std::to_string(slot);
                return false;
            }
        }
        if (bot->GetLevel() < sPlayerbotAIConfig.minEnchantingBotLevel) return true;
        bool const fixed = UsesFixedBotGear(bot) && bot->GetLevel() >= DEFAULT_MAX_LEVEL;
        RandomItemMgr::WeightPlayerScope const stableWeights(fixed ? nullptr : bot);
        EnchantTemplate const* best = nullptr;
        uint32 score = 0, bestEnchant = 0;
        for (auto entry : factory.m_EnchantContainer)
        {
            if (entry->ClassId != spec.classId || entry->SlotId != slot) continue;
            SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(entry->SpellId);
            if (!spell || spell->spellLevel > bot->GetLevel() || !item->IsFitToSpellRequirements(spell)) continue;
            for (int effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
                if (spell->Effect[effect] == SPELL_EFFECT_ENCHANT_ITEM && spell->EffectMiscValue[effect] > 0)
                {
                    uint32 candidate = sRandomItemMgr.CalculateEnchantWeight(spec.classId,weight,spell->EffectMiscValue[effect],fixed ? nullptr : bot);
                    if (candidate > score || (candidate == score && candidate && (!best || entry->SpellId < best->SpellId)))
                    { score = candidate; best = entry; bestEnchant = spell->EffectMiscValue[effect]; }
                }
        }
        if (best)
        {
            ai->EnchantItemT(best->SpellId,slot,item);
            if (item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) != bestEnchant)
            { error = "目标专精附魔未能应用，部位=" + std::to_string(slot); return false; }
        }
        return true;
    }
    bool PrepareCompanions(std::string& error)
    {
        factory.InitReagents();
        factory.AddConsumables();
        if (spec.classId == CLASS_SHAMAN) factory.InitTotemItems();
        if (spec.classId == CLASS_HUNTER || spec.classId == CLASS_WARRIOR || spec.classId == CLASS_ROGUE)
        {
            bot->RemoveAmmo(); // select ammo for the NEW ranged weapon, not the cached old one
            factory.InitAmmo();
            Item* ranged = bot->GetItemByPos(INVENTORY_SLOT_BAG_0,EQUIPMENT_SLOT_RANGED);
            if (ranged && ranged->GetProto()->SubClass != ITEM_SUBCLASS_WEAPON_THROWN)
            {
                uint32 ammo = bot->GetUInt32Value(PLAYER_AMMO_ID);
                if (!ammo || !bot->HasItemCount(ammo,1) || bot->CanUseAmmo(ammo) != EQUIP_ERR_OK)
                { error = "新远程武器弹药未准备完整"; return false; }
            }
        }
        // Only class-family spells: do not create profession/trade reagents.
        uint32 family = 0;
        switch (spec.classId)
        {
            case CLASS_WARRIOR: family=SPELLFAMILY_WARRIOR; break;
            case CLASS_PALADIN: family=SPELLFAMILY_PALADIN; break;
            case CLASS_HUNTER: family=SPELLFAMILY_HUNTER; break;
            case CLASS_ROGUE: family=SPELLFAMILY_ROGUE; break;
            case CLASS_PRIEST: family=SPELLFAMILY_PRIEST; break;
            case CLASS_SHAMAN: family=SPELLFAMILY_SHAMAN; break;
            case CLASS_MAGE: family=SPELLFAMILY_MAGE; break;
            case CLASS_WARLOCK: family=SPELLFAMILY_WARLOCK; break;
            case CLASS_DRUID: family=SPELLFAMILY_DRUID; break;
        }
        for (auto const& known : bot->GetSpellMap())
        {
            if (known.second.state == PLAYERSPELL_REMOVED || known.second.disabled) continue;
            SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(known.first);
            if (!spell || spell->SpellFamilyName != family) continue;
            for (int i=0;i<MAX_SPELL_REAGENTS;++i)
                if (!ai->HasCheat(BotCheatMask::item) && spell->Reagent[i] > 0 && !bot->HasItemCount(spell->Reagent[i],spell->ReagentCount[i]))
                { error = "职业材料不足，物品=" + std::to_string(spell->Reagent[i]); return false; }
            for (int i=0;i<MAX_SPELL_TOTEMS;++i)
                if (spell->Totem[i] && !bot->HasItemCount(spell->Totem[i],1))
                { error = "职业施法工具缺失"; return false; }
        }
        if (spec.classId == CLASS_HUNTER)
        {
            if (!bot->GetPet()) factory.InitPet(true);
            if (!bot->GetPet() || !bot->GetPet()->IsAlive() || bot->GetPet()->GetOwnerGuid() != bot->GetObjectGuid())
            { error = "猎人宠物未能准备完成"; return false; }
        }
        if (spec.classId == CLASS_WARLOCK)
        {
            // Never dismiss a player's saved demon just to make a boolean look ready.
            uint32 summon = spec.talentTab == 1 && bot->HasSpell(30146) ? 30146 : 688;
            uint32 petEntry = summon == 30146 ? 17252 : 416;
            if (bot->GetPet() && bot->GetPet()->GetEntry() != petEntry)
            { error = "现有恶魔与目标专精不符，请先安全解散宠物再切换"; return false; }
            if (!bot->GetPet() && bot->HasSpell(summon)) bot->CastSpell(bot,summon,TRIGGERED_OLD_TRIGGERED);
            if (!bot->GetPet() || !bot->GetPet()->IsAlive() || bot->GetPet()->GetEntry() != petEntry)
            { error = "目标专精恶魔尚未召唤完成"; return false; }
        }
        if (spec.classId == CLASS_DRUID || spec.classId == CLASS_WARRIOR)
        {
            uint32 form = 0;
            if (spec.classId == CLASS_WARRIOR) form = spec.role == Tank ? 71 : spec.talentTab == 1 ? 2458 : 2457;
            else if (std::string(spec.key) == "bear") form = bot->HasSpell(9634) ? 9634 : 5487;
            else if (std::string(spec.key) == "feral") form = 768;
            else if (spec.talentTab == 0 && bot->HasSpell(24858)) form = 24858;
            else if (spec.talentTab == 2 && bot->HasSpell(33891)) form = 33891;
            bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
            if (form)
            {
                // [2026-12-05] 专精位决定姿态；技能栏缺失直接补学，不能因技能栏/当前姿态
                // 拒绝候选（狂暴战 2458 在公共 bot 角色库里经常没学）。
                if (!bot->HasSpell(form))
                    bot->learnSpell(form, false);
                bool ready = false;
                for (int attempt = 0; attempt < 3 && !ready; ++attempt)
                {
                    if (!bot->HasSpell(form)) break;
                    SpellCastResult result = bot->CastSpell(bot, form, TRIGGERED_OLD_TRIGGERED);
                    if (result == SPELL_CAST_OK || bot->HasAura(form)) ready = true;
                }
                if (!ready)
                {
                    error = !bot->HasSpell(form) ? "目标专精姿态技能缺失" : "目标专精姿态或形态未准备完成";
                    return false;
                }
            }
        }
        if (spec.classId == CLASS_PALADIN)
        {
            if (spec.role != Tank) bot->RemoveAurasDueToSpell(25780);
            else if (!bot->HasSpell(25780) || bot->CastSpell(bot,25780,TRIGGERED_OLD_TRIGGERED) != SPELL_CAST_OK || !bot->HasAura(25780))
            { error = "防骑正义之怒未准备完成"; return false; }
        }
        return true;
    }
    bool ApplyStrategies(std::string& error)
    {
        ai::dpsfsm::InvalidateSpecialization(bot->GetGUIDLow());
        ai->Reset();
        ai->UpdateTalentSpec();
        ai->ResetStrategies(false);
        // Strategies are owned by the specialization. Do not replay the
        // previous spec's or a saved per-bot strategy list on top of it.
        EnforceBotSpecializationStrategies(bot); // also works before parent AI hook is installed
        for (uint8 state=0;state<uint8(BotState::BOT_STATE_ALL);++state)
            if (!ai->HasStrategy(spec.strategy,BotState(state)))
            { error = "目标专精策略未完整建立"; return false; }
        // The native StrategyType is what PlayerbotAI::IsTank/IsHeal/IsRanged and the DPS state
        // machine read when they pick the real tank/healer of a party, so the target role must be
        // observable there, not only in our own bookkeeping.
        bool const tank = spec.role == Tank, healer = spec.role == Healer;
        if (tank && !ai->ContainsStrategy(STRATEGY_TYPE_TANK)) { error = "目标专精未建立坦克策略类型"; return false; }
        if (healer && !ai->ContainsStrategy(STRATEGY_TYPE_HEAL)) { error = "目标专精未建立治疗策略类型"; return false; }
        if (!tank && !healer && !ai->ContainsStrategy(STRATEGY_TYPE_DPS)) { error = "目标专精未建立输出策略类型"; return false; }
        if (!tank && ai->ContainsStrategy(STRATEGY_TYPE_TANK)) { error = "目标专精仍带坦克职责类型"; return false; }
        if (!healer && ai->ContainsStrategy(STRATEGY_TYPE_HEAL)) { error = "目标专精仍带治疗职责类型"; return false; }
        if (tank && ai->ContainsStrategy(STRATEGY_TYPE_RANGED)) { error = "坦克专精仍带远程策略类型"; return false; }
        // Distance base is a per-engine invariant, not a tank-only one: melee DPS must not keep a
        // ranged base strategy (and vice versa), otherwise IsRanged()/movement read the wrong mode.
        int nativeType = 0;
        for (uint8 state=0;state<uint8(BotState::BOT_STATE_ALL);++state)
            if (Strategy* strategy = ai->GetStrategy<Strategy>(spec.strategy,BotState(state)))
            { nativeType = strategy->GetType(); break; }
        bool const meleeOnly = (nativeType & STRATEGY_TYPE_MELEE) && !(nativeType & STRATEGY_TYPE_RANGED);
        bool const rangedOnly = (nativeType & STRATEGY_TYPE_RANGED) && !(nativeType & STRATEGY_TYPE_MELEE);
        if (meleeOnly && ai->ContainsStrategy(STRATEGY_TYPE_RANGED)) { error = "近战专精仍带远程基础策略"; return false; }
        if (rangedOnly && ai->ContainsStrategy(STRATEGY_TYPE_MELEE)) { error = "远程专精仍带近战基础策略"; return false; }
        for (uint8 state=0;state<uint8(BotState::BOT_STATE_ALL);++state)
        {
            if (meleeOnly && !ai->HasStrategy("close",BotState(state))) { error = "近战专精缺少基础近战策略"; return false; }
            if (rangedOnly && !ai->HasStrategy("ranged",BotState(state))) { error = "远程专精缺少基础远程策略"; return false; }
        }
        return true;
    }
    bool PetUnchanged() const
    {
        if (!oldPet) return true;
        if (bot->GetPet() != oldPet || oldPet->GetEntry() != oldPetEntry) return false;
        if (oldPet->m_spells.size() != oldPetSpells.size()) return false;
        for (auto const& spell : oldPetSpells)
        {
            auto itr = oldPet->m_spells.find(spell.first);
            if (itr == oldPet->m_spells.end()) return false;
            if (itr->second.active != spell.second.active || itr->second.state != spell.second.state ||
                itr->second.type != spell.second.type) return false;
        }
        // The autocast list is separate from the map; an m_spells-only comparison misses a
        // list-only change (exactly the failure this check must catch). The list is a set of
        // autocast spells (the core only iterates it), so compare it as a multiset, not by index.
        std::vector<uint32> actualAutospells, wantedAutospells = oldPetAutospells;
        for (uint8 i = 0; i < oldPet->GetPetAutoSpellSize(); ++i)
            actualAutospells.push_back(oldPet->GetPetAutoSpellOnPos(i));
        std::sort(actualAutospells.begin(), actualAutospells.end());
        std::sort(wantedAutospells.begin(), wantedAutospells.end());
        if (actualAutospells != wantedAutospells) return false;
        return true;
    }
    bool RestorePetCompanion()
    {
        if (!oldPet || bot->GetPet() != oldPet) return true;
        std::set<uint32> wanted(oldPetAutospells.begin(), oldPetAutospells.end());

        // 1) Turn off autocast entries this transaction added. Pet::ToggleAutocast() dereferences
        //    m_spells[spellid] without a guard, so only call it while the key still exists.
        std::vector<uint32> current;
        for (uint8 i = 0; i < oldPet->GetPetAutoSpellSize(); ++i)
            current.push_back(oldPet->GetPetAutoSpellOnPos(i));
        for (uint32 spellId : current)
            if (!wanted.count(spellId) && oldPet->m_spells.find(spellId) != oldPet->m_spells.end())
                oldPet->ToggleAutocast(spellId, false);

        // 2) A stray list entry whose spell has already left the map cannot go through
        //    ToggleAutocast at all; drop exactly those entries from the list (no map access).
        AutoSpellList cleaned;
        for (uint8 i = 0; i < oldPet->GetPetAutoSpellSize(); ++i)
        {
            uint32 spellId = oldPet->GetPetAutoSpellOnPos(i);
            if (wanted.count(spellId) || oldPet->m_spells.find(spellId) != oldPet->m_spells.end())
                cleaned.push_back(spellId);
        }
        if (cleaned.size() != oldPet->m_autospells.size())
            oldPet->m_autospells.swap(cleaned);

        // 3) Restore the authoritative map snapshot so every original autocast key exists again.
        oldPet->m_spells = oldPetSpells;

        // 4) Re-enable the original autocast entries through the same API the core uses. The map
        //    was restored in step 3, but keep the explicit key guard: ToggleAutocast must never
        //    be called for a spell absent from the map.
        for (uint32 spellId : oldPetAutospells)
        {
            bool present = false;
            for (uint8 i = 0; i < oldPet->GetPetAutoSpellSize(); ++i)
                if (oldPet->GetPetAutoSpellOnPos(i) == spellId) { present = true; break; }
            if (present) continue;
            if (oldPet->m_spells.find(spellId) != oldPet->m_spells.end())
                oldPet->ToggleAutocast(spellId, true);
        }

        // 5) ToggleAutocast sets active/state; re-apply the snapshot so nothing is left dirty.
        oldPet->m_spells = oldPetSpells;
        bot->PetSpellInitialize();
        return PetUnchanged();
    }
    bool Verify(std::string& error)
    {
        if (!SameTalents(bot,desired) || sRandomItemMgr.GetPlayerSpecId(bot) != weight)
        { error = "最终天赋与装备专精不一致"; return false; }
        // An existing companion must not be silently repurposed: its abilities/autocast state are
        // part of the player's saved pet, not something a spec switch may rewrite.
        if (!PetUnchanged()) { error = "已有宠物的技能或自动施法状态发生变化，未保存半切换结果"; return false; }
        for (uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
        {
            if (slot==EQUIPMENT_SLOT_BODY || slot==EQUIPMENT_SLOT_TABARD) continue;
            Item* actual = bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot);
            if (actual != installed[slot]) { error = "最终装备槽与计划不一致"; return false; }
            if (!actual) continue;
            uint16 dest=0;
            InventoryResult const result = bot->CanEquipItem(slot,dest,actual,true);
            if (result != EQUIP_ERR_OK) { error = "最终装备不可用，部位=" + std::to_string(slot) + " 物品=" + std::to_string(actual->GetEntry()) + " 错误=" + std::to_string(uint32(result)); return false; }
            for (int gem=0;gem<MAX_GEM_SOCKETS;++gem)
                if (actual->GetProto()->Socket[gem].Color && !actual->GetEnchantmentId(EnchantmentSlot(SOCK_ENCHANTMENT_SLOT+gem)))
                { error = "缺少目标专精宝石数据"; return false; }
        }
        return true;
    }
    bool Rollback()
    {
        if (!mutated) return true;
        if (bot->GetPet() && bot->GetPet() != oldPet) bot->RemovePet(PET_SAVE_AS_DELETED);
        // Remove only items created by this transaction. Original bag items never leave their slots.
        std::set<Item*> keep;
        for (auto const& old : originalInventory) keep.insert(old.item);
        for (auto const& old : oldGear) keep.insert(old.item);
        for (auto const& current : Inventory(bot))
            if (!keep.count(current.item)) bot->DestroyItem(current.bag,current.slot,true);
        for (uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
            if (installed[slot] && !keep.count(installed[slot]) && bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot)==installed[slot])
                bot->DestroyItem(INVENTORY_SLOT_BAG_0,slot,true);
        for (auto& borrowed : borrowedGear)
        {
            if (borrowed.item->GetSlot() != NULL_SLOT)
                bot->RemoveItem(borrowed.item->GetBagSlot(), borrowed.item->GetSlot(), true);
            borrowed.enchants.Restore(borrowed.item);
            if (bot->GetItemByPos(borrowed.storage >> 8, borrowed.storage & 255)) return false;
            ItemPosCountVec destination;
            destination.push_back(ItemPosCount(borrowed.storage, 1));
            if (bot->StoreItem(destination, borrowed.item, true) != borrowed.item) return false;
        }
        std::vector<uint32> remove;
        for (auto const& spell : bot->GetSpellMap())
            if (spell.second.state != PLAYERSPELL_REMOVED && (!originalSpells.count(spell.first) || originalSpells.at(spell.first).state == PLAYERSPELL_REMOVED)) remove.push_back(spell.first);
        for (uint32 id : remove) bot->removeSpell(id,false,false);
        SetExactTalents(bot,originalTalents);
        for (auto const& spell : originalSpells)
            if (spell.second.state != PLAYERSPELL_REMOVED)
                bot->addSpell(spell.first,spell.second.active,false,spell.second.dependent,spell.second.disabled);
        for (uint32 id=0;id<sSkillLineStore.GetNumRows();++id)
            if (bot->HasSkill(id) && !originalSkills.count(id)) bot->SetSkill(id,0,0);
        for (auto const& skill : originalSkills) bot->SetSkill(skill.first,skill.second.value,skill.second.maximum,skill.second.step);
        for (auto& old : oldGear)
        {
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0,old.slot)==old.item && old.enchants.Matches(old.item)) continue;
            if (old.item->GetSlot()!=NULL_SLOT) bot->RemoveItem(old.item->GetBagSlot(),old.item->GetSlot(),true);
            old.enchants.Restore(old.item);
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0,old.slot)) return false;
            if (bot->EquipItem(uint16(INVENTORY_SLOT_BAG_0)<<8|old.slot,old.item,true)!=old.item) return false;
        }
        for (auto const& old : originalInventory)
        {
            if (bot->GetItemByPos(old.bag,old.slot)!=old.item) return false;
            old.item->SetCount(old.count);
        }
        bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
        for (uint32 form : oldForms) bot->CastSpell(bot,form,TRIGGERED_OLD_TRIGGERED);
        if (!oldFury) bot->RemoveAurasDueToSpell(25780);
        else if (!bot->HasAura(25780)) bot->CastSpell(bot,25780,TRIGGERED_OLD_TRIGGERED);
        if (oldAmmo) bot->SetAmmo(oldAmmo); else bot->RemoveAmmo();
        if (oldPet && bot->GetPet() == oldPet)
        {
            // Pet health/autocast are part of the saved companion: restore the map AND the
            // independent autocast list through ToggleAutocast, not just the map the client reads.
            if (!RestorePetCompanion()) return false;
            oldPet->SetHealth(std::min(oldPetHealth, oldPet->GetMaxHealth()));
            oldPet->SetPower(oldPetPowerType, std::min(oldPetPower, oldPet->GetMaxPower(oldPetPowerType)));
        }
        ai::dpsfsm::InvalidateSpecialization(bot->GetGUIDLow());
        ai->Reset();
        ai->UpdateTalentSpec();
        for (uint8 state=0;state<uint8(BotState::BOT_STATE_ALL);++state)
        {
            std::vector<std::string> current;
            for (auto name : ai->GetStrategies(BotState(state))) current.emplace_back(name);
            for (auto const& name : current) ai->ChangeStrategy("-"+name,BotState(state));
            for (auto const& name : originalStrategies[state]) ai->ChangeStrategy("+"+name,BotState(state));
        }
        bot->UpdateAllStats();
        bot->SetHealth(std::min(oldHealth,bot->GetMaxHealth()));
        for (uint8 power=0;power<MAX_POWERS;++power)
            bot->SetPower(Powers(power),std::min(oldPowers[power],bot->GetMaxPower(Powers(power))));
        if (!SameTalents(bot,originalTalents) || !PetUnchanged()) return false;
        for (auto const& spell : originalSpells)
            if (spell.second.state != PLAYERSPELL_REMOVED && bot->HasSpell(spell.first) == spell.second.disabled) return false;
        for (auto const& skill : originalSkills)
            if (bot->GetSkillValuePure(skill.first)!=skill.second.value || bot->GetSkillMaxPure(skill.first)!=skill.second.maximum || bot->GetSkillStep(skill.first)!=skill.second.step) return false;
        for (auto const& borrowed : borrowedGear)
            if (!borrowed.enchants.Matches(borrowed.item) || !borrowed.IdentityMatches(borrowed.item)) return false;
        std::set<uint32> restoredForms;
        for (auto aura : bot->GetAurasByType(SPELL_AURA_MOD_SHAPESHIFT)) restoredForms.insert(aura->GetId());
        if (restoredForms!=std::set<uint32>(oldForms.begin(),oldForms.end())) return false;
        for (auto const& old : oldGear)
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0,old.slot)!=old.item || !old.enchants.Matches(old.item) || !old.IdentityMatches(old.item)) return false;
        for (uint8 state=0;state<uint8(BotState::BOT_STATE_ALL);++state)
        {
            std::set<std::string> actual;
            for (auto name : ai->GetStrategies(BotState(state))) actual.emplace(name);
            if (actual!=std::set<std::string>(originalStrategies[state].begin(),originalStrategies[state].end())) return false;
        }
        return true;
    }
    Player* bot;
    PlayerbotAI* ai;
    BotSpecialization const& spec;
    uint32 weight, pathId=0;
    std::string customLink;
    PlayerbotFactory factory;
    TalentSpec originalTalents, desired;
    PlayerSpellMap originalSpells;
    std::map<uint16,SkillSnapshot> originalSkills;
    std::array<std::vector<std::string>,uint8(BotState::BOT_STATE_ALL)> originalStrategies;
    std::vector<InventorySnapshot> originalInventory;
    std::vector<OldGear> oldGear;
    std::vector<OldGear> borrowedGear;
    std::array<std::unique_ptr<Item>,EQUIPMENT_SLOT_END> newGear;
    std::array<Item*,EQUIPMENT_SLOT_END> installed{};
    std::array<Item*,EQUIPMENT_SLOT_END> retainedGear{};
    std::vector<uint32> oldForms;
    uint32 oldAmmo;
    Pet* oldPet;
    uint32 oldPetEntry = 0;
    uint32 oldPetHealth = 0;
    uint32 oldPetPower = 0;
    Powers oldPetPowerType = POWER_MANA;
    PetSpellMap oldPetSpells;
    std::vector<uint32> oldPetAutospells;
    std::array<uint32,MAX_POWERS> oldPowers{};
    uint32 oldHealth;
    bool oldFury=false,mutated=false;
    uint8 resistanceTab = 0, resistancePhase = 0;
};

bool UsesFixedBotGear(Player* bot)
{
    return bot && bot->GetSession() && bot->GetPlayerbotAI() && !bot->isRealPlayer() &&
        sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId());
}

// Fixed gear comes from the character database. A failed query keeps the
// previous database snapshot, and each equipment transaction reads a copy.
namespace
{
    struct FixedGearDbCache
    {
        std::map<uint32, FixedGearLoadout> loadouts;
        std::time_t refreshedAt = 0;
        std::size_t reportedGroups = 0;
        bool warnedUnreadable = false;
    };
    FixedGearDbCache fixedGearDb;
    std::mutex fixedGearDbMutex;

    uint32 FixedGearCacheKey(unsigned phase,unsigned classId,unsigned tab)
    {
        return (uint32(phase) << 16) | (uint32(classId) << 8) | uint32(tab);
    }

    bool FixedGearEntryPlausible(std::int32_t entry)
    {
        if (entry <= 0) return entry == 0;
        ItemPrototype const* proto = sObjectMgr.GetItemPrototype(uint32(entry));
        return proto && !(proto->Flags & ITEM_FLAG_DEPRECATED) && !proto->Duration &&
            proto->RequiredLevel <= DEFAULT_MAX_LEVEL && !proto->RequiredSkill
            && !proto->RequiredSpell && !proto->RequiredHonorRank && !proto->RequiredCityRank;
    }

    void RefreshFixedGearFromDb()
    {
        std::time_t const now = std::time(nullptr);
        if (fixedGearDb.refreshedAt && now - fixedGearDb.refreshedAt < 60) return;
        fixedGearDb.refreshedAt = now;

        std::map<uint32, FixedGearLoadout> loaded;
        std::map<uint32, uint32> slotMask;
        std::map<uint32, std::int32_t> badEntry;

        auto result = CharacterDatabase.Query("SELECT phase,`class`,tab,slot,item_entry FROM ai_playerbot_fixed_gear");
        if (!result)
        {
            if (!fixedGearDb.warnedUnreadable)
            {
                fixedGearDb.warnedUnreadable = true;
                sLog.outError("[FIXED-GEAR] 无法读取 ai_playerbot_fixed_gear，保留上次读取结果");
            }
            return;
        }
        fixedGearDb.warnedUnreadable = false;

        do
        {
            Field* fields = result->Fetch();
            uint32 const phase = fields[0].GetUInt32();
            uint32 const classId = fields[1].GetUInt32();
            uint32 const tab = fields[2].GetUInt32();
            uint32 const slot = fields[3].GetUInt32();
            std::int32_t const entry = fields[4].GetInt32();
            if (phase >= MAX_GEAR_PROGRESSION_LEVEL || !classId || classId >= MAX_CLASSES ||
                tab > 3 || slot >= EQUIPMENT_SLOT_END)
                continue;

            uint32 const key = FixedGearCacheKey(phase,classId,tab);
            auto cur = loaded.find(key);
            if (cur == loaded.end())
            {
                FixedGearLoadout fresh{};
                fresh.phase = phase; fresh.classId = classId; fresh.tab = tab;
                for (std::int32_t& item : fresh.items) item = -1;
                cur = loaded.emplace(key,fresh).first;
            }
            cur->second.items[slot] = entry;
            slotMask[key] |= (uint32(1) << slot);
            bool const optional = slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD
                || slot == EQUIPMENT_SLOT_OFFHAND;
            if ((!FixedGearEntryPlausible(entry) || (!entry && !optional)) && !badEntry.count(key))
                badEntry[key] = entry;
        } while (result->NextRow());

        uint32 const fullMask = (uint32(1) << EQUIPMENT_SLOT_END) - 1;
        for (auto it = loaded.begin(); it != loaded.end(); )
        {
            uint32 const key = it->first;
            if (slotMask[key] == fullMask && !badEntry.count(key)) { ++it; continue; }

            sLog.outError("[FIXED-GEAR] rejected phase=%u class=%u tab=%u slotMask=%u badItem=%d",
                it->second.phase, it->second.classId, it->second.tab, slotMask[key],
                badEntry.count(key) ? badEntry.at(key) : -1);
            it = loaded.erase(it);
        }

        // Plans are bound to every socket-bearing item, never to a slot alone.
        // An incomplete/stale group does not affect its equipment snapshot.
        std::map<uint32, uint32> gemSlots;
        std::set<uint32> badGems;
        auto gems = CharacterDatabase.Query("SELECT phase,`class`,tab,slot,item_entry,enchant_1,enchant_2,enchant_3 FROM ai_playerbot_fixed_gems");
        if (gems)
        {
            do
            {
                Field* fields = gems->Fetch();
                uint32 const key = FixedGearCacheKey(fields[0].GetUInt32(), fields[1].GetUInt32(), fields[2].GetUInt32());
                auto group = loaded.find(key);
                uint32 const slot = fields[3].GetUInt32();
                if (group == loaded.end() || slot >= EQUIPMENT_SLOT_END) continue;
                auto& loadout = group->second;
                uint32 const entry = fields[4].GetUInt32();
                ItemPrototype const* proto = sObjectMgr.GetItemPrototype(entry);
                if (!proto || loadout.items[slot] != int32(entry) || (gemSlots[key] & (uint32(1) << slot)))
                { badGems.insert(key); continue; }
                gemSlots[key] |= uint32(1) << slot;
                for (uint32 index = 0; index < MAX_GEM_SOCKETS; ++index)
                {
                    uint32 const id = fields[5 + index].GetUInt32();
                    SpellItemEnchantmentEntry const* enchant = sSpellItemEnchantmentStore.LookupEntry(id);
                    ItemPrototype const* gem = enchant ? sObjectMgr.GetItemPrototype(enchant->GemID) : nullptr;
                    GemPropertiesEntry const* properties = gem ? sGemPropertiesStore.LookupEntry(gem->GemProperties) : nullptr;
                    uint32 const color = proto->Socket[index].Color;
                    if ((!color && id) || (color && (!properties || properties->spellitemenchantement != id ||
                        bool(color & SOCKET_COLOR_META) != bool(properties->color & SOCKET_COLOR_META))))
                        badGems.insert(key);
                    loadout.gems[slot][index] = id;
                }
            } while (gems->NextRow());
        }
        for (auto& group : loaded)
        {
            auto& loadout = group.second;
            uint32 expected = 0;
            uint32 revision = 2166136261u;
            for (uint32 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
            {
                ItemPrototype const* proto = sObjectMgr.GetItemPrototype(loadout.items[slot]);
                if (proto)
                    for (uint32 index = 0; index < MAX_GEM_SOCKETS; ++index)
                        if (proto->Socket[index].Color) expected |= uint32(1) << slot;
                revision = (revision ^ uint32(loadout.items[slot])) * 16777619u;
                for (uint32 id : loadout.gems[slot]) revision = (revision ^ id) * 16777619u;
            }
            if (expected && gemSlots[group.first] == expected && !badGems.count(group.first))
                loadout.gemRevision = revision ? revision : 1;
        }
        fixedGearDb.loadouts.swap(loaded);
        if (fixedGearDb.reportedGroups != fixedGearDb.loadouts.size())
        {
            fixedGearDb.reportedGroups = fixedGearDb.loadouts.size();
            sLog.outString("[FIXED-GEAR] loaded %u database loadouts", uint32(fixedGearDb.loadouts.size()));
        }
    }
}

std::optional<FixedGearLoadout> FindFixedGearLoadout(unsigned phase, unsigned classId, unsigned tab, Player const& bot)
{
    std::scoped_lock lock(fixedGearDbMutex);
    RefreshFixedGearFromDb();
    bool const arcane = phase == 1 && ArcaneSet(tab);
    bool const collector = classId == CLASS_PALADIN && tab == HydrossCollectorTab;
    bool const resistance = classId == CLASS_DRUID && (tab == HydrossFrostTab || tab == HydrossNatureTab
        || (phase == 2 && tab == HyjalFireTab));
    unsigned const normalTankTab = classId == CLASS_DRUID ? 3 : classId == CLASS_PALADIN ? 1 : 2;
    unsigned const baseTab = arcane ? (tab == SolarianTankTab ? normalTankTab : tab - SolarianFirstTab)
                                    : collector ? 1 : resistance ? 3 : tab;
    auto const found = fixedGearDb.loadouts.find(FixedGearCacheKey(phase, classId, baseTab));
    if (found == fixedGearDb.loadouts.end()) return std::nullopt;
    FixedGearLoadout loadout = found->second;
    if (!resistance && !collector && !arcane) return loadout;

    // Preserve the phase's tank set in the slots without resistance gear.
    // Every replacement is unsocketed, so the remaining fixed gem rows still apply.
    using SlotItem = std::pair<uint8, uint32>;
    static constexpr SlotItem frost[] = {
        {EQUIPMENT_SLOT_HEAD, 23020}, {EQUIPMENT_SLOT_NECK, 24093},
        {EQUIPMENT_SLOT_CHEST, 22661}, {EQUIPMENT_SLOT_LEGS, 22701},
        {EQUIPMENT_SLOT_WRISTS, 22663}, {EQUIPMENT_SLOT_HANDS, 22662},
        {EQUIPMENT_SLOT_FINGER1, 31398}, {EQUIPMENT_SLOT_FINGER2, 22707},
        {EQUIPMENT_SLOT_BACK, 22658}
    };
    static constexpr SlotItem nature[] = {
        {EQUIPMENT_SLOT_HEAD, 22759}, {EQUIPMENT_SLOT_NECK, 24095},
        {EQUIPMENT_SLOT_SHOULDERS, 20633}, {EQUIPMENT_SLOT_CHEST, 15075},
        {EQUIPMENT_SLOT_WAIST, 22761}, {EQUIPMENT_SLOT_LEGS, 20703},
        {EQUIPMENT_SLOT_FEET, 22760}, {EQUIPMENT_SLOT_WRISTS, 21708},
        {EQUIPMENT_SLOT_HANDS, 21682}, {EQUIPMENT_SLOT_FINGER1, 31399},
        {EQUIPMENT_SLOT_FINGER2, 20600}, {EQUIPMENT_SLOT_BACK, 22660}
    };
    auto apply = [&](auto const& slots)
    {
        for (auto const& [slot, entry] : slots)
        {
            loadout.items[slot] = entry;
            std::fill(std::begin(loadout.gems[slot]), std::end(loadout.gems[slot]), 0);
        }
    };
    if (arcane)
    {
        static constexpr SlotItem soak[] = {
            {EQUIPMENT_SLOT_HEAD, 24689}, {EQUIPMENT_SLOT_NECK, 24098},
            {EQUIPMENT_SLOT_SHOULDERS, 21864}, {EQUIPMENT_SLOT_CHEST, 21868},
            {EQUIPMENT_SLOT_WAIST, 24685}, {EQUIPMENT_SLOT_LEGS, 24690},
            {EQUIPMENT_SLOT_FEET, 21867}, {EQUIPMENT_SLOT_WRISTS, 21866},
            {EQUIPMENT_SLOT_HANDS, 21863}, {EQUIPMENT_SLOT_FINGER1, 30825},
            {EQUIPMENT_SLOT_FINGER2, 25057}, {EQUIPMENT_SLOT_TRINKET1, 31113},
            {EQUIPMENT_SLOT_BACK, 30831}
        };
        apply(soak);
        loadout.tab = tab;
        return loadout;
    }
    if (collector)
    {
        static constexpr SlotItem mixed[] = {
            {EQUIPMENT_SLOT_HEAD, 31371}, {EQUIPMENT_SLOT_NECK, 24093},
            {EQUIPMENT_SLOT_LEGS, 31367}, {EQUIPMENT_SLOT_FINGER1, 31398},
            {EQUIPMENT_SLOT_FINGER2, 31399}, {EQUIPMENT_SLOT_TRINKET1, 27896},
            {EQUIPMENT_SLOT_BACK, 28301}
        };
        apply(mixed);
        loadout.tab = tab;
        return loadout;
    }
    if (phase == 1 || tab == HyjalFireTab)
    {
        // Shared Dragonhawk and Amber suffix pools. The fire ring gives 30
        // in place of the frost/nature rings' 35 resistance.
        SlotItem const protection[] = {
            {EQUIPMENT_SLOT_HEAD, 24802}, {EQUIPMENT_SLOT_NECK, 33296},
            {EQUIPMENT_SLOT_SHOULDERS, 24804}, {EQUIPMENT_SLOT_CHEST, 24800},
            {EQUIPMENT_SLOT_LEGS, 24803}, {EQUIPMENT_SLOT_WRISTS, 24805},
            {EQUIPMENT_SLOT_HANDS, 24801}, {EQUIPMENT_SLOT_BACK, 25043},
            {EQUIPMENT_SLOT_FINGER1, tab == HyjalFireTab ? 31746u : tab == HydrossFrostTab ? 31398u : 31399u},
            {EQUIPMENT_SLOT_FINGER2, 25057}
        };
        apply(protection);
    }
    else if (tab == HydrossFrostTab) apply(frost);
    else apply(nature);

    // These trinkets and the head/chest enchants supply 104 resilience. With
    // Survival of the Fittest this covers a level 73 boss at base defense skill.
    SlotItem const trinkets[] = {
        {EQUIPMENT_SLOT_TRINKET1, bot.GetTeam() == ALLIANCE ? 37864u : 37865u},
        {EQUIPMENT_SLOT_TRINKET2, 29181} // Timelapse Shard
    };
    apply(trinkets);
    loadout.tab = tab;
    return loadout;
}

std::optional<FixedGearLoadout> FindFixedGearGemLoadout(Player* bot, unsigned weight)
{
    if (!UsesFixedBotGear(bot) || bot->GetLevel() < DEFAULT_MAX_LEVEL) return std::nullopt;
    for (auto const& spec : specs)
        if (spec.classId == bot->getClass() && sRandomItemMgr.GetSpecId(spec.classId, spec.gearName) == weight)
            return FindFixedGearLoadout(FixedBotGearPhase(bot), spec.classId, FixedEquipmentTab(bot, spec), *bot);
    return std::nullopt;
}

uint8 FixedBotGearPhase(Player* bot)
{
    uint8 phase = sPlayerbotAIConfig.gearProgressionDefaultPhase;
    Map const* map = bot ? bot->FindMap() : nullptr;
    if (map && map->IsDungeon())
    {
        auto found = sPlayerbotAIConfig.gearProgressionInstancePhases.find(bot->GetMapId());
        if (found != sPlayerbotAIConfig.gearProgressionInstancePhases.end()) phase = found->second;
    }
    return phase < MAX_GEAR_PROGRESSION_LEVEL ? phase : 0;
}

BotSpecialization const* GearSpecialization(Player* bot)
{
    if (!bot || !bot->GetPlayerbotAI()) return nullptr;
    if (BotSpecialization const* explicitSpec = ExplicitProfile(bot)) return explicitSpec;
    return PlayerSpecialization(bot);
}

BotSpecialization const* PlayerSpecialization(Player* player)
{
    if (!player) return nullptr;
    uint8 const tab = AiFactory::GetPlayerSpecTab(player);
    bool const human = !player->GetPlayerbotAI() || player->GetPlayerbotAI()->IsRealPlayer();
    bool const tank = human ? (AiFactory::GetPlayerRoles(player) & BOT_ROLE_TANK) != 0 : PlayerbotAI::IsTank(player);
    for (auto const& profile : specs)
    {
        if (profile.classId != player->getClass() || profile.talentTab != tab) continue;
        if (profile.classId == CLASS_DRUID && tab == 1 &&
            ((profile.role == Tank) != tank)) continue;
        return &profile;
    }
    return nullptr;
}

// [2026-12-06 站长口径] **随机天赋的 bot 一个都不保留**：登录/重排策略时把天赋校验到 premade。
//   证据：线上 264 个 70 级法师里只有 32 个有 premade specLink，其余是随机点出来的混合天赋
//   （Aaraik：36 奥 / 0 火 / 25 冰，配任何一套 premade 都对不上），火法循环因此没有强化灼烧，
//   整场只放火球、不补灼烧。
//   目标系的选择：
//     · 有显式专精档（玩家 .添加 / 固定装备）⇒ 用该专精的 premade；
//     · 没有 ⇒ 按当前点数最多的天赋页取同系 premade（不改变它原本想玩的系）。
//   完全复用现成的 TalentSpec / SameTalents / SetExactTalents，不另写点天赋逻辑。
bool RepairPremadeTalents(Player* bot, std::string& error)
{
    error.clear();
    if (!bot || !bot->GetPlayerbotAI() || !bot->IsInWorld() || bot->GetLevel() < 10 || bot->IsInCombat())
        return false;

    bool const mage = bot->getClass() == CLASS_MAGE;
    // ResetStrategies also runs inside explicit specialization transactions.
    // Their selectors have not been published yet, and the new tree may be custom.
    if (mage && (!UsesFixedBotGear(bot) || bot->GetPlayerbotAI()->IsRealPlayer()
        || RandomItemMgr::CurrentSpecOverride().first == bot
        || sRandomPlayerbotMgr.GetValue(bot, "specQuarantine")))
        return false;

    BotSpecialization const* spec = GearSpecialization(bot);
    if (!spec)
        return false;

    // 失败日志 60 秒一次/每 bot，避免 StrategyReset 频繁调用时刷屏。
    static thread_local std::map<uint32, uint32> lastErrorAt;
    auto fail = [&](std::string const& msg)
    {
        error = msg;
        uint32 const now = WorldTimer::getMSTime();
        uint32& last = lastErrorAt[bot->GetGUIDLow()];
        if (last && WorldTimer::getMSTimeDiff(last, now ? now : 1) < 60000)
            return false;
        last = now ? now : 1;
        sLog.outError("[BOTSPEC] %s(guid=%u) 天赋体检未完成：%s", bot->GetName(), bot->GetGUIDLow(), msg.c_str());
        return false;
    };

    TalentPath const* path = nullptr;
    for (auto const& candidate : sPlayerbotAIConfig.classSpecs[spec->classId].talentPath)
        if (candidate.name == spec->premade) { path = &candidate; break; }
    if (!path || path->talentSpec.empty())
        return fail(std::string("缺少 premade 天赋模板：") + std::string(spec->premade));

    TalentSpec const* selected = nullptr;
    for (auto const& candidate : path->talentSpec)
        if (!selected || candidate.points > selected->points) selected = &candidate;

    TalentSpec desired = *selected;
    desired.CropTalents(bot);
    bool const current = SameTalents(bot, desired);
    std::string replacement;
    if (mage)
    {
        // Pre-2026-12-26 TBC defaults in arcane/fire/frost order. Only parse
        // these trusted links, never arbitrary saved player data.
        static constexpr char const* previous[] = {
            "2500052300030150330125--053500031003001",
            "230001-505002302320330053125-203302001",
            "230005--0535323310033010251551"
        };
        uint32 const number = sRandomPlayerbotMgr.GetValue(bot, "specNo");
        uint32 const weight = sRandomItemMgr.GetExplicitSpecId(bot);
        std::string const saved = sRandomPlayerbotMgr.GetData(bot->GetGUIDLow(), "specLink");
        if (spec->talentTab >= 3 || path->id != spec->talentTab
            || (weight && weight != sRandomItemMgr.GetSpecId(CLASS_MAGE, spec->gearName))
            || (number && number != uint32(path->id + 1)) || (!number && !saved.empty()))
            return false;
        if (current && (saved.empty() || saved == desired.GetTalentLink())) return false;

        char const* prior = previous[spec->talentTab];
        TalentSpec legacy(&sPlayerbotAIConfig.classSpecs[CLASS_MAGE].baseSpec, prior);
        legacy.CropTalents(bot);
        if (!saved.empty() && saved != prior && saved != legacy.GetTalentLink()) return false;
        if (!current && !SameTalents(bot, legacy)) return false;
        replacement = desired.GetTalentLink();
        if (current && saved != replacement)
            sRandomPlayerbotMgr.SetValue(bot, "specLink", 1, replacement);
    }
    if (current) return false;

    SetExactTalents(bot, desired);
    if (!SameTalents(bot, desired))
        return fail(std::string("天赋重刷校验失败：") + std::string(spec->premade));

    bot->UpdateFreeTalentPoints(false);
    bot->GetPlayerbotAI()->UpdateTalentSpec();
    ai::dpsfsm::InvalidateSpecialization(bot->GetGUIDLow());
    bot->SaveToDB();
    if (mage) sRandomPlayerbotMgr.SetValue(bot, "specLink", 1, replacement);
    sLog.outError("[BOTSPEC] %s(guid=%u) 天赋重刷为 premade：%s %s",
        bot->GetName(), bot->GetGUIDLow(), path->name.c_str(), desired.formatSpec(spec->classId).c_str());
    return true;
}

namespace
{
    bool SyncRogueExposeTalents(Player* bot, std::string& error, bool& changed)
    {
        changed = false;
        if (bot->getClass() != CLASS_ROGUE || bot->HasSpell(14169)) return true;
        if (!bot->IsInWorld() || !bot->FindMap())
        { error = "盗贼强化破甲同步等待角色进入地图"; return false; }

        uint32 const stored = sRandomPlayerbotMgr.GetValue(bot, "specNo");
        TalentPath const* path = nullptr;
        for (auto const& candidate : sPlayerbotAIConfig.classSpecs[CLASS_ROGUE].talentPath)
            if (stored && candidate.id == int(stored - 1)) { path = &candidate; break; }
        if (!path || path->talentSpec.empty())
        { error = "盗贼强化破甲同步缺少原天赋模板编号，保留现有天赋"; return false; }

        TalentSpec const* selected = nullptr;
        for (auto const& candidate : path->talentSpec)
            if (!selected || candidate.points > selected->points) selected = &candidate;
        TalentSpec desired = *selected;
        desired.CropTalents(bot);
        desired.points = 0;
        for (auto const& entry : desired.talents)
            desired.points += entry.rank;
        std::ostringstream details;
        if (desired.points != bot->CalculateTalentsPoints() || !desired.CheckTalents(bot, &details))
        { error = "盗贼原天赋模板未完整配置强化破甲：" + details.str(); return false; }
        bool improvedExpose = false;
        for (auto const& entry : desired.talents)
            if (entry.rank > 0 && entry.talentInfo->RankID[entry.rank - 1] == 14169) improvedExpose = true;
        if (!improvedExpose)
        { error = "盗贼原天赋模板未完整配置强化破甲"; return false; }

        PlayerbotAI* ai = bot->GetPlayerbotAI();
        TalentSpec const original(bot);
        PlayerSpellMap const originalSpells = bot->GetSpellMap();
        uint32 const oldHealth = bot->GetHealth();
        std::array<uint32, MAX_POWERS> oldPowers{};
        for (uint8 power = 0; power < MAX_POWERS; ++power) oldPowers[power] = bot->GetPower(Powers(power));
        SetExactTalents(bot, desired);
        bool const okay = SameTalents(bot, desired) && bot->HasSpell(14169);
        if (!okay)
        {
            std::vector<uint32> remove;
            for (auto const& spell : bot->GetSpellMap())
                if (spell.second.state != PLAYERSPELL_REMOVED && (!originalSpells.count(spell.first)
                    || originalSpells.at(spell.first).state == PLAYERSPELL_REMOVED)) remove.push_back(spell.first);
            for (uint32 id : remove) bot->removeSpell(id, false, false);
            SetExactTalents(bot, original);
            for (auto const& spell : originalSpells)
                if (spell.second.state != PLAYERSPELL_REMOVED)
                    bot->addSpell(spell.first, spell.second.active, false, spell.second.dependent, spell.second.disabled);
            error = "盗贼强化破甲同步校验失败，已恢复原天赋";
            if (!SameTalents(bot, original))
            {
                sRandomPlayerbotMgr.SetValue(bot, "specQuarantine", 1);
                ai->ChangeStrategy("+stay,-follow", BotState::BOT_STATE_ALL);
                ai->SetActionDuration(60000);
                error = "盗贼强化破甲同步恢复校验失败，角色已隔离";
            }
        }
        ai->UpdateTalentSpec();
        ai::dpsfsm::InvalidateSpecialization(bot->GetGUIDLow());
        bot->UpdateAllStats();
        bot->SetHealth(std::min(oldHealth, bot->GetMaxHealth()));
        for (uint8 power = 0; power < MAX_POWERS; ++power)
            bot->SetPower(Powers(power), std::min(oldPowers[power], bot->GetMaxPower(Powers(power))));
        if (!okay) return false;

        // Keep the original path number, equipment and strategies. Only refresh
        // its exact talent allocation and persisted link after verification.
        sRandomPlayerbotMgr.SetValue(bot, "specLink", 1, desired.GetTalentLink());
        TalentSpec::SetPublicNote(bot);
        bot->SaveToDB();
        changed = true;
        return true;
    }
}

namespace
{
    using FixedGearRefreshStamp = std::array<uint32,4+EQUIPMENT_SLOT_END*(MAX_GEM_SOCKETS+2)>;
    std::mutex fixedGearRefreshMutex;
    std::map<uint32,FixedGearRefreshStamp> fixedGearRefresh;

    bool FixedGearRefreshSnapshot(Player* bot,uint32 weight,uint32 loadout,FixedGearRefreshStamp& stamp,uint32 gemRevision=0)
    {
        stamp={};stamp[0]=weight;stamp[1]=loadout;stamp[2]=bot->GetLevel();
        stamp[3]=bool(sRandomPlayerbotMgr.GetValue(bot,"metaGemColorsPlanned"));
        stamp[3]^=gemRevision;
        bool complete=true;
        for(uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
        {
            if(slot==EQUIPMENT_SLOT_BODY || slot==EQUIPMENT_SLOT_TABARD)continue;
            if(Item* item=bot->GetItemByPos(INVENTORY_SLOT_BAG_0,slot))
            {
                size_t const offset=4+slot*(MAX_GEM_SOCKETS+2);
                stamp[offset]=item->GetEntry();stamp[offset+1]=item->IsBroken();
                for(uint32 i=0;i<MAX_GEM_SOCKETS;++i)
                {
                    uint32 const gem=item->GetEnchantmentId(EnchantmentSlot(SOCK_ENCHANTMENT_SLOT+i));
                    stamp[offset+2+i]=gem;
                    if(!item->IsBroken() && item->GetProto()->Socket[i].Color && !gem)complete=false;
                }
            }
        }
        return complete;
    }
}

bool IsFixedGearUpdateTemporarilyBlocked(Player const* bot)
{
    return !bot->IsAlive() || bot->IsInCombat() || bot->IsTaxiFlying() ||
        // Spirit of Redemption leaves the priest alive and out of combat,
        // but Player::CanEquipItem still forbids equipment changes.
        bot->HasAuraType(SPELL_AURA_SPIRIT_OF_REDEMPTION) ||
        bot->IsBeingTeleported() || bot->IsNonMeleeSpellCasted(false);
}

bool ResistanceGearReady(Player* bot)
{
    if (!UsesFixedBotGear(bot) || bot->GetLevel() < DEFAULT_MAX_LEVEL) return true;
    auto const* spec = GearSpecialization(bot);
    if (!spec) return true;
    uint8 const tab = FixedEquipmentTab(bot, *spec);
    // A blocked refresh must not acknowledge a former receiver in stale gear.
    if (bot->GetMapId() == 550 && !ArcaneSet(tab) && ai::solarian::WearingArcaneSet(bot)) return false;
    if (!IsResistanceTab(spec->classId, tab)) return true;
    uint8 const phase = FixedBotGearPhase(bot);
    auto const loadout = FindFixedGearLoadout(phase, spec->classId, tab, *bot);
    if (!loadout) return false;
    for (uint8 slot = 0; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD) continue;
        Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if ((item ? item->GetEntry() : 0) != uint32(loadout->items[slot])) return false;
        if (!MatchesResistanceSuffix(item, tab, phase) || !HasResistanceEnchant(item, slot, tab, phase)) return false;
    }
    if (ArcaneSet(tab))
    {
        int32 const arcane = bot->GetResistance(SPELL_SCHOOL_ARCANE);
        if (PlayerbotAI::PullAdmissionTraceEnabled())
            sLog.outString("[SOLARIAN-SOAK] instance=%u guid=%u arcane=%d hp=%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), arcane, bot->GetMaxHealth());
        return arcane >= 415;
    }
    if (bot->GetMapId() == 550 && spec->classId == CLASS_WARLOCK && tab == WarlockFireTab
        && PlayerbotAI::PullAdmissionTraceEnabled())
        sLog.outString("[KAEL-FIRE] instance=%u guid=%u fire=%d hp=%u",
            bot->GetInstanceId(), bot->GetGUIDLow(), bot->GetResistance(SPELL_SCHOOL_FIRE), bot->GetMaxHealth());
    return true;
}

bool UpdateFixedBotGear(Player* bot, std::string& error)
{
    error.clear();
    if (!UsesFixedBotGear(bot) || bot->GetLevel() < DEFAULT_MAX_LEVEL) return false;
    if (IsFixedGearUpdateTemporarilyBlocked(bot))
    { error = "固定换装需存活、脱战且未施法/传送"; return false; }
    if (sRandomPlayerbotMgr.GetValue(bot,"specQuarantine"))
    { error = "角色处于专精隔离，无法应用固定装备"; return false; }
    bool talentsChanged = false;
    if (!SyncRogueExposeTalents(bot, error, talentsChanged)) return false;
    BotSpecialization const* spec = GearSpecialization(bot);
    if (!spec) { error = "无法确定固定装备专精"; return false; }
    uint8 const phase = FixedBotGearPhase(bot);
    uint8 const tab = FixedEquipmentTab(bot, *spec);
    auto const loadout=FindFixedGearLoadout(phase,spec->classId,tab,*bot);
    if (!loadout) { error="缺少固定装备套装"; return false; }
    uint32 const weight=sRandomItemMgr.GetSpecId(spec->classId,spec->gearName);
    if (!weight) { error="缺少固定专精权重"; return false; }
    uint32 const key=FixedGearCacheKey(phase,spec->classId,tab);
    bool const replanMeta=!sRandomPlayerbotMgr.GetValue(bot,"metaGemColorsPlanned");
    FixedGearRefreshStamp stamp;
    bool const complete=FixedGearRefreshSnapshot(bot,weight,key,stamp,loadout->gemRevision);
    bool const resistance = IsResistanceTab(spec->classId, tab);
    bool matches = true;
    for (uint8 slot=0;slot<EQUIPMENT_SLOT_END;++slot)
    {
        if (slot==EQUIPMENT_SLOT_BODY || slot==EQUIPMENT_SLOT_TABARD) continue;
        int32 const entry=loadout->items[slot];
        if (entry < 0 || uint32(entry) != stamp[4+slot*(MAX_GEM_SOCKETS+2)]) matches=false;
        if (resistance)
        {
            Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!MatchesResistanceSuffix(item, tab, phase) || !HasResistanceEnchant(item, slot, tab, phase))
                matches = false;
        }
    }
    if(matches && complete && !replanMeta)
    {
        std::lock_guard<std::mutex> lock(fixedGearRefreshMutex);
        auto const previous=fixedGearRefresh.find(bot->GetGUIDLow());
        if(previous!=fixedGearRefresh.end() && previous->second==stamp)return talentsChanged;
    }
    if (matches)
    {
        RandomItemMgr::SpecScope const scope(bot, weight);
        bool const changed = PlayerbotFactory::FillGems(bot, true, replanMeta) != 0;
        if (changed)
            bot->SaveToDB();
        if (replanMeta)
            sRandomPlayerbotMgr.SetValue(bot, "metaGemColorsPlanned", 1, "", INT32_MAX);
        // Missing sockets keep the existing retry behavior. A settled loadout
        // needs only an input comparison on subsequent ready checks.
        if((changed || replanMeta)?FixedGearRefreshSnapshot(bot,weight,key,stamp,loadout->gemRevision):complete)
        {
            std::lock_guard<std::mutex> lock(fixedGearRefreshMutex);
            fixedGearRefresh[bot->GetGUIDLow()]=stamp;
        }
        return changed || talentsChanged;
    }
    SpecializationTransaction transaction(bot,*spec,weight,"");
    return transaction.RunGear(error);
}

bool ApplyBotSpecialization(Player* bot, BotSpecialization const& spec, std::string& error)
{
    return ApplyBotSpecializationTalents(bot,spec,"",error);
}

static bool ApplyProfile(Player* bot, BotSpecialization const& spec, std::string const& link, std::string& error, bool requested)
{
    error.clear();
    if (!bot || !bot->GetSession() || !bot->GetPlayerbotAI() || bot->isRealPlayer() || bot->getClass()!=spec.classId ||
        !sPlayerbotAIConfig.IsInRandomAccountList(bot->GetSession()->GetAccountId()))
    { error = "仅服务器公共机器人可以切换专精，不能修改玩家角色"; return false; }
    if (sRandomPlayerbotMgr.GetValue(bot,"specQuarantine"))
    { error = "该机器人已隔离，需管理员完成恢复后才能使用"; return false; }
    if (!bot->IsAlive() || bot->IsInCombat() || bot->IsTaxiFlying() || bot->IsBeingTeleported() || bot->InBattleGround() || bot->IsNonMeleeSpellCasted(false))
    { error = "请在机器人存活、脱战且未传送或施法时切换专精"; return false; }
    uint32 weight=sRandomItemMgr.GetSpecId(spec.classId,spec.gearName);
    if (!weight) { error=std::string("缺少目标专精装备权重：")+spec.name; return false; }

    // [spec-lock 2026-12-08 站长口径] bot 天赋不允许被自动化流程改掉：
    //   测试场景 / 招募 / 随机化都走 link 为空的路径（`ApplyBotSpecialization`），会把 specWeight/specNo
    //   写回并重排天赋 —— 实测 12-05 20:31、12-06 23:0x、12-07 多次把 roster 的熊/奶德改成了猫德/元素。
    //   现在：已有显式专精且目标不同 ⇒ 直接拒绝；GM 用天赋链接点名（link 非空）仍可切换；
    //   队长显式招募和切换可更换专精，旧锁保留到事务校验通过。
    uint32 const currentWeight = sRandomItemMgr.GetExplicitSpecId(bot);
    if (!requested && link.empty() && currentWeight && currentWeight != weight)
    {
        error = "该机器人专精已锁定（specWeight=" + std::to_string(currentWeight) +
                "），拒绝切换为 " + spec.name;
        return false;
    }
    ClearRetiredGear(bot);
    SpecializationTransaction transaction(bot,spec,weight,link);
    return transaction.Run(error);
}

bool ApplyBotSpecializationTalents(Player* bot, BotSpecialization const& spec, std::string const& link, std::string& error)
{
    return ApplyProfile(bot, spec, link, error, false);
}

bool ApplyRequestedBotSpecialization(Player* bot, BotSpecialization const& spec, std::string& error)
{
    return ApplyProfile(bot, spec, "", error, true);
}
}
