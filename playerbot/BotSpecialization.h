#pragma once

#include "Common.h"
#include <string>

class Player;

namespace playerbot
{
    enum BotRole { Damage, Tank, Healer };

    struct BotSpecialization
    {
        uint8 classId;
        uint8 talentTab;
        char const* name;
        char const* key;
        char const* gearName;
        BotRole role;
        char const* premade;
        char const* strategy;
    };

    BotSpecialization const* FindBotSpecialization(std::string const& text);
    std::string BotSpecializationHelp();
    bool ApplyBotSpecialization(Player* bot, BotSpecialization const& spec, std::string& error);
    bool ApplyBotSpecializationTalents(Player* bot, BotSpecialization const& spec, std::string const& link, std::string& error);
    // Called after default/DB strategy restoration. Does nothing for unprofiled bots.
    void EnforceBotSpecializationStrategies(Player* bot);
    // Shared fixed equipment policy. Only server-owned random-account bots are eligible.
    bool UsesFixedBotGear(Player* bot);
    uint8 FixedBotGearPhase(Player* bot);
    BotSpecialization const* GearSpecialization(Player* bot);
    // Read-only inference from the player's class, talents and current role; no gear/profile writes.
    BotSpecialization const* PlayerSpecialization(Player* player);
    bool UpdateFixedBotGear(Player* bot, std::string& error);
    class SpecializationTransaction;
}
