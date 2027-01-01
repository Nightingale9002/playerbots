#pragma once

#include "Config/Config.h"
#include <cstdlib>

namespace pvp_lab_native
{
    // A fixed arena and loadout do not use the roaming bots' world caches.
    inline bool LeanLab(bool simMode)
    {
        return simMode && std::getenv("NMPVP_LAB_MAILBOX") && std::getenv("NMPVP_LAB_LEAN")
            && sConfig.GetIntDefault("WorldServerPort", 0) == 18086
            && sConfig.GetStringDefault("BindIP", "") == "127.0.0.1";
    }
}
