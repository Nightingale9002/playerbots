
#include "playerbot/playerbot.h"
#include "ShamanActions.h"

#include "ShamanShieldPolicy.h"

using namespace ai;

bool CastShamanShieldAction::isUseful()
{
    if (dpsfsm::OwnsMaintenance(ai))
        return false;
    char const* selected = PreferredShamanShield(ai);
    if (!selected)
        return false;
    SetSpellName(selected);
    return CastBuffSpellAction::isUseful();
}

bool CastShamanShieldAction::Execute(Event& event)
{
    if (dpsfsm::OwnsMaintenance(ai))
        return false;
    char const* selected = PreferredShamanShield(ai);
    if (!selected || ai->HasAura(selected, bot))
        return false;
    SetSpellName(selected);
    return CastBuffSpellAction::Execute(event);
}