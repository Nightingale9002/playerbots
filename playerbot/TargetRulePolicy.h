#pragma once
#include <string_view>

namespace ai { namespace targetpolicy {
    enum class IgnoreMode : unsigned { None = 0, Tank = 1, Dps = 2, All = 3, Threat = 4, Combat = 8, Flee = 16 };

    inline bool ValidPriority(int value) { return value >= 0 && value <= 5; }
    constexpr bool ValidIgnore(unsigned value) { return value <= 31; }

    // The low two bits use the historical database encoding. Higher bits are shared.
    constexpr IgnoreMode FromStorage(unsigned value)
    {
        return IgnoreMode(value ^ ((value & 2) ? 1 : 0));
    }

    constexpr unsigned ToStorage(IgnoreMode mode)
    {
        return unsigned(FromStorage(unsigned(mode)));
    }

    constexpr int ParseIgnore(std::string_view arg)
    {
        if (arg.size() == 1 && arg[0] >= '0' && arg[0] <= '9') return arg[0] - '0';
        if (arg.size() == 2 && arg[0] >= '1' && arg[0] <= '3' && arg[1] >= '0' && arg[1] <= '9')
        {
            int const value = (arg[0] - '0') * 10 + arg[1] - '0';
            if (ValidIgnore(unsigned(value))) return value;
        }
        if (arg == "t") return int(IgnoreMode::Tank);
        if (arg == "dps") return int(IgnoreMode::Dps);
        if (arg == "all") return int(IgnoreMode::All);
        if (arg == "threat") return int(IgnoreMode::Threat);
        if (arg == "combat") return int(IgnoreMode::Combat);
        if (arg == "flee") return int(IgnoreMode::Flee);
        return -1;
    }

    constexpr bool IgnoresAll(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::All)) == unsigned(IgnoreMode::All);
    }

    constexpr bool IgnoresThreat(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Threat)) != 0;
    }

    constexpr bool IgnoresCombat(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Combat)) != 0;
    }

    constexpr bool IgnoresFlee(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Flee)) != 0;
    }

    constexpr bool Allows(IgnoreMode ignore, bool tank)
    {
        return (unsigned(ignore) & unsigned(tank ? IgnoreMode::Tank : IgnoreMode::Dps)) == 0;
    }
} }
