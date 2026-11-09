
#include "playerbot/playerbot.h"
#include "ShamanTriggers.h"
#include "ShamanActions.h"
#include "ShamanShieldPolicy.h"

using namespace ai;

std::list<std::string> ShamanWeaponTrigger::spells;

bool WaterShieldTrigger::IsActive()
{
    if (dpsfsm::OwnsMaintenance(ai))
        return false;
    char const* selected = PreferredShamanShield(ai);
    if (!selected)
        return false;
    spell = selected;
    return BuffTrigger::IsActive();
}

bool LightningShieldTrigger::IsActive()
{
    if (dpsfsm::OwnsMaintenance(ai))
        return false;
    char const* selected = PreferredShamanShield(ai);
    if (!selected)
        return false;
    spell = selected;
    return BuffTrigger::IsActive();
}

bool ShamanWeaponTrigger::IsActive()
{
    if (spells.empty())
    {
        spells.push_back("frostbrand weapon");
        spells.push_back("rockbiter weapon");
        spells.push_back("flametongue weapon");
        spells.push_back("earthliving weapon");
        spells.push_back("windfury weapon");
    }

    for (std::list<std::string>::iterator i = spells.begin(); i != spells.end(); ++i)
    {
        uint32 spellId = AI_VALUE2(uint32, "spell id", spell);
        if (!spellId)
            continue;

        if (AI_VALUE2(Item*, "item for spell", spellId))
            return true;
    }

    return false;
}

bool ShockTrigger::IsActive()
{
    return SpellTrigger::IsActive() && !ai->HasAnyAuraOf(GetTarget(), "frost shock", "earth shock", "flame shock", NULL) && !HasMaxDebuffs();
}

bool FlameShockTrigger::IsActive()
{
    return SpellTrigger::IsActive() && !ai->HasAnyAuraOf(GetTarget(), "flame shock", NULL) && !HasMaxDebuffs();
}
