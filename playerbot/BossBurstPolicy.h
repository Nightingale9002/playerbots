#pragma once
#include <string>
#include <functional>
#include <vector>

namespace ai { namespace bossburst {
    using Actions = std::function<std::vector<std::string> const&()>;
    enum class Decision { Inherit, Hold, Release };
    inline Decision Decide(bool encounter, bool alive, bool engaged, bool evocation)
    {
        if (!encounter || !alive || !engaged) return Decision::Inherit;
        return evocation ? Decision::Release : Decision::Hold;
    }

    // Resource/survival cooldowns (Shamanistic Rage, Shadowfiend, Innervate,
    // mana/health potions) deliberately remain outside this offensive category.
    inline bool OffensiveCooldown(std::string const& name)
    {
        static char const* const names[] = {
            "arcane power", "icy veins", "combustion", "presence of mind", "cold snap",
            "summon water elemental", "cold blood", "adrenaline rush", "blade flurry",
            "bestial wrath", "rapid fire", "recklessness", "death wish", "sweeping strikes",
            "avenging wrath", "elemental mastery", "fire elemental totem", "bloodlust", "heroism",
            "force of nature", "summon infernal", "inferno", "blood fury", "berserking",
            "readiness", "preparation"
        };
        for (char const* candidate : names) if (name == candidate) return true;
        return false;
    }
    inline bool Allows(Decision decision, bool offensive)
    { return decision != Decision::Hold || !offensive; }
} }
