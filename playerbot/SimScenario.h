#pragma once
#include "playerbot/playerbot.h"
#include <list>
#include <string>

// Local character preparation, dummy measurements and individual mechanic probes.
// Updated on the world thread; full-dungeon route simulation has been removed.
namespace simscenario
{
    std::list<std::string> HandleCommand(Player* master, const std::string& param, AccountTypes security);
    void Update();
    // Recruitment must not claim a bot held by an active measurement or probe.
    bool IsBotReserved(unsigned int guid);
}
