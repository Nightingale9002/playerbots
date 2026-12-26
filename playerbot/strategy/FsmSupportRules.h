#pragma once

#include "Strategy.h"
#include "Globals/SharedDefines.h"

namespace ai { namespace dpsfsm { namespace detail {

    struct SupportRule
    {
        unsigned playerClass;
        char const* trigger;
        char const* action;
        float relevance;
        bool resurrection = false;
    };

    // The trigger keys stay the same. The learned mage spell (475) was
    // called Remove Lesser Curse until Wrath, unlike the druid spell (2782).
#ifdef MANGOSBOT_TWO
    inline constexpr char MageDecurse[] = "remove curse";
    inline constexpr char MageDecurseParty[] = "remove curse on party";
#else
    inline constexpr char MageDecurse[] = "remove lesser curse";
    inline constexpr char MageDecurseParty[] = "remove lesser curse on party";
#endif

    // FSM capability parameters, independent of mounted Strategy registrations.
    // Triggers/Actions retain public target selection, readiness and native emission.
    // Healing roles keep defensive dispels after their emergency-healing decision.
    inline constexpr SupportRule SupportRules[] = {
        {CLASS_DRUID, "cure poison", "abolish poison", ACTION_DISPEL},
        {CLASS_DRUID, "party member cure poison", "abolish poison on party", ACTION_DISPEL},
        {CLASS_DRUID, "remove curse", "remove curse", ACTION_DISPEL},
        {CLASS_DRUID, "party member remove curse", "remove curse on party", ACTION_DISPEL},
        {CLASS_DRUID, "rebirth", "rebirth", ACTION_DISPEL - 1, true},
        {CLASS_MAGE, "remove curse", MageDecurse, ACTION_DISPEL},
        {CLASS_MAGE, "remove curse on party", MageDecurseParty, ACTION_DISPEL},
        {CLASS_PALADIN, "cleanse cure disease", "cleanse disease", ACTION_DISPEL},
        {CLASS_PALADIN, "cleanse party member cure disease", "cleanse disease on party", ACTION_DISPEL},
        {CLASS_PALADIN, "cleanse cure poison", "cleanse poison", ACTION_DISPEL},
        {CLASS_PALADIN, "cleanse party member cure poison", "cleanse poison on party", ACTION_DISPEL},
        {CLASS_PALADIN, "cleanse cure magic", "cleanse magic", ACTION_DISPEL},
        {CLASS_PALADIN, "cleanse party member cure magic", "cleanse magic on party", ACTION_DISPEL},
        {CLASS_PRIEST, "dispel magic", "dispel magic", ACTION_DISPEL},
        {CLASS_PRIEST, "dispel magic on party", "dispel magic on party", ACTION_DISPEL},
        {CLASS_PRIEST, "cure disease", "abolish disease", ACTION_DISPEL},
        {CLASS_PRIEST, "party member cure disease", "abolish disease on party", ACTION_DISPEL},
#ifdef MANGOSBOT_TWO
        {CLASS_SHAMAN, "cleanse spirit poison", "cleanse spirit", ACTION_DISPEL},
        {CLASS_SHAMAN, "cleanse spirit disease", "cleanse spirit", ACTION_DISPEL},
        {CLASS_SHAMAN, "cleanse spirit curse", "cleanse spirit", ACTION_DISPEL},
        {CLASS_SHAMAN, "party member cleanse spirit poison", "cleanse spirit poison on party", ACTION_DISPEL},
        {CLASS_SHAMAN, "party member cleanse spirit disease", "cleanse spirit disease on party", ACTION_DISPEL},
        {CLASS_SHAMAN, "party member cleanse spirit curse", "cleanse spirit curse on party", ACTION_DISPEL},
#else
        {CLASS_SHAMAN, "cure disease", "cure disease", ACTION_DISPEL},
        {CLASS_SHAMAN, "party member cure disease", "cure disease on party", ACTION_DISPEL},
        {CLASS_SHAMAN, "cure poison", "cure poison", ACTION_DISPEL},
        {CLASS_SHAMAN, "party member cure poison", "cure poison on party", ACTION_DISPEL},
#endif
    };
} } }
