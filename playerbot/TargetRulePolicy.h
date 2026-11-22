#pragma once
#include <string_view>

namespace ai { namespace targetpolicy {
    enum class IgnoreMode : unsigned { None = 0, Tank = 1, Dps = 2, All = 3, Threat = 4 };

    inline bool ValidPriority(int value) { return value >= 0 && value <= 5; }
    constexpr bool ValidIgnore(unsigned value) { return value <= 7; }

    // The low two bits use the historical database encoding. Bit 4 is common to both.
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
        if (arg.size() == 1 && arg[0] >= '0' && arg[0] <= '7') return arg[0] - '0';
        if (arg == "t") return int(IgnoreMode::Tank);
        if (arg == "dps") return int(IgnoreMode::Dps);
        if (arg == "all") return int(IgnoreMode::All);
        if (arg == "threat") return int(IgnoreMode::Threat);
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

    constexpr bool Allows(IgnoreMode ignore, bool tank)
    {
        return (unsigned(ignore) & unsigned(tank ? IgnoreMode::Tank : IgnoreMode::Dps)) == 0;
    }
} }
