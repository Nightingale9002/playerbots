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

    // At most four native companions. Each slot is one independently maintainable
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
    bool FrozenMeleeClearance(Player* bot, Unit* enemy, bool continuing);

    inline bool RescueBlizzard(Player* bot, SpellEntry const* spell)
    {
        return spell && (spell->Id == 10 || spell->Id == 42208) && bot && bot->GetMapId() == MapId
            && bot->getClass() == CLASS_MAGE && !bot->isRealPlayer() && bot->IsInCombat() && Current(bot).active;
    }

    bool Reserved(Player* bot,Unit* target);
    bool ReleasedFocus(Player* bot,Unit* target);
    bool AllowsDamage(Player* bot,Unit* target);
    bool AssignedControl(Player* bot,Unit* caster,SpellEntry const* spell,Unit* target);
    std::array<int, 4> MatchControls(std::array<std::vector<ControlEdge>, 4> const& edges,
        unsigned slots);

} // ai::delrissa

namespace ai::delrissa { bool UpdateFocus(PlayerbotAI* ai); }
