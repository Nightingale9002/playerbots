#include "playerbot/playerbot.h"
#include "ImbueAction.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/PartySupply.h"
#include "playerbot/PlayerbotFactory.h"
#include "playerbot/AiFactory.h"
#include "playerbot/WeaponEnchantPolicy.h"

using namespace ai;

ItemPrototype const* ai::SelectWeaponConsumable(PlayerbotAI* ai, Item* weapon, bool useOil)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !weapon || !weapon->GetProto() || weapon->GetProto()->Class != ITEM_CLASS_WEAPON)
        return nullptr;

    if (Item* stocked = useOil ? ai->FindOilFor(weapon) : ai->FindStoneFor(weapon))
    {
        ItemPrototype const* proto = stocked->GetProto();
        if (proto->ItemId != CONSUM_ID_ELEMENTAL_SHARPENING_STONE || bot->GetInstanceId() != 0)
            return proto;
    }
    if (!ai->HasCheat(BotCheatMask::item) || bot->isRealPlayer())
        return nullptr;

    auto firstUsable = [bot](std::initializer_list<uint32> ids) -> ItemPrototype const*
    {
        for (uint32 id : ids)
        {
            if (id == CONSUM_ID_ELEMENTAL_SHARPENING_STONE && bot->GetInstanceId() == 0)
                continue;
            ItemPrototype const* proto = sObjectMgr.GetItemPrototype(id);
            if (proto && bot->CanUseItem(proto) == EQUIP_ERR_OK)
                return proto;
        }
        return nullptr;
    };

    auto const kind = weaponenchant::ForSpec(bot->getClass(), AiFactory::GetPlayerSpecTab(bot));
    if (useOil)
    {
        if (kind == weaponenchant::Kind::WizardOil)
            return firstUsable({CONSUM_ID_SUPERIOR_WIZARD_OIL, CONSUM_ID_BRILLIANT_WIZARD_OIL,
                CONSUM_ID_WIZARD_OIL, CONSUM_ID_LESSER_WIZARD_OIL, CONSUM_ID_MINOR_WIZARD_OIL});
        if (kind == weaponenchant::Kind::ManaOil)
            return firstUsable({CONSUM_ID_SUPERIOR_MANA_OIL, CONSUM_ID_BRILLIANT_MANA_OIL,
                CONSUM_ID_LESSER_MANA_OIL, CONSUM_ID_MINOR_MANA_OIL});
        return nullptr;
    }
    if (kind != weaponenchant::Kind::Stone)
        return nullptr;
    switch (weapon->GetProto()->SubClass)
    {
        case ITEM_SUBCLASS_WEAPON_SWORD:
        case ITEM_SUBCLASS_WEAPON_SWORD2:
        case ITEM_SUBCLASS_WEAPON_AXE:
        case ITEM_SUBCLASS_WEAPON_AXE2:
        case ITEM_SUBCLASS_WEAPON_DAGGER:
            return firstUsable({CONSUM_ID_ADAMANTITE_SHARPENING_STONE, CONSUM_ID_FEL_SHARPENING_STONE,
                CONSUM_ID_ELEMENTAL_SHARPENING_STONE, CONSUM_ID_DENSE_SHARPENING_STONE,
                CONSUM_ID_SOL_SHARPENING_STONE, CONSUM_ID_HEAVY_SHARPENING_STONE,
                CONSUM_ID_COARSE_SHARPENING_STONE, CONSUM_ID_ROUGH_SHARPENING_STONE});
        case ITEM_SUBCLASS_WEAPON_MACE:
        case ITEM_SUBCLASS_WEAPON_MACE2:
            return firstUsable({CONSUM_ID_ADAMANTITE_WEIGHTSTONE, CONSUM_ID_FEL_WEIGHTSTONE,
                CONSUM_ID_DENSE_WEIGHTSTONE, CONSUM_ID_SOLID_WEIGHTSTONE,
                CONSUM_ID_HEAVY_WEIGHTSTONE, 3240u, CONSUM_ID_ROUGH_WEIGHTSTONE});
        default:
            return nullptr;
    }
}

bool ImbueWithStoneAction::Execute(Event& event)
{
    Player* requester = event.getOwner();
    if (bot->IsInCombat() || bot->GetLevel() > 70)
        return false;

    // remove stealth
    if (bot->HasAura(SPELL_AURA_MOD_STEALTH))
        bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_STEALTH);

    // hp check
    if (bot->getStandState() != UNIT_STAND_STATE_STAND)
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    bool allowMainhand = true;

#ifndef MANGOSBOT_TWO
    // Check if shaman +30 lvl (non-WOTLK)

    if (bot->getClass() == CLASS_SHAMAN && bot->GetLevel() > 30)
        allowMainhand = false;

    if (bot->GetGroup())
    {
        Group* group = bot->GetGroup();
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsInWorld() || !group->SameSubGroup(bot, member))
                continue;

            if (member->getClass() == CLASS_SHAMAN && member->GetLevel() > 32)
            {
                allowMainhand = false;
                break;
            }
        }
    }
