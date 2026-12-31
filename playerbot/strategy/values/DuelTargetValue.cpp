
#include "playerbot/playerbot.h"
#include "DuelTargetValue.h"

using namespace ai;

ObjectGuid DuelTargetValue::Calculate()
{
    if (bot->duel)
    {
        Player* player = bot->duel->opponent;
        if (player) return player->GetObjectGuid();
    }
    
    return ObjectGuid();
}

Player* DuelTargetValue::FindEngageableOpponent(Player* bot, float range)
{
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported() || !bot->IsAlive()
        || bot->GetVictim() || !bot->duel || !bot->duel->startTime || bot->duel->outOfBound)
        return nullptr;

    Player* opponent = bot->duel->opponent;
    if (!opponent || !opponent->IsInDuelWith(bot) || opponent->duel->outOfBound
        || !opponent->IsInWorld() || opponent->IsBeingTeleported()
        || !bot->IsWithinDistInMap(opponent, range) || !opponent->IsAlive() || !bot->CanAttack(opponent)
        || !opponent->IsVisibleForOrDetect(bot, bot, true) || !bot->IsWithinLOSInMap(opponent))
        return nullptr;

    return opponent;
}
