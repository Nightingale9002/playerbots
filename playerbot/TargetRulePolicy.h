#pragma once

namespace ai { namespace targetpolicy {
    inline bool ValidPriority(int value) { return value >= -2 && value <= 5; }
    inline bool Allows(int priority, bool tank)
    { return priority != -2 && !(priority == -1 && tank); }
} }
