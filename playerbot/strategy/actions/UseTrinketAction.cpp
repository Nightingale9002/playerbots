
#include "playerbot/playerbot.h"
#include "UseTrinketAction.h"
#include "Entities/Item.h"
#include "Entities/ItemPrototype.h"
#include "Entities/Player.h"
#include "playerbot/BossBurstControl.h"

using namespace ai;

bool UseTrinketAction::Execute(Event& event)
{
	Player* requester = event.getOwner();
	std::list<Item*> trinkets = AI_VALUE(std::list<Item*>, "trinkets on use");
	for (Item* item : trinkets)
	{
		const ItemPrototype* proto = item->GetProto();
		if (proto->InventoryType == INVTYPE_TRINKET && item->IsEquipped())
		{
			if (bot->CanUseItem(item) == EQUIP_ERR_OK && !item->IsInTrade())
			{
				bool offensive = false;
				for (auto const& effect : proto->Spells)
					if (effect.SpellTrigger == ITEM_SPELLTRIGGER_ON_USE && effect.SpellId > 0)
					{
						SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(effect.SpellId);
						if (bossburst::OffensiveSpell(spell, true)
							&& bossburst::AllowCast(bot, spell, item, bot->GetVictim())) offensive = true;
					}
				if ((requester || offensive) && UseItem(requester, item->GetEntry())) return true;
			}
		}
	}

    return false;
}

bool UseTrinketAction::isPossible()
{
	return !AI_VALUE(std::list<Item*>, "trinkets on use").empty();
}
