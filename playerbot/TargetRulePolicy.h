#pragma once
#include <string_view>

namespace ai { namespace targetpolicy {
    enum class IgnoreMode : unsigned { None = 0, Tank = 1, Dps = 2, All = 3, Threat = 4, Engage = 8, Flee = 16, Interrupt = 32, Decur = 64, Aoe = 128, Control = 256, Add = 512, Burst = 1024 };

    inline bool ValidPriority(int value) { return value >= 0 && value <= 5; }
    constexpr bool ValidIgnore(unsigned value) { return value < (unsigned(IgnoreMode::Burst) << 1); }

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
        if (!arg.empty() && arg.size() <= 4 && arg[0] >= '0' && arg[0] <= '9'
            && (arg.size() == 1 || arg[0] != '0'))
        {
            unsigned value = 0;
            for (char digit : arg)
            {
                if (digit < '0' || digit > '9') return -1;
                value = value * 10 + unsigned(digit - '0');
            }
            if (ValidIgnore(unsigned(value))) return value;
        }
        if (arg == "tank") return int(IgnoreMode::Tank);
        if (arg == "dps") return int(IgnoreMode::Dps);
        if (arg == "all") return int(IgnoreMode::All);
        if (arg == "threat") return int(IgnoreMode::Threat);
        if (arg == "engage") return int(IgnoreMode::Engage);
        if (arg == "flee") return int(IgnoreMode::Flee);
        if (arg == "interrupt") return int(IgnoreMode::Interrupt);
        if (arg == "decur") return int(IgnoreMode::Decur);
        if (arg == "aoe") return int(IgnoreMode::Aoe);
        if (arg == "cc") return int(IgnoreMode::Control);
        if (arg == "burst") return int(IgnoreMode::Burst);
        if (arg == "add") return int(IgnoreMode::Add);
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

    constexpr bool IgnoresEngage(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Engage)) != 0;
    }

    constexpr bool IgnoresFlee(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Flee)) != 0;
    }

    constexpr bool IgnoresInterrupt(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Interrupt)) != 0;
    }

    constexpr bool IgnoresDecur(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Decur)) != 0;
    }

    constexpr bool IgnoresAoe(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Aoe)) != 0;
    }

    constexpr bool IgnoresControl(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Control)) != 0;
    }

    constexpr bool IgnoresAdd(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Add)) != 0;
    }

    constexpr bool IgnoresBurst(IgnoreMode mode)
    {
        return (unsigned(mode) & unsigned(IgnoreMode::Burst)) != 0;
    }

    constexpr bool Allows(IgnoreMode ignore, bool tank)
    {
        return (unsigned(ignore) & unsigned(tank ? IgnoreMode::Tank : IgnoreMode::Dps)) == 0;
    }
} }
