#pragma once
#include "Spells/SpellMgr.h"
#include "playerbot/BotMovement.h"
#include "playerbot/strategy/actions/AttackAction.h"

namespace ai::misdirection
{
    // Check the real redirect recipient at admission and again on resolution.
    // Only these two single-target shots are used for a moving pickup.
    inline bool RedirectedShot(Player* bot, Unit* target, SpellEntry const* spell)
    {
        if (!spell || !target || !target->IsInCombat() || !AttackAction::RedirectingThreatToTank(bot)
            || target->IsIgnoringMisdirection()) return false;
        uint32 const first=sSpellMgr.GetFirstSpellInChain(spell->Id);
        return first==3044 || first==20736;
    }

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
