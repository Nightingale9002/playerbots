#pragma once
#include <string_view>

namespace ai { namespace targetpolicy {
    enum class IgnoreMode { None, Tank, Dps, All };

    inline bool ValidPriority(int value) { return value >= 0 && value <= 5; }
    inline bool ValidIgnore(unsigned value) { return value <= unsigned(IgnoreMode::All); }

    // Keep existing persisted 2 (all); persist the new DPS-only mode as 3.
    constexpr IgnoreMode FromStorage(unsigned value)
    {
        return value == 2 ? IgnoreMode::All : value == 3 ? IgnoreMode::Dps : IgnoreMode(value);
    }

    constexpr unsigned ToStorage(IgnoreMode mode)
    {
        return mode == IgnoreMode::All ? 2 : mode == IgnoreMode::Dps ? 3 : unsigned(mode);
    }

    constexpr int ParseIgnore(std::string_view arg)
    {
        if (arg == "0") return 0;
        if (arg == "1" || arg == "t") return int(IgnoreMode::Tank);
        if (arg == "2" || arg == "dps") return int(IgnoreMode::Dps);
        if (arg == "3" || arg == "all") return int(IgnoreMode::All);
        return -1;
    }

    constexpr bool Allows(IgnoreMode ignore, bool tank)
    {
        return ignore != IgnoreMode::All && (tank ? ignore != IgnoreMode::Tank : ignore != IgnoreMode::Dps);
    }
} }
