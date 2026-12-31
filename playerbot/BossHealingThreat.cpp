#include "playerbot/playerbot.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/BossHealingThreat.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"

namespace ai::bosshealing
{
    bool Allows(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask)
    {
        if (!target || !spell || !target->IsInWorld() || !target->IsInCombat()
            || target->GetHealth() >= target->GetMaxHealth()
            || (target->IsPlayer() && target->GetHealthPercent() <= 35.0f)
            || bosshealpriority::NeedsHealing(target)
            || encountergroup::FullHealthPatient(bot) == target
            || !bot->GetGroup() || PlayerbotAI::IsTank(bot)
            || spell->HasAttribute(SPELL_ATTR_EX2_NO_INITIAL_THREAT)
            || spell->HasAttribute(SPELL_ATTR_EX_NO_THREAT)
            || spell->HasAttribute(SPELL_ATTR_EX4_NO_HELPFUL_THREAT))
            return true;

        auto* first = target->getHostileRefManager().getFirst();
        if (!first) return true;
        // Match HostileRefManager::threatAssist: healing threat is shared by
        // every eligible hostile reference, including non-boss enemies.
        uint32 recipients = 0;
        for (HostileReference* ref = first; ref; ref = ref->next())
        {
            Unit* enemy = ref->getSource()->getOwner();
            if (!enemy->IsCrowdControlled() && enemy != caster && enemy->CanAttack(caster))
                ++recipients;
        }
        if (!recipients) return true;
        float const projected = HealingThreat(caster, target, spell, mask) / recipients;
        if (projected <= 0.0f) return true;

        for (HostileReference* ref = first; ref; ref = ref->next())
        {
            auto* boss = dynamic_cast<Creature*>(ref->getSource()->getOwner());
            if (!boss || !boss->IsAlive() || !boss->IsInCombat() || !boss->IsInMap(target)
                || boss->IsCrowdControlled() || boss == caster || !boss->CanAttack(caster) || !IsBoss(boss)
                || PossibleAttackTargetsValue::IgnoresThreat(boss) || leotheras::Whirling(boss) || delrissa::RandomThreat(boss))
                continue;

            // Skip the shield and post-reset boss prediction. Native healing
            // threat is still distributed, and other enemies keep their gates.
            if (the_eye_kaelthas::SkipHealPrediction(boss) || vashj::SkipHealPrediction(bot, boss)) continue;

            float tankThreat = 0.0f;
            bool hasTank = false;
            for (GroupReference* member = bot->GetGroup()->GetFirstMember(); member; member = member->next())
            {
                Player* tank = member->getSource();
                // Encounter holders include mage/warlock tanks and shared duties
                // whose ordinary class role is damage, not tank.
                if (!tank || !tank->IsInWorld() || !tank->IsAlive() || !tank->IsInMap(boss)
                    || (!PlayerbotAI::IsTank(tank) && !encountergroup::IsOwner(tank, boss)))
                    continue;
                hasTank = true;
                tankThreat = std::max(tankThreat, boss->getThreatManager().getThreat(tank));
            }
            float const current = boss->getThreatManager().getThreat(caster);
            // [2026-12-11 站长口径] 治疗的基础仇恨要求就是 100%：不再给免嘲讽 Boss
            //   额外压到 70%，统一用坦克仇恨作为上限
            float const limit = tankThreat;
            float const chain = AdditionalChainThreat(caster, target, boss, spell);
            if (hasTank && current + projected + chain > limit)
            {
                if (std::getenv("BOT_KARA_AUDIT"))
                    sLog.outString("[HEAL-THREAT] tick=%u instance=%u bot=%u spell=%u target=%u boss=%u current=%.1f first=%.1f jumps=%.1f limit=%.1f",
                        WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), spell->Id,
                        target->GetGUIDLow(), boss->GetEntry(), current, projected, chain, limit);
                if (chain > 0.0f && current + projected <= limit && std::getenv("PB_TACTIC_TRACE"))
                    sLog.outString("[CHAIN-HEAL-THREAT] bot=%s boss=%u current=%.1f first=%.1f jumps=%.1f tank=%.1f",
                        bot->GetName(), boss->GetEntry(), current, projected, chain, limit);
                if (bot->GetMapId() == 565 && std::getenv("BOT_KARA_AUDIT"))
                {
                    Player* assigned = encountergroup::Owner(bot, boss);
                    sLog.outString("[MAULGAR-HEAL-GATE] tick=%u bot=%u patient=%u spell=%u gate=healing-threat boss=%u current=%.2f projected=%.2f recipients=%u tank_threat=%.2f assigned=%u assigned_threat=%.2f hp=%.2f",
                        WorldTimer::getMSTime(), bot->GetGUIDLow(), target->GetGUIDLow(), spell->Id,
                        boss->GetEntry(), current, projected, recipients, tankThreat,
                        assigned ? assigned->GetGUIDLow() : 0,
                        assigned ? boss->getThreatManager().getThreat(assigned) : 0.0f, target->GetHealthPercent());
                }
                return false;
            }
        }
        return true;
    }
}
