#pragma once
#include "Globals/SharedDefines.h"

namespace ai::weaponenchant
{
    enum class Kind { None, Stone, WizardOil, ManaOil, Rogue, Shaman };

    // Each talent tree owns its choice. Weapon subclasses only select a compatible stone.
    inline Kind ForSpec(unsigned playerClass, unsigned tab)
    {
        if (tab > 2) return Kind::None;
        switch (playerClass)
        {
            case CLASS_WARRIOR: { constexpr Kind specs[] = {Kind::Stone, Kind::Stone, Kind::Stone}; return specs[tab]; }
            case CLASS_PALADIN: { constexpr Kind specs[] = {Kind::ManaOil, Kind::WizardOil, Kind::Stone}; return specs[tab]; }
            case CLASS_HUNTER: { constexpr Kind specs[] = {Kind::Stone, Kind::Stone, Kind::Stone}; return specs[tab]; }
            case CLASS_ROGUE: { constexpr Kind specs[] = {Kind::Rogue, Kind::Rogue, Kind::Rogue}; return specs[tab]; }
            case CLASS_PRIEST: { constexpr Kind specs[] = {Kind::ManaOil, Kind::ManaOil, Kind::WizardOil}; return specs[tab]; }
            case CLASS_SHAMAN: { constexpr Kind specs[] = {Kind::WizardOil, Kind::Shaman, Kind::ManaOil}; return specs[tab]; }
            case CLASS_MAGE: { constexpr Kind specs[] = {Kind::WizardOil, Kind::WizardOil, Kind::WizardOil}; return specs[tab]; }
            case CLASS_WARLOCK: { constexpr Kind specs[] = {Kind::WizardOil, Kind::WizardOil, Kind::WizardOil}; return specs[tab]; }
            case CLASS_DRUID: { constexpr Kind specs[] = {Kind::WizardOil, Kind::Stone, Kind::ManaOil}; return specs[tab]; }
            default: return Kind::None;
        }
    }
}