#endif

    // Mainhand
    if (allowMainhand)
    {
        Item* mainWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
        if (mainWeapon && mainWeapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) == 0)
        {
            ItemPrototype const* stone = SelectWeaponConsumable(ai, mainWeapon, false);

            if (stone)
                return UseItem(requester, stone->ItemId, mainWeapon);
        }
    }

    // Offhand
    Item* secondaryWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    if (secondaryWeapon && secondaryWeapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) == 0)
    {
        ItemPrototype const* stone = SelectWeaponConsumable(ai, secondaryWeapon, false);

        if (stone)
            return UseItem(requester, stone->ItemId, secondaryWeapon);
    }

    return false;
}

bool ImbueWithStoneAction::isUseful()
{
    bool allowMainhand = true;

    if (bot->GetLevel() > 70)
        return false;

#ifndef MANGOSBOT_TWO
    // Deny mainhand stone use if bot is a Shaman over 30 or grouped with one over 32 (TBC/Vanilla only)
    if (bot->getClass() == CLASS_SHAMAN && bot->GetLevel() > 30)
        allowMainhand = false;

    if (bot->GetGroup())
    {
        Group* group = bot->GetGroup();
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsInWorld() || !group->SameSubGroup(bot, member))
                continue;

            if (member->getClass() == CLASS_SHAMAN && member->GetLevel() > 32)
            {
                allowMainhand = false;
                break;
            }
        }
    }
#endif

    // Check Offhand always
    Item* secondaryWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
    if (secondaryWeapon && secondaryWeapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) == 0)
    {
        ItemPrototype const* stone = SelectWeaponConsumable(ai, secondaryWeapon, false);

        if (stone)
            return true;
    }

    // Check mainhand only if allowed
    if (allowMainhand)
    {
        Item* mainWeapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
        if (mainWeapon && mainWeapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) == 0)
        {
            ItemPrototype const* stone = SelectWeaponConsumable(ai, mainWeapon, false);

            if (stone)
                return true;
        }
    }

    return false;
}

bool ImbueWithOilAction::Execute(Event& event)
{
    Player* requester = event.getOwner();
    if (bot->IsInCombat() || bot->GetLevel() > 70)
        return false;

    // remove stealth
    if (bot->HasAura(SPELL_AURA_MOD_STEALTH))
        bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_STEALTH);

    // hp check
    if (bot->getStandState() != UNIT_STAND_STATE_STAND)
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    // Search and apply oil to weapons
    Item* weapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    if (weapon && weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) == 0)
    {
        ItemPrototype const* oil = SelectWeaponConsumable(ai, weapon, true);
        if (oil)
        {
            return UseItem(requester, oil->ItemId, weapon);
        }
    }

    return false;
}

bool ImbueWithOilAction::isUseful()
{
    if (bot->GetLevel() > 70)
        return false;
    
    Item* weapon = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
    if (weapon && weapon->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT) == 0)
    {
        if (SelectWeaponConsumable(ai, weapon, true))
        {
            return true;
        }
    }

    return false;
}

bool TryEmergencyAction::Execute(Event& event)
{
    // Do not use consumable if bot can heal self
    if (ai->IsHeal(bot) && ai->GetManaPercent() > 20)
        return false;

    // If bot does not have aggro: use bandage instead of potion/stone/crystal
    if (!(AI_VALUE(uint8, "my attacker count") >= 1) && !bot->HasAura(11196)
        && !(bot->GetMapId()==548 && bot->GetHealthPercent()>35.f
            && encountercombat::PreferLightningBolt(bot, AI_VALUE(Unit*, "current target")))) // Recently bandaged
    {
        Item* bandage = ai->FindBandage();
        if (bandage)
        {
            ai->ImbueItem(bandage, bot);
            SetDuration(sPlayerbotAIConfig.globalCoolDown);
            return true;
        }
        UseBandageAction fallback(ai);
        if (ai->HasCheat(BotCheatMask::item) && fallback.isUseful() && fallback.isPossible()
            && partysupply::UseSupplyItemAction(ai).Use(fallback.GetItemId()))
        {
            SetDuration(sPlayerbotAIConfig.globalCoolDown);
            return true;
        }
    }

    // Else loop over the list of health consumable to pick one
    Item* healthItem = nullptr;
    for (uint8 i = 0; i < countof(uPriorizedHealingItemIds); ++i)
    {
        healthItem = ai->FindConsumable(uPriorizedHealingItemIds[i]);
        if (healthItem)
        {
            ai->ImbueItem(healthItem);
            return true;
        }
    }

    return ai->HasCheat(BotCheatMask::item) && partysupply::TryEmergencyConsumable(ai);
}
