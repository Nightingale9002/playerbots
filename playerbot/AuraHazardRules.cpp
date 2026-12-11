#include "playerbot/AuraHazardRules.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/CastAvoidance.h"
#include "Movement/MoveSpline.h"

namespace aurahazard
{
    bool TickSeparation(PlayerbotAI* ai, Player* bot)
    {
        auto& motion = *bot->GetMotionMaster();
        MotionMaster::MovementScope owner(motion, MovementOwner::AuraSeparation);
        Rule rule;
        if (!Active(bot, &rule))
        {
            motion.StopOwnedBotMovement(MovementOwner::AuraSeparation);
            return false;
        }
        if (!motion.CanChangeMovement() || bot->IsFalling() || ai->IsJumping()
            || bot->hasUnitState(UNIT_STAT_PROPELLED)) return false;
        auto const type = motion.GetCurrentMovementGeneratorType();
        if (type == CHASE_MOTION_TYPE || type == FOLLOW_MOTION_TYPE)
        {
            ai->StopMoving(); motion.Clear(false);
        }
        std::vector<castavoid::Threat> casts;
        auto const castRules = castavoid::Rules(bot->GetMapId());
        std::set<ObjectGuid> seen;
        auto addCaster = [&](Unit* enemy)
        {
            if (!enemy || !enemy->IsAlive() || !enemy->IsInMap(bot) || !enemy->IsInCombat()
                || !seen.insert(enemy->GetObjectGuid()).second) return;
            Spell* cast = enemy->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!cast) cast = enemy->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            if (cast) for (auto const& r : castRules)
                if (r.spell == cast->m_spellInfo->Id) casts.push_back({enemy, r});
        };
        addCaster(bot->GetVictim());
        for (Unit* enemy : bot->getAttackers()) addCaster(enemy);
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* peer = ref->getSource();
            if (!peer || !peer->IsAlive() || !peer->IsInWorld() || !peer->IsInMap(bot)) continue;
            addCaster(peer->GetVictim());
            for (Unit* enemy : peer->getAttackers()) addCaster(enemy);
        }
        auto const idle = partypos::ScanHostiles(bot, 80.0f);
        auto safe = [&](float x, float y, float z)
        {
            return hazard::AuraSeparationSafe(bot, rule.aura, rule.radius, rule.margin, x, y, z)
                && castavoid::SafeAt(bot, casts, x, y, z)
                && partypos::SafeFromHazards(bot, x, y) && partypos::SafeFromIdleHostiles(bot, x, y, idle);
        };
        if (safe(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()))
        {
            motion.StopOwnedBotMovement(MovementOwner::AuraSeparation);
            motion.HoldBotPosition(MovementOwner::AuraSeparation);
            return false;
        }
        std::list<hazard::Hazard> all;
        hazard::BuildHazards(bot, all, hazard::HAZARD_KIND_ALL);
        std::vector<hazard::Hazard> zones(all.begin(), all.end());
        ai::botmove::HazardEscapeSearch search;
        search.owner = MovementOwner::AuraSeparation;
        auto result = ai::botmove::EscapeFromHazards(bot, zones, [&](Movement::PointsArray const& path)
        {
            return path.size() >= 2 && safe(path.back().x, path.back().y, path.back().z)
                && castavoid::RemainingPathSafe(bot, path, nullptr, &idle);
        }, search);
        return result == ai::botmove::HazardEscape::Moving;
    }
}
