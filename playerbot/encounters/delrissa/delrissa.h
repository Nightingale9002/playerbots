#include "playerbot/PartyControl.h"
#pragma once

#include "playerbot/playerbot.h"

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "Spells/Spell.h"
#include "Spells/SpellMgr.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <tuple>
#include <array>
#include <functional>
#include <vector>

namespace ai::delrissa {

    constexpr uint32 MapId = 585, Boss = 24560, FakeDeath = 29266;

    using Task = partycontrol::ControlTask;


    struct Plan
    {
        ObjectGuid boss, focus;
        std::vector<ObjectGuid> actors;
        std::vector<Task> controls;
        bool active=false, opening=false;
    };


    struct Slot { Player* owner; uint32 spell; char const* name; int quality; };

    constexpr uint32 Sliver = 24552, Garaxxas = 24555;
    constexpr unsigned MaxControls = 5; // four companions and Sliver
    // Each slot is one independently maintainable
    // spell (not one player); a mage cannot maintain two polymorph assignments.
    struct ControlEdge { unsigned slot; int quality; };

    int Rank(uint32 entry);
    bool Member(Player* member, Player* bot);
    Creature* Leader(Unit* actor);
    bool RandomThreat(Unit* actor);
    bool Attackable(Creature* actor);
    uint32 Known(Player* player, char const* name);
    bool ControlEffect(SpellEntry const* spell, uint32 index);
    bool Eligible(Slot const& slot, Creature* actor);
    Plan Build(Player* bot, Plan const& previous);
    Plan Current(Player* bot);
    bool TryFrostTrap(PlayerbotAI* ai, Plan const& plan);
    bool CanCoverControl(Player* bot, Unit* target);
    bool PursuitClearance(Player* bot, Unit* enemy, bool continuing);

    inline bool RescueBlizzard(Player* bot, SpellEntry const* spell)
    {
        return spell && (spell->Id == 10 || spell->Id == 42208) && bot && bot->GetMapId() == MapId
            && bot->getClass() == CLASS_MAGE && !bot->isRealPlayer() && bot->IsInCombat() && Current(bot).active;
    }

    bool Reserved(Player* bot,Unit* target);
    bool ReleasedFocus(Player* bot,Unit* target);
    bool AllowsDamage(Player* bot,Unit* target);
    bool AssignedControl(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target);
    // Malacrass uses four slots; Delrissa also tracks the hunter pet.
    template<std::size_t N>
    std::array<int, N> MatchControls(std::array<std::vector<ControlEdge>, N> const& edges, unsigned slots) {
        std::array<int, N> best{}, current{};
        current.fill(-1);
        std::vector<bool> used(slots, false);
        int bestCount = -1, bestQuality = -1;
        std::function<void(unsigned,int,int)> visit = [&](unsigned target, int count, int quality)
        {
            if (target == edges.size())
            {
                if (count > bestCount || (count == bestCount && quality > bestQuality))
                { best = current; bestCount = count; bestQuality = quality; }
                return;
            }
            for (auto const& edge : edges[target])
                if (edge.slot < slots && !used[edge.slot])
                {
                    used[edge.slot] = true; current[target] = int(edge.slot);
                    visit(target + 1, count + 1, quality + edge.quality);
                    used[edge.slot] = false;
                }
            current[target] = -1;
            visit(target + 1, count, quality);
        };
        visit(0, 0, 0);
        return best;
    }

} // ai::delrissa

namespace ai::delrissa { bool UpdateFocus(PlayerbotAI* ai); }
