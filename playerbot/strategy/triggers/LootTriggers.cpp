
#include "playerbot/playerbot.h"
#include "LootTriggers.h"
#include "playerbot/LootObjectStack.h"

#include "playerbot/ServerFacade.h"
#include <mutex>
#include <set>
using namespace ai;

namespace
{
    // Instance loot gate. Inside a dungeon/raid map the seated encounter layer owns
    // the members' movement, so the autonomous loot intent is suppressed there.
    // World behaviour - quest bots, gathering, corpse looting outside instances - is
    // unchanged. One log line per instance, never per tick and never per bot.
    bool LootAllowedHere(Player* bot)
    {
        if (!bot || !bot->GetMap())
            return false;
        if (!sPlayerbotAIConfig.disableInstanceLoot)
            return true;
        if (!bot->GetMap()->IsDungeon())
            return true;
        static std::mutex mutex;
        static std::set<uint32> logged;
        std::lock_guard<std::mutex> lock(mutex);
        if (logged.size() > 4096)
            logged.clear();
        if (logged.insert(bot->GetInstanceId()).second)
            sLog.outError("[LOOT-DISABLED] inst=%u reason=instance", bot->GetInstanceId());
        return false;
    }
}

bool LootAvailableTrigger::IsActive()
{
    if (!LootAllowedHere(bot))
        return false;

    return AI_VALUE(bool, "has available loot") &&
            (
                    sServerFacade.IsDistanceLessOrEqualThan(AI_VALUE2(float, "distance", "loot target"), INTERACTION_DISTANCE) ||
                    AI_VALUE(std::list<ObjectGuid>, "all targets").empty()
            ) &&
            !AI_VALUE2(bool, "combat", "self target") &&
            !AI_VALUE2(bool, "mounted", "self target");
}

bool FarFromCurrentLootTrigger::IsActive()
{
    if (!LootAllowedHere(bot))
        return false;

    LootObject loot = AI_VALUE(LootObject, "loot target");

    if (!loot.IsLootPossible(bot))
        return false;

    // Only gathering targets request movement; corpses are looted in place.
    if (loot.guid.IsCreature())
        return false;

    return AI_VALUE2(float, "distance", "loot target") > INTERACTION_DISTANCE;
}

bool CanLootTrigger::IsActive()
{
    if (!LootAllowedHere(bot))
        return false;

    return AI_VALUE(bool, "can loot");
}
