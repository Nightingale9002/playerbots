#pragma once

#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/PartyControl.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include <algorithm>
#include <cmath>
#include <list>

namespace ai { struct HazardPosition; }
namespace partypos { struct Slot; }

namespace ai::malacrass {

    constexpr uint32 MapId = 568, Boss = 24239, Bolts = 43383, Siphon = 43501;


    constexpr uint32 Snake = 24338, SnakeTrap = 186670;

struct Plan
    {
        bool active = false, bolts = false;
        ObjectGuid boss, focus, bossTank, releasedBanish, coverTank;
        std::vector<ObjectGuid> actors, uncontrolled;
        std::vector<delrissa::Task> controls;
        delrissa::Task pendingSheep{};
        uint32 nextBolts = 0, boltsEnd = 0, lastBoltsEnd = 0;
    };



    // MALACRASS_WINDOW_POLICY_BEGIN
    int WindowCost(int expiry, int next, int castMs);
    int BanishCost(int landing, int next, int castMs, int depth, bool shortKnown, bool longKnown);
    uint32 BanishRank(int next, int castMs, bool shortKnown, bool longKnown);
// MALACRASS_WINDOW_POLICY_END
    int GroupOf(uint32 entry);
    bool IsActor(Unit* unit);
    Creature* ActiveBoss(Player* bot);
    bool HallActive(Player* bot);
    constexpr float HallLeft = 107.0f, HallRight = 127.0f;
    constexpr float HallFront = 925.0f, HallEntrance = 970.0f;

    inline bool InHall(float x, float y)
    {
        return x >= HallLeft && x <= HallRight && y >= HallFront && y <= HallEntrance;
    }

    bool HallSlot(Player* bot, Creature* boss, partypos::Slot& out);

    // A convex hall keeps every segment inside once the pull has entered.
    // Allow an approach from the doorway or a return after forced movement.
    template<class Points>
    bool HallPathAllowed(Player* bot, Points const& path)
    {
        if (!HallActive(bot)) return true;
        if (path.empty() || !InHall(path.back().x, path.back().y)) return false;
        float x = bot->GetPositionX(), y = bot->GetPositionY();
        for (auto const& point : path)
        {
            // Before entry neither axis may stray farther towards the pillars.
            if (point.x < std::min(x, HallLeft) || point.x > std::max(x, HallRight)
                || point.y < std::min(y, HallFront) || point.y > std::max(y, HallEntrance))
                return false;
            x = point.x;
            y = point.y;
        }
        return true;
    }

    int AuraRemaining(Unit* target, uint32 spell, int* maximum = nullptr);
    bool ControlEligible(delrissa::Slot const& slot, Creature* target);
    bool IsSmallAdd(Creature* creature, Creature* boss);
    Plan Current(Player* bot);
    bool Reserved(Player* bot, Unit* target);
    bool SingleTargetOpening(Player* bot, Unit* target);
    bool HoldConsecration(Player* bot);
    bool SeparatedControl(Player* bot, Unit* target);
    bool TrapSnake(Unit* target);
    bool CanAssist(Player* bot, Unit* target);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
    Unit* HelperFocus(Player* bot);
    bool AllowsDamage(Player* bot, Unit* target);
    bool BuffsReady(Player* bot);
    bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    uint32 RenewBefore(Player* bot, delrissa::Task const& task, uint32 castMs);
    bool PreparationReady(Player* bot);
    bool OpeningControlOwner(Player* bot, Unit* target);
    void NativeSpellLaunched(Unit* caster, SpellEntry const* spell, Unit* target);
    void AppendHazards(Player* bot, std::list<HazardPosition>& hazards);

} // ai::malacrass

namespace ai::malacrass { bool UpdateFocus(PlayerbotAI* ai); }
