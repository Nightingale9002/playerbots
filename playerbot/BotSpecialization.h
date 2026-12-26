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
    // True when the bot has an explicit server-owned specialization profile
    // (specWeight). Such bots get their strategy set from the profile; per-bot
    // saved strategy tables and manual strategy edits must not override it.
    bool HasExplicitBotSpecialization(Player* bot);
    std::string BotSpecializationHelp();
    bool ApplyBotSpecialization(Player* bot, BotSpecialization const& spec, std::string& error);
    // Only for a leader's explicit recruitment or respecialization request.
    bool ApplyRequestedBotSpecialization(Player* bot, BotSpecialization const& spec, std::string& error);
    bool ApplyBotSpecializationTalents(Player* bot, BotSpecialization const& spec, std::string const& link, std::string& error);
    // Called after default/DB strategy restoration. Does nothing for unprofiled bots.
    void EnforceBotSpecializationStrategies(Player* bot);
    // [2026-12-06 站长口径] 登录/准备时的天赋体检：bot 的当前天赋必须等于它应走的 premade，
    //   不一致就按 premade 重刷（复用 TalentSpec / SameTalents / SetExactTalents，不另写点天赋逻辑）。
    //   返回 true = 这次真的重刷了；error 非空 = 想刷但失败（模板缺失/校验失败）。
    bool RepairPremadeTalents(Player* bot, std::string& error);
    // Shared fixed equipment policy. Only server-owned random-account bots are eligible.
    bool UsesFixedBotGear(Player* bot);
    uint8 FixedBotGearPhase(Player* bot);
    BotSpecialization const* GearSpecialization(Player* bot);
    // Read-only inference from the player's class, talents and current role; no gear/profile writes.
    BotSpecialization const* PlayerSpecialization(Player* player);
    bool IsFixedGearUpdateTemporarilyBlocked(Player const* bot);
    bool ResistanceGearReady(Player* bot);
    bool UpdateFixedBotGear(Player* bot, std::string& error);
    class SpecializationTransaction;
}
