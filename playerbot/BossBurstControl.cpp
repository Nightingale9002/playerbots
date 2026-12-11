#include "playerbot/BossBurstControl.h"
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/encounters/prince/prince.h"
#include "playerbot/encounters/vexallus/vexallus.h"

namespace ai::bossburst
{
    bool Held(Player* bot, char const* action)
    {
        if (!OffensiveCooldown(action) || ForEncounter(bot) != Decision::Hold) return false;
        curator::NoteBurstHeld(bot, action);
        return true;
    }

    Decision ForEncounter(Player* bot)
    {
        if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()) return Decision::Inherit;
        using Provider = Decision (*)(Player*);
        static Provider const providers[] = {
            vexallus::BurstDecision, kaelthas::BurstDecision, prince::BurstDecision, curator::BurstDecision
        };
        for (auto provider : providers)
        {
            Decision const decision = provider(bot);
            if (decision != Decision::Inherit) return decision;
        }
        return Decision::Inherit;
    }

    bool Tick(PlayerbotAI* ai, Stage stage, Actions const& actions)
    {
        if (!ai || !ai->GetBot()) return false;
        if (stage == Stage::Shield) return maulgarmovement::TryShieldBurst(ai, actions);
        if (stage == Stage::GroupHaste) return prince::TryBurst(ai, actions, true);
        using Provider = bool (*)(PlayerbotAI*, Actions const&);
        static Provider const providers[] = {kaelthas::TryBurst, vexallus::TryBurst, curator::TryBurst};
        for (auto provider : providers) if (provider(ai, actions)) return true;
        return prince::TryBurst(ai, actions, false);
    }
}
