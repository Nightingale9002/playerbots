#pragma once

namespace ai { namespace targetpolicy {
    enum class IgnoreMode { None, Tank, All };

    inline bool ValidPriority(int value) { return value >= 0 && value <= 5; }
    inline bool ValidIgnore(unsigned value) { return value <= unsigned(IgnoreMode::All); }

    inline bool Allows(IgnoreMode ignore, bool tank, bool active = true)
    {
        return ignore != IgnoreMode::All && !(ignore == IgnoreMode::Tank && tank && active);
    }
} }
