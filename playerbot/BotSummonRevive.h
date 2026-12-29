#pragma once

class Player;

namespace ai
{
    namespace summonrevive
    {
        bool UnsafeBossLanding(Player* bot);

        // A ghost normally has no combat flag. Check both whole parties so
        // summoning a dead member cannot become repeatable combat resurrection.
        template<class PlayerT>
        bool PartyInCombat(PlayerT* player)
        {
            if (!player || player->IsInCombat()) return true;
            if (auto* group = player->GetGroup())
                for (auto* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (auto* member = ref->getSource())
                        if (member->IsInCombat()) return true;
            return false;
        }

        // Deliberately no same-map/instance requirement: a ghost outside a
        // dungeon may be summoned in. Core TeleportTo still owns entry checks.
        // Reuse at request, acceptance and delayed completion, never for a
        // normal spell resurrection (which may legitimately be a battle rez).
        template<class PlayerT>
        bool CanRevive(PlayerT* summoner, PlayerT* target)
        {
            return summoner && target && summoner != target
                && summoner->IsAlive() && !target->IsAlive()
                && summoner->IsInWorld() && target->IsInWorld()
                && !summoner->IsBeingTeleported()
                && !PartyInCombat(summoner) && !PartyInCombat(target);
        }
    }
}
