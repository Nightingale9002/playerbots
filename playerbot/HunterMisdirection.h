#pragma once
#include "playerbot/BotMovement.h"
#include "playerbot/strategy/actions/AttackAction.h"

namespace ai::misdirection
{
    // The caller owns the receiver and target assignment. Never spend a
    // threat shot after a charge expired or the receiver changed.
    inline bool Shoot(PlayerbotAI* ai, Player* tank, Unit* target)
    {
        Player* bot=ai->GetBot();
        if (!tank || !target || !target->IsAlive() || !target->IsInCombat()
            || !AttackAction::RedirectingThreatToTank(bot)
            || bot->getHostileRefManager().GetThreatRedirectionTarget()!=tank
            || target->IsIgnoringMisdirection() || !bot->CanAttack(target)
            || bot->HasGCD(nullptr) || bot->IsNonMeleeSpellCasted(false) || ai->SkillIssuedThisTick())
            return false;
        if (!bot->HasInArc(target)) botmove::Face(bot,target);
        return ai->CastSpell("arcane shot",target,nullptr,false)
            || ai->CastSpell("distracting shot",target,nullptr,false);
    }
}
