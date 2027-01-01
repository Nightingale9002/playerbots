#include "playerbot/EncounterPositioning.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/encounters/karathress/karathress.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/murmur/murmur.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/NalorakkTactics.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/SharedDamagePositioning.h"
#include "playerbot/BotMovement.h"
#include "playerbot/strategy/actions/MovementActions.h"
#include "MotionGenerators/MoveMap.h"
#include "MotionGenerators/MoveMapSharedDefines.h"
#include "playerbot/BotHazardPath.h"
#include "playerbot/BotHazardEscape.h"
#include "playerbot/EncounterCreatureSearch.h"
#include "playerbot/playerbot.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "playerbot/BossPullGeometry.h"
#include "playerbot/ExplosionMovementPolicy.h"
#include "playerbot/EscapePathSafety.h"
#include "AI/BaseAI/CreatureAI.h"
#include "Entities/DynamicObject.h"
#include "MotionGenerators/TargetedMovementGenerator.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/TankCarryMovement.h"
#include "playerbot/PartyControl.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/strategy/values/HazardsValue.h"
#include "playerbot/strategy/values/AoeValues.h"
#include "Spells/Spell.h"
#include "Spells/SpellMgr.h"
#include "Movement/MoveSplineInit.h"
#include "Movement/MoveSpline.h"
#include "Movement/MovementCollision.h"
#include "Movement/BotKnockbackCollision.h"
#include "Maps/Map.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <mutex>
#include <limits>

namespace ai::botmove
{
    // The destination is an offset on the ground, not the target's feet.
    // Use only the surface connected to both ends of this bearing. The regular
    // path request still owns collision, obstacle and endpoint validation.
    static bool OffsetSurface(dtNavMeshQuery const& query, float const* start, float const* target,
        float const* offset, float& height, bool flank)
    {
        dtQueryFilter filter;
        filter.setIncludeFlags(NAV_GROUND);
        filter.setExcludeFlags(NAV_WATER | NAV_MAGMA_SLIME | NAV_GROUND_STEEP);
        float const bounds[] = {1.f, 2.f, 1.f};
        dtPolyRef first = 0;
        float feet[3];
        bool over = false;
        if (dtStatusFailed(query.findNearestPoly(start, bounds, &filter, &first, feet, &over))
            || !first || !over || std::fabs(feet[1] - start[1]) > 1.f) return false;

        dtPolyRef visited[64];
        int count = 0;
        float hit = 0.f, normal[3], floor;
        // A rear point need not lie along the line to the victim. Trace to
        // the requested XY from our own floor before planning the exact path.
        float const* end = flank ? offset : target;
        dtStatus const status = query.raycast(first, feet, end, &filter, &hit, normal, visited, &count, 64);
        if (dtStatusFailed(status) || dtStatusDetail(status, DT_BUFFER_TOO_SMALL) || !count || hit < 1.f
            || dtStatusFailed(query.getPolyHeight(visited[count-1], end, &floor))
            || !std::isfinite(floor) || std::fabs(floor - end[1]) > (flank ? bounds[1] : 1.f)) return false;
        if (flank)
        {
            height = floor;
            return true;
        }
        for (int i = 0; i < count; ++i)
            if (dtStatusSucceed(query.getPolyHeight(visited[i], offset, &height)))
                return std::isfinite(height);
        return false;
    }

}

namespace ai::eleaudit
{
    bool Point(Player* bot, char const* source, float x, float y, float z, float tolerance, char const* phase);
}

namespace ai
{
    namespace encounterposition
    {
        static bool AdmitSeatRoute(Player* bot, float x, float y, float z, Movement::PointsArray& path)
        {
            if (path.size() < 2) return false;
            auto const end = path.back();
            if (!ai::pullback::AdmitExistingRoute(bot, x, y, z, path)) return false;
            // A detour may project to a different endpoint. Keep the seat's own hazard gate.
            return (end.x == path.back().x && end.y == path.back().y)
                || partypos::SafeFromHazards(bot, path.back().x, path.back().y);
        }

        inline std::vector<ai::pullback::Point> BossCarryStep(Movement::PointsArray const& path)
        {
            std::vector<ai::pullback::Point> points;
            points.reserve(path.size());
            for (auto const& point : path) points.push_back({point.x, point.y, point.z});
            return ai::tankcarry::ShortPrefix(points);
        }

        inline bool BossCarryStepMovesAway(ai::spread::Point const& tank,
            ai::spread::Point const& endpoint, ai::spread::Point const& goal)
        {
            float const dx = endpoint.x - tank.x, dy = endpoint.y - tank.y, dz = endpoint.z - tank.z;
            float const gx = goal.x - tank.x, gy = goal.y - tank.y, gz = goal.z - tank.z;
            return dx * gx + dy * gy + dz * gz < 0.0f
                && ai::spread::Distance(endpoint, goal) > ai::spread::Distance(tank, goal);
        }

        static ChaseMovementGenerator const* FollowingTank(Unit* boss, Player* bot)
        {
            MovementGenerator const* movement = boss->GetMotionMaster()->GetCurrent();
            ChaseMovementGenerator const* chase = movement && movement->GetMovementGeneratorType() == CHASE_MOTION_TYPE
                ? static_cast<ChaseMovementGenerator const*>(movement) : nullptr;
            return chase && chase->GetCurrentTarget() == bot ? chase : nullptr;
        }

        // Both ordinary seating and a mechanic's return use the same boss-first
        // admission. Never infer boss arrival from the tank reaching its seat.
        bool DriveBossToPoint(PlayerbotAI* ai, Player* bot, Unit* boss,
            ai::spread::Point const& seat, ai::spread::Profile const& profile,
            MovementOwner owner, uint32& moveAt, uint32& logAt, bool* reserved,
            bool requireThreatLead, bool steerHazards)
        {
            if (reserved) *reserved = false;
            using namespace ai::spread;
            if (!ai || !bot || !boss) return false;
            MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), owner);
            bool const aggro = boss->GetVictim() == bot;
            auto const* chase = FollowingTank(boss, bot);
            bool const follows = chase != nullptr;
            bool const bossMoving = boss->IsMoving() && !boss->movespline->Finalized();
            BossPullGoal const goal = BossPullDestination(At(boss), At(bot), profile.center, seat,
                profile.bossTolerance, profile.geometry.arrivalTolerance,
                follows ? chase->GetTargetDistance(*boss, false) : 0.0f,
                follows ? chase->GetTargetDistance(*boss, true) : 0.0f,
                aggro, bossMoving,
                boss->IsNonMeleeSpellCasted(false, false, true));
            uint32 const now = WorldTimer::getMSTime();
            auto trace = [&](char const* reason)
            {
                if (logAt && WorldTimer::getMSTimeDiff(logAt, now) < 2000) return;
                logAt = now ? now : 1;
                sLog.outError("[BOSS-PULL] tank=%u inst=%u entry=%u phase=%s bossError=%.3f tolerance=%.3f boss=(%.3f,%.3f,%.3f) center=(%.3f,%.3f,%.3f) tank=(%.3f,%.3f,%.3f) goal=(%.3f,%.3f,%.3f)",
                    bot->GetGUIDLow(), bot->GetInstanceId(), boss->GetEntry(), reason, goal.error, profile.bossTolerance,
                    boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ(),
                    profile.center.x, profile.center.y, profile.center.z,
                    bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), goal.point.x, goal.point.y, goal.point.z);
            };
            if (!bot->GetMotionMaster()->ReserveBotMovement(owner)) { trace("owner-denied"); return false; }
            if (reserved) *reserved = true;
            auto& routeState = ai::combatmovement::StateOf(bot);
            auto& carry = routeState.bossCarry;
            routeState.bossCarryTarget = boss->GetObjectGuid();
            routeState.bossCarryCenter = profile.center;
            routeState.bossCarryUntil = goal.phase == BossPullPhase::Seat ? 0 : now + 2000;
            if (goal.phase == BossPullPhase::Wait)
            {
                trace(!aggro ? "wait-aggro" : !follows ? "wait-chase" : "wait-boss");
                routeState.bossCarryWasMoving = false;
                ai::tankcarry::Stop(bot, carry, owner);
                bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                if (aggro) bot->GetMotionMaster()->HoldBotPosition(owner);
                else if (reserved) *reserved = false;
                return false;
            }
            Point destination = goal.point;
            destination.footprint = bot->GetObjectBoundingRadius();
            bot->UpdateGroundPositionZ(destination.x, destination.y, destination.z);
            uint32 const threatSequence = ai::dpsfsm::TankThreatSequence(bot);
            bool const moving = aggro && follows && bossMoving;
            bool const chaseStarted = moving && !routeState.bossCarryWasMoving;
            routeState.bossCarryWasMoving = moving;
            // Once the Boss follows, the live settle goal can lie behind the
            // unfinished guide step. Stop walking away from the live settle goal.
            if (chaseStarted && carry.spline && carry.spline == bot->movespline->GetId()
                && !bot->movespline->Finalized())
            {
                G3D::Vector3 const end = bot->movespline->FinalDestination();
                if (BossCarryStepMovesAway(At(bot), {end.x, end.y, end.z}, destination))
                    ai::tankcarry::FinishEarlyForThreat(bot, carry, owner, threatSequence);
            }
            // The native holder keeps carrying. DPS admission owns threat
            // margins; no extra hostile cast is required between short steps.
            auto const progress = ai::tankcarry::Poll(bot, carry, owner, threatSequence, nullptr, requireThreatLead, true);
            if (progress != ai::tankcarry::Progress::Ready)
            {
                if (progress == ai::tankcarry::Progress::Threat)
                {
                    trace("threat");
                    bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                    if (reserved) *reserved = false;
                }
                return false;
            }
            if (Distance(At(bot), destination) <= profile.geometry.arrivalTolerance)
            {
                trace(goal.phase == BossPullPhase::Seat ? "seated" : "wait-follow");
                ai::tankcarry::Stop(bot, carry, owner);
                bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                bot->GetMotionMaster()->HoldBotPosition(owner);
                return goal.phase == BossPullPhase::Seat;
            }
            if (!ai->CanMove() || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
            Movement::PointsArray path;
            float cost = 0;
            char const* failure = "route-denied";
            auto hold = [&]()
            {
                ai::tankcarry::Stop(bot, carry, owner);
                bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                bot->GetMotionMaster()->HoldBotPosition(owner);
            };
            // 带位只用 Advance 语义：寻路只回答"能不能朝这个点走出有效的一步"，
            // **不回答"能不能精确到达"**。精确终点/地面高度差属于"到没到位"，
            // 由上面的 `Distance(At(bot), destination) <= arrivalTolerance` 每个 tick 判定。
            // 旧写法用 RouteEnd::Exact：PATHFIND_INCOMPLETE 或终点三维误差 >0.25（含 Z）
            // 就 return false，调用方随即 hold 站着不动 —— 等于让寻路否决了带位策略。
            Point const from=At(bot),probe=BossCarryProbe(from,destination);
            std::vector<ai::pullback::Point> step;
            auto admit = [&](Point candidate)
            {
                bot->UpdateGroundPositionZ(candidate.x,candidate.y,candidate.z);
                if (!Route(bot, candidate, path, cost, profile.geometry.arrivalTolerance, &failure,
                        ai::spread::RouteEnd::Advance, nullptr, true)) return false;
                auto const endpoint=path.back();
                if (!AdmitSeatRoute(bot,endpoint.x,endpoint.y,endpoint.z,path))
                { failure="pullback-denied"; return false; }
                step=BossCarryStep(path);
                if (!ai::pullback::PathAllowed(bot,step))
                { failure="step-denied"; return false; }
                return true;
            };
            bool admitted=admit(probe),detour=false;
            bool const floorBlocked=!admitted && (std::strcmp(failure,"hazard-route")==0
                || std::strcmp(failure,"hazard-endpoint")==0);
            if (steerHazards && floorBlocked)
            {
                float const dx=probe.x-from.x,dy=probe.y-from.y;
                for (float turn : {Pi/6,-Pi/6,Pi/3,-Pi/3,Pi/2,-Pi/2})
                {
                    Point candidate=probe;
                    candidate.x=from.x+dx*std::cos(turn)-dy*std::sin(turn);
                    candidate.y=from.y+dx*std::sin(turn)+dy*std::cos(turn);
                    if (admit(candidate)) { admitted=true;detour=true;break; }
                }
            }
            if (!admitted) { trace(failure);hold();return false; }
            if (!bot->GetMotionMaster()->CanChangeMovement()) { trace("movement-denied");return false; }
            trace(detour ? "detour" : goal.phase == BossPullPhase::Seat ? "to-seat"
                : goal.phase == BossPullPhase::Settle ? "settle" : "guide");
            if (ai::tankcarry::Launch(bot, step, boss, owner, carry, threatSequence, nullptr, requireThreatLead,
                Movement::PathOrigin::Navmesh, false, true))
                moveAt = now ? now : 1;
            else
            {
                trace("launch-denied");
                bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                if (reserved) *reserved = false;
            }
            return false;
        }

        // Mechanic slots reuse the native chase and short threat-step driver.
        bool FixedBossPointPending(FixedBossPoint const& point)
        {
            return point.boss && (ai::spread::Distance(ai::spread::At(point.boss), point.center) > point.tolerance
                || (point.boss->IsMoving() && !point.boss->movespline->Finalized()));
        }

        bool DriveBossToPoint(PlayerbotAI* ai, Player* bot, FixedBossPoint const& point,
            MovementOwner owner, uint32& moveAt, uint32& logAt)
        {
            if (!ai || !bot || ai->GetBot() != bot) return false;
            ai::spread::Profile profile;
            profile.center = point.center;
            profile.centerSet = true;
            profile.bossTolerance = point.tolerance;
            profile.geometry.arrivalTolerance = point.arrivalTolerance;
            return DriveBossToPoint(ai, bot, point.boss, point.seat, profile, owner, moveAt, logAt,
                nullptr, point.requireThreatLead, point.steerHazards);
        }

        struct PackKnockback
        {
            Creature* source;
            float horizontal, vertical, distance;
            uint32 effect;
        };

        static float KnockbackDistance(Player* member, Creature* source, SpellEntry const* spell,
            std::vector<PackKnockback>* pushes = nullptr)
        {
            if (!spell) return 0.0f;
            float room = 0.0f;
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (spell->Effect[i] == SPELL_EFFECT_KNOCK_BACK)
                {
                    // Share the maximum native spell roll and flight model with the eagle phase.
                    float const vertical = source->CalculateSpellEffectValue(member, spell,
                        SpellEffectIndex(i), nullptr, true) * 0.1f;
                    float const horizontal = spell->EffectMiscValue[i] * 0.1f;
                    auto const landing = Movement::TraceKnockbackLanding(0, 0, 0, 0, horizontal, vertical,
                        [](Movement::KnockbackLanding const&, Movement::KnockbackLanding const&) { return 1.0f; });
                    float const distance = std::hypot(landing.x, landing.y);
                    if (pushes && distance > 0.f) pushes->push_back({source, horizontal, vertical, distance, i});
                    room = std::max(room, distance);
                }
            return room;
        }

        // Test the ground projection, including short rolls. The server still
        // owns the actual flight and collision response.
        static bool KnockbackLaneClear(Player* bot, PackKnockback const& push, ai::spread::Point const& seat,
            float fromX, float fromY, std::vector<botmove::IdleObserver> const& observers)
        {
            float const dx = seat.x - fromX, dy = seat.y - fromY;
            float const length = std::hypot(dx, dy);
            if (length < 0.01f) return false;
            Movement::PointsArray lane{{seat.x, seat.y, seat.z},
                {seat.x + push.distance * dx / length, seat.y + push.distance * dy / length, seat.z}};
            auto clear = [&]()
            {
                for (auto const& observer : observers)
                    if (!botmove::ClearsIdleObserver(observer, lane)) return false;
                return true;
            };
            if (clear()) return true;
            // Only a real swept hit can shorten a dangerous lane. A low rail
            // that blocks the wall probe alone may be cleared in flight.
            if (!partypos::WallAt(bot->GetMap(), seat.x, seat.y, seat.z, dx / length, dy / length)) return false;
            auto const hit = Movement::TraceKnockbackLanding(seat.x, seat.y, seat.z, std::atan2(dy, dx),
                push.horizontal, push.vertical, [bot](auto const& a, auto const& b)
                {
                    return Movement::MovementSegmentFraction(*bot, {a.x, a.y, a.z}, {b.x, b.y, b.z});
                });
            if (!hit.blocked) return false;
            lane.back() = G3D::Vector3(hit.x, hit.y, seat.z);
            return clear();
        }

        struct KnockbackRisk
        {
            PackKnockback push;
            Unit* center;
            float minimum, maximum, cone;

            bool Covers(ai::spread::Point const& point) const
            {
                float const dx = point.x - center->GetPositionX(), dy = point.y - center->GetPositionY();
                float const dz = point.z - center->GetPositionZ();
                float const square = dx * dx + dy * dy + dz * dz;
                if (square < minimum * minimum || square > maximum * maximum) return false;
                if (!cone) return true;
                float const facing = center->GetOrientation();
                float const dot = dx * std::cos(facing) + dy * std::sin(facing);
                return (cone < 0.f ? -dot : dot) >= std::hypot(dx, dy) * std::cos(std::abs(cone) * 0.5f);
            }
        };

        static void AddKnockbackRisk(Player* bot, PackKnockback const& push, SpellEntry const* spell,
            CreatureSpellListTargeting const* targeting, std::vector<KnockbackRisk>& result)
        {
            Creature* source = push.source;
            uint32 const i = push.effect;
            uint32 const a = spell->EffectImplicitTargetA[i], b = spell->EffectImplicitTargetB[i];
            auto mode = [&](uint32 id) { return a == id || b == id; };
            auto const* range = sSpellRangeStore.LookupEntry(spell->rangeIndex);
            bool const attackSelection = targeting && targeting->Type == SPELL_LIST_TARGETING_ATTACK;
            Spell* cast = source->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            Unit* selected = cast && cast->m_spellInfo == spell ? cast->m_targets.getUnitTarget() : nullptr;
            if (mode(TARGET_UNIT_ENEMY) || mode(TARGET_UNIT))
            {
                // Never apply a victim-only punt to everybody near the tank.
                if (selected && selected != bot) return;
                if (!selected && !attackSelection && source->GetVictim() != bot) return;
                if (!range) return;
                float const reach = source->GetCombinedCombatReach(bot, true, 0.f);
                float const extra = source->GetCombatReach() + bot->GetCombatReach();
                float minimum = GetSpellMinRange(range);
                if (minimum > 0.f) minimum += (range->Flags & SPELL_RANGE_FLAG_RANGED) ? reach : extra;
                if (attackSelection && (targeting->Param3 & SELECT_FLAG_NOT_IN_MELEE_RANGE))
                    minimum = std::max(minimum, reach);
                float const maximum = (range->Flags & SPELL_RANGE_FLAG_MELEE) ? reach : GetSpellMaxRange(range) + extra;
                result.push_back({push, source, minimum, maximum, 0.f});
                return;
            }
            Unit* center = source;
            float cone = 0.f;
            if (mode(TARGET_ENUM_UNITS_ENEMY_AOE_AT_DEST_LOC))
                center = selected ? selected : source->GetVictim();
            else if (mode(TARGET_ENUM_UNITS_ENEMY_IN_CONE_24) || mode(TARGET_ENUM_UNITS_ENEMY_IN_CONE_54))
            {
                // A random-target cone may turn to face us before its cast.
                if (!attackSelection || selected)
                {
                    auto const* data = sSpellCones.LookupEntry<SpellCone>(sSpellMgr.GetFirstSpellInChain(spell->Id));
                    cone = data ? G3D::toRadians(data->coneAngle) : M_PI_F / 3.f;
                }
            }
            else if (!mode(TARGET_ENUM_UNITS_ENEMY_AOE_AT_SRC_LOC)) return;
            float const radius = spell->EffectRadiusIndex[i]
                ? GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[i])) : GetSpellMaxRange(range);
            if (center && radius > 0.f) result.push_back({push, center, 0.f, radius, cone});
        }

        static void CollectKnockbackRisks(Player* bot, Creature* mob, std::vector<PackKnockback>& pushes,
            std::vector<KnockbackRisk>& risks)
        {
            if (!mob || !mob->IsAlive() || !mob->IsInMap(bot) || !mob->IsInCombat()
                || !bot->CanAttack(mob)) return;
            auto const& list = mob->GetSpellList();
            if (list.Disabled) return;
            for (auto const& entry : list.Spells)
            {
                if (entry.second.DisabledForAI) continue;
                auto const* spell = sSpellTemplate.LookupEntry<SpellEntry>(entry.second.SpellId);
                pushes.clear();
                KnockbackDistance(bot, mob, spell, &pushes);
                if (!pushes.empty() && partycontrol::HasTankSeparationControl(mob)) return;
                for (auto const& push : pushes)
                    AddKnockbackRisk(bot, push, spell, entry.second.Target, risks);
            }
        }

        static bool KnockbackRisksClear(Player* bot, std::vector<KnockbackRisk> const& risks,
            ai::spread::Point const& point, std::vector<botmove::IdleObserver> const& observers)
        {
            for (auto const& risk : risks)
            {
                Creature* mob = risk.push.source;
                if (risk.Covers(point) && !KnockbackLaneClear(bot, risk.push, point,
                    mob->GetPositionX(), mob->GetPositionY(), observers)
                    && mob->IsWithinLOS(point.x, point.y, point.z + bot->GetCollisionHeight(), true)) return false;
            }
            return true;
        }

        PositionFilter DpsKnockbackFilter(PlayerbotAI* ai, Unit* target)
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot || !target || !bot->IsInCombat() || !bot->GetGroup() || !bot->GetMap()->IsDungeon()
                || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot) || partypos::IsBossLike(target)) return {};

            std::vector<KnockbackRisk> risks;
            std::vector<PackKnockback> pushes;
            CollectKnockbackRisks(bot, dynamic_cast<Creature*>(target), pushes, risks);
            for (ObjectGuid guid : ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("attackers")->Get())
            {
                if (guid == target->GetObjectGuid()) continue;
                Creature* other = ai->GetCreature(guid);
                if (!other || !other->IsAlive() || !other->IsInCombat() || !other->IsInMap(bot)) continue;
                if (partypos::IsBossLike(other)) return {};
                CollectKnockbackRisks(bot, other, pushes, risks);
            }
            if (risks.empty()) return {};
            std::vector<botmove::IdleObserver> observers;
            for (auto const& nearby : MovementAction::GetNearbyCombatHostiles(ai))
            {
                Unit* unit = nearby.unit;
                if (!unit || !unit->IsAlive() || !unit->IsInMap(bot) || unit->IsInCombat() || unit->GetVictim()
                    || !bot->IsEnemy(unit) || !bot->CanAttack(unit) || !unit->CanAttackOnSight(bot)
                    || unit->GetCombatManager().IsInEvadeMode() || !pullback::NeedsAggroClearance(unit)
                    || partycontrol::HasTankSeparationControl(unit)) continue;
                observers.emplace_back(bot, unit, G3D::Vector3(unit->GetPositionX(), unit->GetPositionY(),
                    unit->GetPositionZ()), nearby.aggroRadius);
            }
            if (observers.empty()) return {};
            return [bot, risks = std::move(risks), observers = std::move(observers)](float x, float y, float z)
            {
                ai::spread::Point const point{x, y, z};
                return KnockbackRisksClear(bot, risks, point, observers);
            };
        }

        // Global tank rule: move the held pack, not merely the tank's feet,
        // away from protected control and unpulled packs before using splash.
        inline bool TankCrowdControlPoint(Player* bot, FixedBossPoint& out)
        {
            struct Pull
            {
                ObjectGuid target;
                ai::spread::Point center, seat;
            };
            static thread_local std::map<ObjectGuid, Pull> pulls;
            if (!bot) return false;
            auto release = [&]() { pulls.erase(bot->GetObjectGuid()); return false; };
            if (!bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap()
                || !bot->IsInCombat() || !PlayerbotAI::IsTank(bot) || !bot->GetGroup()) return release();
            std::vector<Creature*> controlled, held, idle, peers;
            // Match the common kill/control planner's local combat scope. Do
            // not enumerate the map store to discover this tank's nearby pack.
            CreatureList nearby;
            float const radius = sPlayerbotAIConfig.sightDistance;
            MaNGOS::AnyUnitInObjectRangeCheck check(bot, radius);
            MaNGOS::CreatureListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(nearby, check);
            Cell::VisitAllObjects(static_cast<WorldObject const*>(bot), searcher, radius);
            for (Creature* c : nearby)
            {
                if (!c || !c->IsAlive() || !c->IsInWorld() || !c->IsInMap(bot)) continue;
                // Stair water follows its own route or stays rooted. Neither
                // kind belongs to a movable pack or an idle-pull obstacle.
                if (vashj::IsElemental(c)) continue;
                // Do not replace a live boss's formation with an idle-pack
                // detour. Malacrass explicitly needs separation in his hall.
                // Sap and other controls applied before the pull need not put
                // their target in combat. Include our party's auras as before.
                bool ours = partypos::EngagedByParty(bot, c);
                if (ours && !malacrass::IsActor(c) && partypos::IsBossLike(c)) return release();
                if (!ours)
                    for (auto const& application : c->GetSpellAuraHolderMap())
                        if (auto const* aura = application.second; aura && !aura->IsDeleted()
                            && ai::partycontrol::IsLongControl(aura->GetSpellProto()))
                            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                                if (Player* member = ref->getSource())
                                    if (aura->GetCasterGuid() == member->GetObjectGuid()
                                        || (member->GetPet() && aura->GetCasterGuid() == member->GetPet()->GetObjectGuid()))
                                        ours = true;
                if (bot->IsFriend(c)) continue;
                if (!ours && c->GetVictim() != bot)
                {
                    if (!c->IsInCombat() && bot->IsEnemy(c) && bot->CanAttack(c)
                        && c->CanAttackOnSight(bot) && !c->GetCombatManager().IsInEvadeMode()) idle.push_back(c);
                    continue;
                }
                // [2026-12-10 站长口径] 只有**真正挂在怪身上的长控**才触发"带怪离控"：
                //   之前把"队友正在读 CC"也算受控（`ObserveLongControl` 的 executing 分支），
                //   实测法师刚开始读变形术、还没生效，坦克就把整包怪拖走十几码。
                // One sheep landing must not pull the other marked enemies
                // out of an opening cast. Never wait for a bare icon.
                if (ours && !malacrass::IsActor(c) && PossibleAttackTargetsValue::IsCcMarked(c, bot)
                    && !ai::partycontrol::HasTankSeparationControl(c)
                    && ai::partycontrol::PendingLongControl(bot, bot, c)) return release();
                if (PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(c, bot))
                {
                    if (ours) controlled.push_back(c);
                }
                else if (c->GetVictim() == bot && !malacrass::Reserved(bot, c))
                {
                    // A stationary caster excluded from tank duties cannot be
                    // translated with the tank's melee pack.
                    if (malacrass::IsActor(c) && c->GetEntry() != malacrass::Boss
                        && !targetpolicy::Allows(PossibleAttackTargetsValue::IgnoreModeOf(c), true)) continue;
                    held.push_back(c);
                }
                else if (ours && c->GetVictim() != bot && !malacrass::IsActor(c))
                    peers.push_back(c);
            }
            if ((controlled.empty() && idle.empty()) || (held.empty() && (peers.empty() || idle.empty())))
                return release();
            if (controlled.empty() && (partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot)))
                return release();
            // Seed has the largest ordinary splash radius. Predict the translation
            // of each held mob, not just the tank or the selected kill target.
            constexpr float clearance = 15.0f;
            constexpr float maximumSeparation = 50.0f;
            constexpr float tolerance = 0.25f;
            auto clear = [&](Creature* target, ai::spread::Point const& center, float margin)
            {
                for (Creature* mob : held)
                    for (Creature* other : idle)
                    {
                        // A translated splash center is not the tank's position.
                        // Match area admission: test LOS only inside the footprint.
                        float const x = center.x + mob->GetPositionX() - target->GetPositionX();
                        float const y = center.y + mob->GetPositionY() - target->GetPositionY();
                        float const z = center.z + mob->GetPositionZ() - target->GetPositionZ();
                        float const dx = x - other->GetPositionX(), dy = y - other->GetPositionY();
                        float const dz = z - other->GetPositionZ();
                        float const minimum = clearance + margin + mob->GetCombatReach() + other->GetCombatReach();
                        if (dx*dx + dy*dy + dz*dz < minimum*minimum
                            && other->IsWithinLOS(x, y, z + bot->GetCollisionHeight(), true)) return false;
                    }
                // A common translation checks every mob currently held by this
                // tank; a second tank's independently held pack is not moved.
                for (Creature* mob : held)
                {
                    float const x = center.x + mob->GetPositionX() - target->GetPositionX();
                    float const y = center.y + mob->GetPositionY() - target->GetPositionY();
                    if (mob != target && malacrass::IsActor(mob) && !malacrass::InHall(x, y)) return false;
                    for (Creature* cc : controlled)
                    {
                        float const z = center.z + mob->GetPositionZ() - target->GetPositionZ();
                        float const dx = x - cc->GetPositionX(), dy = y - cc->GetPositionY();
                        float const dz = z - cc->GetPositionZ();
                        // With Malacrass's reserved helpers the pack stays single-target.
                        // Use center spacing here. Spell admission still checks the full hitboxes.
                        float const minimum = clearance + margin + (malacrass::IsActor(mob) && malacrass::IsActor(cc)
                            ? 0.0f : mob->GetCombatReach() + cc->GetCombatReach());
                        if (std::hypot(dx, dy) < minimum
                            || std::sqrt(dx * dx + dy * dy + dz * dz) > maximumSeparation - margin) return false;
                    }
                }
                return true;
            };
            // A second tank's pack stays where it is. Evaluate its actual
            // spell footprint, not a translation with our own chase anchor.
            std::vector<KnockbackRisk> peerRisks;
            std::vector<botmove::IdleObserver> observers;
            auto collectObservers = [&]()
            {
                for (Creature* other : idle)
                    if (pullback::NeedsAggroClearance(other))
                        observers.emplace_back(bot, other,
                            G3D::Vector3(other->GetPositionX(), other->GetPositionY(), other->GetPositionZ()),
                            other->GetAttackDistance(bot));
            };
            if (!idle.empty() && !peers.empty() && bot->GetMap()->IsDungeon())
            {
                std::vector<PackKnockback> scratch;
                for (Creature* mob : peers)
                    CollectKnockbackRisks(bot, mob, scratch, peerRisks);
                if (!peerRisks.empty()) collectObservers();
            }
            auto reachable = [&](ai::spread::Point const& seat)
            {
                Movement::PointsArray path;
                float cost = 0.0f;
                // PositionSafe owns idle detection at the projected tank position
                // for both cached and new seats. Route also checks the approach.
                // CC needs a complete destination before taking its first step.
                // A door prefix is useful for ordinary approach, not for this pull.
                return ai::spread::Route(bot, seat, path, cost, tolerance)
                    && ai::pullback::PositionSafe(bot, seat.x, seat.y, seat.z);
            };
            if (held.empty())
            {
                // Between two knockbacks the victim may have lost aggro.
                // Use a normal mechanic slot without dragging the other tank's mob.
                pulls.erase(bot->GetObjectGuid());
                auto const at = ai::spread::At(bot);
                if (observers.empty() || KnockbackRisksClear(bot, peerRisks, at, observers)) return false;
                for (float radius : {4.f, 8.f, 12.f, 16.f})
                    for (unsigned i = 0; i < 8; ++i)
                    {
                        auto seat = ai::spread::InnerRingPoint(at, radius, 0.f, i, 8);
                        bot->UpdateGroundPositionZ(seat.x, seat.y, seat.z);
                        if (!partypos::SafeFromHazards(bot, seat.x, seat.y)
                            || !KnockbackRisksClear(bot, peerRisks, seat, observers) || !reachable(seat)) continue;
                        out = {};
                        out.seat = seat;
                        return true;
                    }
                return false;
            }
            auto previous = pulls.find(bot->GetObjectGuid());
            Creature* target = nullptr;
            // A ranged helper targeting the tank is not a reliable chase anchor.
            // Steer the actual boss even while another target is selected.
            if (bot->GetMapId() == malacrass::MapId)
                for (Creature* mob : held)
                    if (mob->GetEntry() == malacrass::Boss) { target = mob; break; }
            if (!target && previous != pulls.end())
                for (Creature* mob : held)
                    if (mob->GetObjectGuid() == previous->second.target) target = mob;
            if (!target)
            {
                for (Creature* mob : held)
                    if (mob == bot->GetVictim()) target = mob;
                if (!target) target = held.front();
            }
            auto const here = ai::spread::At(target);
            bool const malacrassActor = malacrass::IsActor(target);
            bool const malacrassBoss = malacrassActor && target->GetEntry() == malacrass::Boss;
            // Ordinary dungeon packs only. Read the active spells on the mobs
            // this tank actually holds, not an entry-wide assumed push radius.
            std::vector<PackKnockback> pushes;
            if (!idle.empty() && !malacrassActor && bot->GetMap()->IsDungeon())
            {
                for (Creature* mob : held)
                {
                    auto const& list = mob->GetSpellList();
                    if (list.Disabled) continue;
                    for (auto const& entry : list.Spells)
                        if (!entry.second.DisabledForAI)
                            KnockbackDistance(bot, mob, sSpellTemplate.LookupEntry<SpellEntry>(entry.second.SpellId), &pushes);
                }
                if (!pushes.empty() && observers.empty()) collectObservers();
            }
            auto safeBehind = [&](ai::spread::Point const& center, ai::spread::Point const& seat)
            {
                if (observers.empty() || malacrassActor) return true;
                if (!KnockbackRisksClear(bot, peerRisks, seat, observers)) return false;
                for (auto const& push : pushes)
                    if (!KnockbackLaneClear(bot, push, seat, center.x + (push.source->GetPositionX() - here.x),
                        center.y + (push.source->GetPositionY() - here.y), observers)) return false;
                return true;
            };
            float const reach = target->GetCombinedCombatReach(bot);
            constexpr float hallRadius = 12.0f;
            float const seatRadius = hallRadius + reach * 0.5f;
            ai::spread::Point hall{};
            if (malacrassBoss)
            {
                float facing;
                target->GetRespawnCoord(hall.x, hall.y, hall.z, &facing);
                hall.x += 18.f * std::cos(facing);
                hall.y += 18.f * std::sin(facing);
            }
            // The boss center and the tank seat are different points. The
            // carry step is derived from the center even when the seat is safe.
            std::vector<hazard::Hazard> floors;
            float lowY = malacrass::HallFront, highY = malacrass::HallEntrance;
            if (malacrassActor && !controlled.empty())
            {
                floors = hazard::CurrentHazards(bot);
                floors.erase(std::remove_if(floors.begin(), floors.end(), [](auto const& zone)
                {
                    return zone.kind != hazard::HazardKind::GroundAoe || zone.spell != 43429
                        || !zone.source.IsDynamicObject();
                }), floors.end());
                for (auto const& zone : floors)
                {
                    float const reach = hazard::Reach(zone);
                    if (zone.x - reach > malacrass::HallLeft || zone.x + reach < malacrass::HallRight) continue;
                    if (bot->GetPositionY() < zone.y) highY = std::min(highY, zone.y);
                    else lowY = std::max(lowY, zone.y);
                }
            }
            auto inHall = [&](ai::spread::Point const& point, float radius)
            {
                if (malacrassActor && (!malacrass::InHall(point.x, point.y)
                    || point.y < lowY || point.y > highY)) return false;
                for (auto const& zone : floors)
                    if (hazard::HazardBlocks(bot, zone, point.x, point.y, point.z)) return false;
                // Once CC lands the whole central rectangle is available. The
                // smaller approach circle can exclude every separated seat.
                return !malacrassBoss || !controlled.empty()
                    || std::hypot(point.x - hall.x, point.y - hall.y) <= radius;
            };
            // A legal seat can still require an illegal lead step beyond a pillar.
            // Use the driver's current chase geometry before committing either plan.
            auto const* chase = malacrassActor ? FollowingTank(target, bot) : nullptr;
            auto canLead = [&](ai::spread::Point const& center, ai::spread::Point const& seat)
            {
                if (!chase) return true;
                auto const goal = ai::spread::BossPullDestination(here, ai::spread::At(bot), center, seat,
                    tolerance, FixedBossPoint{}.arrivalTolerance, chase->GetTargetDistance(*target, false),
                    chase->GetTargetDistance(*target, true), target->GetVictim() == bot,
                    target->IsMoving() && !target->movespline->Finalized(),
                    target->IsNonMeleeSpellCasted(false, false, true));
                return goal.phase == ai::spread::BossPullPhase::Wait || inHall(goal.point, seatRadius);
            };
            bool const separated = inHall(here, hallRadius)
                && (!malacrassActor || malacrass::InHall(bot->GetPositionX(), bot->GetPositionY()))
                && clear(target, here, 0.0f) && safeBehind(here, ai::spread::At(bot));
            if (separated)
            {
                if (controlled.empty()) return release();
                if (previous == pulls.end()) return false;
                Pull const pull{target->GetObjectGuid(), here, ai::spread::At(bot)};
                pulls[bot->GetObjectGuid()] = pull;
                out = {target, pull.center, pull.seat, tolerance};
                return true;
            }
            if (previous != pulls.end() && previous->second.target == target->GetObjectGuid()
                && inHall(previous->second.center, hallRadius) && inHall(previous->second.seat, seatRadius)
                && clear(target, previous->second.center, tolerance)
                && safeBehind(previous->second.center, previous->second.seat)
                && canLead(previous->second.center, previous->second.seat)
                && reachable(previous->second.seat))
            {
                out = {target, previous->second.center, previous->second.seat, tolerance};
                return true;
            }
            struct Candidate { ai::spread::Point center, seat; float cost; };
            std::vector<Candidate> candidates;
            auto consider = [&](ai::spread::Point center, float angle)
            {
                target->UpdateGroundPositionZ(center.x, center.y, center.z);
                if (!inHall(center, hallRadius) || !clear(target, center, tolerance)) return;
                ai::spread::Point seat{center.x + reach * std::cos(angle),
                    center.y + reach * std::sin(angle), center.z};
                if (!inHall(seat, seatRadius)) return;
                bot->UpdateGroundPositionZ(seat.x, seat.y, seat.z);
                candidates.push_back({center, seat, ai::spread::Distance(ai::spread::At(bot), seat)});
            };
            if (malacrassActor && !controlled.empty())
            {
                // Sample both ends of the rectangle with room for the tank.
                // The same held-pack, idle, reach and route checks apply.
                for (float x : {108.f, 117.f, 126.f})
                {
                    consider({x, malacrass::HallEntrance - reach - tolerance, here.z}, float(M_PI) * 0.5f);
                    consider({x, malacrass::HallFront + reach + tolerance, here.z}, -float(M_PI) * 0.5f);
                }
            }
            if (malacrassBoss && !controlled.empty())
            {
                // The safe side of the hall can lie beyond the last ring around the boss.
                // Leave room for the tank to lead him one melee reach past the destination.
                float dx = 0.0f, dy = 0.0f;
                for (Creature* cc : controlled)
                {
                    dx += hall.x - cc->GetPositionX();
                    dy += hall.y - cc->GetPositionY();
                }
                float const length = std::hypot(dx, dy);
                if (length > 0.0f)
                {
                    float const scale = (seatRadius - reach - tolerance) / length;
                    ai::spread::Point center{hall.x + dx * scale, hall.y + dy * scale, here.z};
                    consider(center, std::atan2(center.y - here.y, center.x - here.x));
                }
            }
            float const bearing = target->GetAngle(bot);
            // A change of facing can keep an already separated pack in place.
            if (!observers.empty() && clear(target, here, tolerance))
                for (uint32 i = 0; i < 16; ++i)
                    consider(here, bearing + float(i) * float(M_PI) / 8.0f);
            size_t const pivots = observers.empty() ? 0 : candidates.size();
            for (float radius : {5.0f, 10.0f, 15.0f, 20.0f, 30.0f})
                for (uint32 i = 0; i < 16; ++i)
                {
                    float const angle = bearing + float(i) * float(M_PI) / 8.0f;
                    consider({here.x + radius * std::cos(angle),
                        here.y + radius * std::sin(angle), here.z}, angle);
                }
            auto closer = [](Candidate const& a, Candidate const& b) { return a.cost < b.cost; };
            if (pivots)
            {
                std::stable_sort(candidates.begin(), candidates.begin() + pivots, closer);
                std::stable_partition(candidates.begin(), candidates.begin() + pivots, [&](Candidate const& c)
                {
                    return partypos::WallBehind(target, c.seat.x, c.seat.y, c.seat.z);
                });
            }
            std::stable_sort(candidates.begin() + pivots, candidates.end(), closer);
            for (Candidate const& candidate : candidates)
            {
                if (!safeBehind(candidate.center, candidate.seat)
                    || !canLead(candidate.center, candidate.seat) || !reachable(candidate.seat)) continue;
                Pull const pull{target->GetObjectGuid(), candidate.center, candidate.seat};
                pulls[bot->GetObjectGuid()] = pull;
                out = {target, pull.center, pull.seat, tolerance};
                sLog.outError("[TANK-CC-PULL] tank=%u map=%u inst=%u target=%u held=%u controlled=%u clearance=%.1f maximum=%.1f center=(%.3f,%.3f,%.3f)",
                    bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), target->GetGUIDLow(),
                    uint32(held.size()), uint32(controlled.size()), clearance, maximumSeparation,
                    pull.center.x, pull.center.y, pull.center.z);
                return true;
            }
            return release();
        }

        // Recover under the current position owner's rules. A failed hazard
        // detour is not evidence of a stuck player: first require native
        // navigation to fail even without the temporary obstacles.
        inline bool RecoverGroundStart(Player* bot, ai::spread::Point const& goal,
            std::vector<hazard::Hazard> const& hazards,
            std::function<bool(Movement::PointsArray const&)> const& pathAdmit)
        {
            PlayerbotAI* ai = bot->GetPlayerbotAI();
            if (!ai || !bot->IsAlive() || !bot->IsInWorld() || !bot->movespline->Finalized()
                || bot->GetTransport() || bot->IsInWater() || bot->IsFalling() || ai->IsJumping()
                || bot->GetMotionMaster()->IsBotKnockback() || !ai->CanMove()
                || bot->IsNonMeleeSpellCasted(false, false, true)
                || nightbane::MainTank(bot)) return false;
            auto const owner = bot->GetMotionMaster()->RequestedBotMovementOwner();
            if (owner != MovementOwner::BossMechanic && owner != MovementOwner::Formation
                && !(owner == MovementOwner::Mechanic && malacrass::HallActive(bot))) return false;

            struct Search { uint32 last = 0; unsigned index = 0; };
            uint32 const now = WorldTimer::getMSTime();
            auto search = encounterstate::SharedStore<Search>().Get(
                {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGUIDLow()}, now);
            uint32 const elapsed = WorldTimer::getMSTimeDiff(search->last, now);
            if (search->last && elapsed < 250) return false;
            if (elapsed > 3000) search->index = 0;
            search->last = now ? now : 1;

            PathFinder probe(bot, true);
            ai::pullback::MovementRoom(bot).Apply(probe);
            if (probe.calculate(goal.x, goal.y, goal.z, false) && probe.IsPathExecutable()) return false;

            // Probe a bounded fan without moving. Try the goal, then the compass
            // headings nearest it, refining between headings on later passes.
            float const x = bot->GetPositionX(), y = bot->GetPositionY();
            float const bearing = std::atan2(goal.y - y, goal.x - x);
            constexpr float sector = M_PI_F / 4.0f;
            constexpr int offsets[] = {0, -1, 1, -2, 2, -3, 3, 4};
            auto canReturn = [&](Movement::PointsArray const& arc)
            {
                auto jump = arc;
                auto& feet = jump.back();
                feet.z += 0.5f;
                bot->UpdateAllowedPositionZ(feet.x, feet.y, feet.z);
                if (partypos::ReachedPoint2d(bot, feet.x, feet.y, 0.5f)
                    || !botmove::HazardPathSafe(bot, hazards, jump)
                    || (pathAdmit && !pathAdmit(jump))) return false;
                Movement::PointsArray tail;
                return botmove::FindGroundRoute(bot, hazards, feet, {goal.x, goal.y, goal.z}, tail)
                    && castavoid::RemainingPathSafe(bot, tail, nullptr)
                    && (!pathAdmit || pathAdmit(tail));
            };
            for (unsigned i = 0; i < 5; ++i)
            {
                unsigned const attempt = search->index++ % 65;
                float const angle = !attempt ? bearing : sector * (std::round(bearing / sector)
                    + offsets[(attempt - 1) % 8] + float((attempt - 1) / 8) / 8.0f);
                if (botmove::TryRecoveryJump(bot, x + 4.0f * std::cos(angle), y + 4.0f * std::sin(angle),
                    bot->GetPositionZ(), canReturn)) return true;
            }
            return false;
        }

        // 被击飞/卡墙导致无路径时的公共脱困：优先朝 boss 方向跳跃，落点必须
        // 可站立、无危险、可见；跳跃不可行才退回朝 boss 方向的短距步进。
        inline bool UnstuckStep(Player* bot, ai::spread::Point const& goal, Unit* toward = nullptr,
            std::function<bool(Movement::PointsArray const&)> const& pathAdmit = nullptr)
        {
            if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap())
                return false;
            if (partypos::MechanicOwnsPosition(bot) || ai::spread::OwnsPosition(bot)
                || partypos::TankWallAssigned(bot) || partypos::TacticalSpreadAssigned(bot)
                || ai::nightbane::MainTank(bot)) return false;
            auto const hazards = botmove::RouteHazards(bot);
            auto admit = [&](Movement::PointsArray const& path)
            {
                return botmove::HazardPathSafe(bot, hazards, path, false)
                    && (!pathAdmit || pathAdmit(path));
            };
            Unit* target = toward ? toward : bot->GetVictim();
            Map* map = bot->GetMap();
            auto& motion = *bot->GetMotionMaster();
            float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
            float dirX = target ? target->GetPositionX() - bx : goal.x - bx;
            float dirY = target ? target->GetPositionY() - by : goal.y - by;
            float len = std::hypot(dirX, dirY);
            if (len < 0.1f)
            {
                dirX = goal.x - bx;
                dirY = goal.y - by;
                len = std::hypot(dirX, dirY);
            }
            if (len >= 0.5f)
            {
                float const fraction = std::min(4.0f / len, 0.5f);
                if (botmove::TryRecoveryJump(bot, bx + dirX * fraction, by + dirY * fraction, bz, admit))
                    return true;
            }

            float const base = std::atan2(dirY, dirX);
            for (float step : {1.5f, 3.0f})
                for (unsigned i = 0; i < 8; ++i)
                {
                    float const angle = base + float(i) * float(M_PI) / 4.0f;
                    float const x = bx + step * std::cos(angle), y = by + step * std::sin(angle);
                    if (!MaNGOS::IsValidMapCoord(x, y))
                        continue;
                    float z = bz;
                    if (!partypos::TerrainOK(map, bz, x, y, z))
                        continue;
                    if (!partypos::SafeFromHazards(bot, x, y))
                        continue;
                    if (!map->IsInLineOfSight(bx, by, bz + 1.5f, x, y, z + 1.5f, false))
                        continue;
                    if (!motion.CanChangeMovement())
                        return false;
                    std::vector<ai::pullback::Point> checked;
                    if (!ai::pullback::MoveAllowed(bot, x, y, z, &checked) || checked.size() < 2)
                        continue;
                    Movement::PointsArray path;
                    for (auto const& p : checked) path.emplace_back(p.x, p.y, p.z);
                    botmove::PathOptions options;
                    options.admits = admit;
                    if (botmove::MoveAlongPath(bot, path, options)) return true;
                }
            return false;
        }

        // ===================================================================
        // 公共“跑到指定点”：复用方只给目标点（+可选朝向/容差/后退），
        // 寻路、路径准入、移动所有权与 spline 下发都在这里完成。
        // 遭遇特有的路径规则通过 pathAdmit 回调注入，不写进公共函数。
        // ===================================================================
        static bool PlanPointMove(Player* bot, ai::spread::Point const& request,
            std::function<bool(Movement::PointsArray const&)> const& pathAdmit,
            WorldObject* face, float routeTolerance, bool backpedal,
            char const** failure, ai::spread::RouteEnd end,
            Unit* toward, bool allowRecovery, Unit* offsetTarget)
        {
            auto reject = [failure](char const* reason) { if (failure) *failure = reason; return false; };
            if (!bot) return reject("no-bot");
            auto const hazards = botmove::RouteHazards(bot);
            auto& motion = *bot->GetMotionMaster();
            auto& saved = combatmovement::StateOf(bot);
            ObjectGuid const relative = offsetTarget ? offsetTarget->GetObjectGuid() : ObjectGuid();
            ObjectGuid const facing = face ? face->GetObjectGuid() : ObjectGuid();
            bool const continueRequest = saved.pointRouteSpline == bot->movespline->GetId() && !bot->movespline->Finalized()
                && saved.pointRouteMap == bot->GetMapId() && saved.pointRouteInstance == bot->GetInstanceId()
                && saved.pointRouteBackpedal == backpedal && saved.pointRouteFace == facing
                && saved.pointRouteEnd == uint8(end) && saved.pointRouteTarget == relative
                && std::hypot(request.x-saved.pointRouteX, request.y-saved.pointRouteY) <= 0.25f
                && std::fabs(request.z-saved.pointRouteZ) <= 0.25f;
            // Entry and role changes can tighten the room without a new hazard.
            bool const unchanged = continueRequest && saved.pointHazards.Unchanged(bot, hazards)
                && !ai::pullback::MovementRoom(bot).step;
            if (unchanged && !pathAdmit && motion.CanChangeMovement())
            { if (failure) *failure = "continuing"; return true; }
            if (!motion.CanChangeMovement()) return reject("movement-owner");
            if (continueRequest)
            {
                auto const& spline = bot->movespline->_Spline();
                Movement::PointsArray remaining{bot->movespline->ComputePosition()};
                for (int32 i=bot->movespline->GetRawPathIndex()+1; i<=spline.last(); ++i)
                    remaining.push_back(spline.getPoint(i));
                if ((unchanged || botmove::HazardPathSafe(bot, hazards, remaining, false))
                    && (!pathAdmit || pathAdmit(remaining)))
                { if (!unchanged) saved.pointHazards.Remember(bot, hazards); if (failure) *failure = "continuing"; return true; }
                botmove::Stop(bot);
            }
            if (!movementplanning::Frame::Allowed()) return reject("planning-deferred");
            auto goal = request;
            if (offsetTarget && !bot->GetTransport() && !offsetTarget->GetTransport()
                && !bot->IsInWater() && !offsetTarget->IsInWater()
                && !bot->IsFalling() && !bot->IsFreeFlying() && !offsetTarget->IsFlying())
            {
                auto const* query = MMAP::MMapFactory::createOrGetMMapManager()->GetNavMeshQuery(bot->GetMapId(), bot->GetInstanceId());
                float const start[] = {bot->GetPositionY(), bot->GetPositionZ(), bot->GetPositionX()};
                float const target[] = {offsetTarget->GetPositionY(), offsetTarget->GetPositionZ(), offsetTarget->GetPositionX()};
                float const point[] = {goal.y, goal.z, goal.x};
                float surface;
                if (query && query->getAttachedNavMesh() && botmove::OffsetSurface(*query, start, target, point, surface, toward == offsetTarget))
                    goal.z = surface;
            }
            Movement::PointsArray path;
            bool complete = true;
            float cost = 0.0f;
            ai::shareddamage::Choice shared;
            bool const sharing = ai::shareddamage::GetChoice(bot, shared)
                && std::hypot(goal.x - shared.slot.x, goal.y - shared.slot.y) <= 0.25f;
            if (sharing)
            {
                Unit* source = bot->GetPlayerbotAI()->GetUnit(shared.source);
                auto const hostiles = partypos::ScanHostiles(bot, 80.0f);
                if (!ai::shareddamage::Route(bot, source, goal, path, cost, hostiles)) return reject("shared-route");
            }
            bool const nativeObstacles = !sharing && botmove::UsesGroundObstacles(bot, hazards);
            auto recoverStart = [&]()
            {
                if (!allowRecovery || !RecoverGroundStart(bot, goal, hazards, pathAdmit)) return false;
                if (failure) *failure = "recovery-jump";
                if (sPlayerbotAIConfig.simMode && PlayerbotAI::PullAdmissionTraceEnabled())
                    sLog.outString("[RECOVERY-JUMP] guid=%u map=%u inst=%u from=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f",
                        bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), bot->GetPositionX(), bot->GetPositionY(),
                        bot->GetPositionZ(), goal.x, goal.y, goal.z);
                return true;
            };
            if (nativeObstacles)
            {
                G3D::Vector3 const start(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                if (!botmove::FindGroundRoute(bot, hazards, start, {goal.x, goal.y, goal.z}, path,
                    end == ai::spread::RouteEnd::Advance ? &complete : nullptr))
                    return recoverStart() || reject("hazard-route");
                if (!castavoid::RemainingPathSafe(bot, path, failure)) return false;
            }
            else if (!sharing && !ai::spread::Route(bot, goal, path, cost, routeTolerance, failure, end, &complete))
            {
                if (bot->GetMotionMaster()->RequestedBotMovementOwner() == MovementOwner::BossMechanic)
                    return recoverStart();
                // 击飞落点卡墙/无路径：先做短距脱困步，不要原地不动。
                if (allowRecovery && bot->movespline->Finalized() && UnstuckStep(bot, goal, toward, pathAdmit))
                {
                    if (failure) *failure = "unstuck-step";
                    return true;
                }
                return false;
            }
            if (!nativeObstacles && !botmove::RouteAroundHazards(bot, hazards, path)) return reject("hazard-route");
            G3D::Vector3 const destination = path.back();
            botmove::PathOptions options;
            options.admits = pathAdmit;
            options.face = face;
            options.failure = failure;
            options.complete = complete;
            options.backpedal = backpedal;
            options.continueEscape = end == ai::spread::RouteEnd::Advance;
            // Straight legs opt into the player direction protocol so observers see
            // strafe/backpedal instead of a forward slide; ExecutePath keeps bent
            // routes on the monster spline.
            options.playerMovement = true;
            if (nativeObstacles)
            {
                botmove::HazardRouteValidationScope validate(bot);
                if (!botmove::MoveAlongPath(bot, path, options)) return false;
            }
            else if (!botmove::MoveAlongPath(bot, path, options)) return false;
            saved.pointRouteSpline = bot->movespline->GetId();
            saved.pointRouteMap = bot->GetMapId(); saved.pointRouteInstance = bot->GetInstanceId();
            // Compare the next request before doing any terrain work.
            saved.pointRouteX = request.x; saved.pointRouteY = request.y; saved.pointRouteZ = request.z;
            saved.pointRouteBackpedal = backpedal; saved.pointRouteFace = facing;
            saved.pointRouteEnd = uint8(end); saved.pointRouteTarget = relative;
            saved.pointHazards.Remember(bot, hazards);
            if (sharing) ai::shareddamage::TrackRoute(bot, path);
            if (failure && (destination - G3D::Vector3(goal.x, goal.y, goal.z)).squaredLength()
                > routeTolerance * routeTolerance)
                *failure = "launched-projected";
            return true;
        }

        bool MoveToPoint(Player* bot, ai::spread::Point const& goal,
            std::function<bool(Movement::PointsArray const&)> const& pathAdmit,
            WorldObject* face, float routeTolerance, bool backpedal,
            char const** failure, ai::spread::RouteEnd end,
            Unit* toward, bool allowRecovery)
        {
            return PlanPointMove(bot, goal, pathAdmit, face, routeTolerance, backpedal,
                failure, end, toward, allowRecovery, nullptr);
        }

        // ===================================================================
        // 共享脚手架：所有 Boss 位置机制只写"参数 + 行为函数"。
        // 参数在 EncounterSpreadPolicy.h 的 PositionRules() 表里，行为函数在
        // mechanics:: 命名空间按 mechanic 分派；**不新增 per-boss 文件**。
        // ===================================================================
        namespace mechanics
        {
            inline bool TickSpawnAnchor(PlayerbotAI* ai, ai::spread::PositionRule const& rule)
            {
                Player* bot = ai->GetBot();
                if (!bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat() || !PlayerbotAI::IsTank(bot))
                    return false;

                auto& store = bot->GetMap()->GetObjectsStore();
                for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
                {
                    Creature* boss = it->second;
                    if (!boss || boss->GetEntry() != rule.entry || !boss->IsAlive() || boss->GetVictim() != bot)
                        continue;

                    ai::spread::Profile profile;
                    boss->GetRespawnCoord(profile.center.x, profile.center.y, profile.center.z, &profile.tankBearing);
                    ai::spread::Point seat = profile.center;
                    if (!boss->IsMoving() && bot->CanReachWithMeleeAttack(boss)
                        && ai::spread::Distance(ai::spread::At(boss), profile.center) <= profile.bossTolerance)
                        seat = ai::spread::At(bot);
                    else
                    {
                        float const reach = boss->GetCombinedCombatReach(bot);
                        seat.x += reach * std::cos(profile.tankBearing);
                        seat.y += reach * std::sin(profile.tankBearing);
                    }

                    // The pull and the tank's regular combat rotation share the tick.
                    static thread_local std::map<uint32, uint32> moveAt, logAt;
                    uint32 const guid = bot->GetGUIDLow();
                    DriveBossToPoint(ai, bot, boss, seat, profile, MovementOwner::BossMechanic, moveAt[guid], logAt[guid]);
                    return true;
                }
                return false;
            }
            // 每 bot 的机制状态（两状态机制共用；Maiden 的多人流程另用 Trip 表）。
            struct MechanicState
            {
                uint32 floorScanAt = 0;
                bool phase = false;     // 当前阶段（Murmur: boom_run）
                uint32 holdUntil = 0;   // 状态滞回截止
                uint32 moveAt = 0;      // 上次下发移动（re-path 节流）
                uint32 lastLogAt = 0;   // 日志节流
                // 机制槽位：Tick 只算点，执行统一交给 MoveToPartySlotAction。
                ai::spread::Point slot;
                bool slotValid = false;
                bool boom = false;
                bool deferTouch = false;
                bool returning = false;
                bool homeValid = false;
                ObjectGuid boss;
                uint32 map = 0, instance = 0;
                ai::spread::Point home;
                float target = 0.0f;
                float dist = 0.0f;
            };

            inline std::map<uint32, MechanicState>& States()
            {
                static std::map<uint32, MechanicState> states;
                return states;
            }

            inline std::mutex& Mutex()
            {
                static std::mutex mutex;
                return mutex;
            }

            // 唯一允许用于和常量比较的距离口径：中心距（DIST_CALC_NONE）。
            // Object::GetDistance(x,y,z,calc) 在该核心返回平方距离（见 Object::_IsWithinDist），
            // 所以这里开方；核心判定（Spell.h 音爆、boss_murmur.cpp 雷暴）用的就是中心距。
            inline float CenterDistance3d(WorldObject* a, WorldObject* b)
            {
                if (!a || !b) return 0.0f;
                return std::sqrt(a->GetDistance(b->GetPositionX(), b->GetPositionY(), b->GetPositionZ(), DIST_CALC_NONE));
            }

            enum class BandAction { Stay, MoveIn, MoveOut };

            inline BandAction DistanceBandAction(float dist, float target, float hysteresis)
            {
                if (dist < target - hysteresis) return BandAction::MoveOut;
                if (dist > target + hysteresis) return BandAction::MoveIn;
                return BandAction::Stay;
            }

            // 共享移动块：Route() 取 mmap 路线 → MoveSplineInit 发射。
            // Maiden 与 Murmur 都走这里，禁止直接 MovePoint 穿墙。
            inline bool MurmurDefersTouch(Player* bot)
            {
                if (!MurmurMayShareAuraHazard(bot)) return false;
                std::lock_guard<std::mutex> lock(Mutex());
                auto const it = States().find(bot->GetGUIDLow());
                return it != States().end() && it->second.deferTouch;
            }

            // Touch constrains the same evacuation route. Only an elected
            // Sonic Boom fallback may defer it when no timely joint route exists.
            inline bool MurmurAuraPathSafe(Player* bot, Movement::PointsArray const& path,
                bool allowDeferred = true)
            {
                if (!bot || bot->GetMapId() != 555 || !bot->GetGroup()) return true;
                if (path.size() < 2) return false;
                if (allowDeferred && MurmurDefersTouch(bot)) return true;
                aurahazard::Rule own;
                auto const& end = path.back();
                if (aurahazard::Active(bot, &own) && own.boss == 18708
                    && !hazard::AuraSeparationSafe(bot, own.aura, own.radius, own.margin,
                        end.x, end.y, end.z)) return false;
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* holder = ref->getSource();
                    aurahazard::Rule rule;
                    if (!holder || holder == bot || !holder->IsAlive() || !holder->IsInWorld()
                        || !holder->IsInMap(bot) || !aurahazard::Active(holder, &rule) || rule.boss != 18708) continue;
                    float const radius = rule.radius + bot->GetCombatReach() + rule.margin;
                    float const x = holder->GetPositionX(), y = holder->GetPositionY();
                    if (std::hypot(path.back().x - x, path.back().y - y) <= radius) return false;
                }
                return true;
            }

            bool MoveToPoint(Player* bot, ai::spread::Point const& goal,
                WorldObject* face, float routeTolerance, bool backpedal,
                char const** failure, ai::spread::RouteEnd end,
                Unit* toward)
            {
                // 已有调用方（圣女/祖阿曼）保留原有遭遇路径规则，移动本身走公共实现。
                return encounterposition::PlanPointMove(bot, goal, [bot](Movement::PointsArray const& path)
                {
                    return MurmurAuraPathSafe(bot, path) && janalai::FirewallPathSafe(bot, path)
                        && zuljin::EagleReturnSafe(bot, path);
                }, face, routeTolerance, backpedal, failure, end, toward, true, toward);
            }

            // 机制槽位点：沿"center→bot"径向取距 center = distance 的地面点。
            // 只算点、不下发移动（执行统一交给 MoveToPartySlotAction）。
            // allowShorter=true 时逐级缩短距离并做 Route dry-run，保证"跑不出去也跑多远算多远"。
            inline bool RadialPoint(Player* bot, WorldObject* center, float distance, bool allowShorter,
                ai::spread::Point& out, bool fullCircle = false,
                std::function<bool(ai::spread::Point const&)> const& admits = {}, float routeTolerance = 1.5f,
                bool deferAura = false, float maxPathLength = 0.0f)
            {
                if (!bot || !center) return false;
                float const bx = center->GetPositionX(), by = center->GetPositionY();
                float dx = bot->GetPositionX() - bx, dy = bot->GetPositionY() - by;
                float const len = std::hypot(dx, dy);
                if (len < 0.1f) { dx = 1.0f; dy = 0.0f; }
                dx /= (len < 0.1f ? 1.0f : len);
                dy /= (len < 0.1f ? 1.0f : len);
                float const baseAngle = std::atan2(dy, dx);

                int tries = 0;
                for (float dist = distance; dist > 0.5f && tries < 10; dist -= 2.0f, ++tries)
                {
                    bool found = false;
                    float bestCost = 0.0f;
                    for (int angleIndex = 0; angleIndex < (fullCircle ? 24 : 7); ++angleIndex)
                    {
                        float const offset = float((angleIndex + 1) / 2) * (float(M_PI) / 12.0f)
                            * (angleIndex % 2 ? 1.0f : -1.0f);
                        float const angle = baseAngle + offset;
                        ai::spread::Point p;
                        p.x = bx + dist * std::cos(angle);
                        p.y = by + dist * std::sin(angle);
                        p.z = bot->GetPositionZ();
                        bot->UpdateGroundPositionZ(p.x, p.y, p.z);
                        if (!partypos::SafeFromHazards(bot, p.x, p.y) || (admits && !admits(p)))
                            continue;
                        Movement::PointsArray path;
                        float cost = 0.0f;
                        if (!ai::spread::Route(bot, p, path, cost, routeTolerance))
                            continue;
                        if (admits)
                        {
                            auto const& end = path.back();
                            p = {end.x, end.y, end.z};
                            if (!admits(p) || !partypos::SafeFromHazards(bot, p.x, p.y)) continue;
                        }
                        if (maxPathLength > 0.0f && cost > maxPathLength) continue;
                        if (!deferAura && !MurmurAuraPathSafe(bot, path, false)) continue;
                        if (!found || cost < bestCost) { out = p; bestCost = cost; found = true; }
                        if (!fullCircle) return true;
                    }
                    if (found) return true;
                    if (!allowShorter)
                        break;
                }
                return false;
            }

            // 节流日志 helper。
            inline bool ThrottleLog(MechanicState& state, uint32 now, uint32 throttleMs)
            {
                if (state.lastLogAt && WorldTimer::getMSTimeDiff(state.lastLogAt, now) < throttleMs)
                    return false;
                state.lastLogAt = now;
                return true;
            }

            // ===============================================================
            // Maiden of Virtue（Karazhan 532 / 16457）：忏悔唤醒。
            // 参数只有身份（map/entry 来自 PositionRules 表），流程与日志语义
            // 与旧 per-boss 实现逐字等价。
            // ===============================================================
            uint32 constexpr MaidenRepentanceAura = 29511;

            // 忏悔期间身体被冻结：基础分散/站位修正不能再给它下发移动。
            inline bool MaidenBlocksBaseMovement(Player* bot)
            {
                return bot && bot->HasAura(MaidenRepentanceAura);
            }

            struct MaidenTrip
            {
                ObjectGuid boss, driver, healer;
                uint32 instance = 0, started = 0, moveAt = 0, pullLogAt = 0;
                bool phase = false, handled = false, returning = false, waiting = false;
                ai::spread::Point visit, home;
            };

            inline std::map<uint32, MaidenTrip>& MaidenTrips()
            {
                static std::map<uint32, MaidenTrip> trips;
                return trips;
            }

            // true = 本 tick 该成员的位置由本机制拥有（FSM 让开 Boss 机制与基础站位，
            // 但不消耗旋转 tick：仇恨/治疗循环继续跑）。
            inline bool OwnsMaidenTrip(Player* bot, Unit* maiden, MaidenTrip& trip)
            {
                if (maiden->GetVictim() != bot)
                {
                    if (trip.driver == bot->GetObjectGuid()
                        || bot->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic))
                    {
                        auto& route = ai::combatmovement::StateOf(bot);
                        ai::tankcarry::Stop(bot, route.bossCarry, MovementOwner::BossMechanic);
                        route.bossCarryWasMoving = false;
                        bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::BossMechanic);
                    }
                    return false;
                }
                if (trip.driver != bot->GetObjectGuid())
                {
                    ai::spread::Point home; ai::spread::Profile profile;
                    if (!ai::spread::Slot(bot, home, profile)) return false;
                    trip.driver = bot->GetObjectGuid(); trip.home = home;
                    trip.moveAt = 0; trip.pullLogAt = 0;
                }
                return true;
            }
            inline bool TickMaidenWake(PlayerbotAI* ai, ai::spread::PositionRule const& rule)
            {
                Player* bot = ai ? ai->GetBot() : nullptr;
                if (!ai || !bot || !bot->IsInWorld() || bot->GetMapId() != rule.mapId || !bot->GetGroup())
                    return false;
                Creature* maiden = encountertactics::FindCreature(bot, rule.entry, 80.0f);
                std::lock_guard<std::mutex> lock(Mutex());
                if (!maiden)
                {
                    MaidenTrips().erase(bot->GetGroup()->GetId());
                    return false;
                }
                MaidenTrip& trip = MaidenTrips()[bot->GetGroup()->GetId()];
                if (trip.boss != maiden->GetObjectGuid() || trip.instance != bot->GetInstanceId())
                {
                    trip = MaidenTrip();
                    trip.boss = maiden->GetObjectGuid();
                    trip.instance = bot->GetInstanceId();
                }
                bool sleeping = false;
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* p = ref->getSource();
                    if (p && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && p->HasAura(MaidenRepentanceAura))
                        sleeping = true;
                }
                if (sleeping && !trip.phase) trip.handled = false;
                trip.phase = sleeping;
                uint32 const now = WorldTimer::getMSTime();
                bool const tank = PlayerbotAI::IsTank(bot);
                if (tank && trip.healer.IsEmpty() && sleeping && !trip.handled && maiden->GetVictim() == bot)
                {
                    Player* selected = nullptr;
                    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* p = ref->getSource();
                        if (!p || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot)
                            || !PlayerbotAI::IsHeal(p) || p->getClass() == CLASS_PALADIN
                            || !p->HasAura(MaidenRepentanceAura))
                            continue;
                        if (!selected || bot->GetDistance(p) < bot->GetDistance(selected)
                            || (bot->GetDistance(p) == bot->GetDistance(selected) && p->GetGUIDLow() < selected->GetGUIDLow()))
                            selected = p;
                    }
                    ai::spread::Point home;
                    ai::spread::Profile profile;
                    if (selected && ai::spread::Slot(bot, home, profile))
                    {
                        trip.driver = bot->GetObjectGuid();
                        trip.healer = selected->GetObjectGuid();
                        trip.home = home;
                        trip.visit = ai::spread::At(selected);
                        trip.visit.footprint = bot->GetObjectBoundingRadius();
                        trip.started = now ? now : 1;
                        trip.moveAt = 0;
                        trip.handled = true;
                        trip.returning = false;
                        trip.waiting = false;
                        DEBUG_LOG("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=selected healer=%u class=%u x=%.3f y=%.3f z=%.3f homeX=%.3f homeY=%.3f homeZ=%.3f",
                            bot->GetGUIDLow(), bot->GetInstanceId(), selected->GetGUIDLow(), selected->getClass(),
                            trip.visit.x, trip.visit.y, trip.visit.z, home.x, home.y, home.z);
                    }
                }
                if (trip.healer.IsEmpty()) return false;
                if (!tank)
                {
                    if (!PlayerbotAI::IsHeal(bot)) return false;
                    if (bot->IsMoving()) ai->StopMoving();
                    return true;
                }
                if (!OwnsMaidenTrip(bot, maiden, trip)) return false;
                Unit* healer = ai->GetUnit(trip.healer);
                if (!trip.returning && (!healer || !healer->IsAlive() || !healer->IsInMap(bot)
                    || !healer->HasAura(MaidenRepentanceAura)))
                {
                    trip.returning = true;
                    trip.waiting = false;
                    trip.moveAt = 0;
                    DEBUG_LOG("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=awake-return healer=%u elapsed=%u alive=%u",
                        bot->GetGUIDLow(), bot->GetInstanceId(), trip.healer.GetCounter(),
                        WorldTimer::getMSTimeDiff(trip.started, now), uint32(healer && healer->IsAlive()));
                }
                if (trip.returning)
                {
                    ai::spread::Point seat;
                    ai::spread::Profile profile;
                    if (!ai::spread::Slot(bot, seat, profile)) return true;
                    if (!DriveBossToPoint(ai, bot, maiden, seat, profile, MovementOwner::BossMechanic,
                        trip.moveAt, trip.pullLogAt)) return true;
                    DEBUG_LOG("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=home healer=%u elapsed=%u",
                        bot->GetGUIDLow(), bot->GetInstanceId(), trip.healer.GetCounter(),
                        WorldTimer::getMSTimeDiff(trip.started, now));
                    trip.healer.Clear();
                    trip.driver.Clear();
                    trip.returning = false;
                    trip.waiting = false;
                    return false;
                }
                ai::spread::Point const& goal = trip.visit;
                if (ai::spread::Distance(ai::spread::At(bot), goal) <= 1.0f)
                {
                    if (bot->IsMoving()) ai->StopMoving();
                    if (!trip.waiting)
                    {
                        trip.waiting = true;
                        sLog.outError("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=waiting healer=%u bossRange=%.2f",
                            bot->GetGUIDLow(), bot->GetInstanceId(), trip.healer.GetCounter(),
                            healer ? maiden->GetDistance(healer) : 0.0f);
                    }
                    return true;
                }
                if (!ai->CanMove() || bot->IsNonMeleeSpellCasted(false, false, true)) return true;
                if (bot->IsMoving() && trip.moveAt && WorldTimer::getMSTimeDiff(trip.moveAt, now) < 1000) return true;
                if (!MoveToPoint(bot, goal, maiden, 1.0f))
                {
                    if (!trip.moveAt || WorldTimer::getMSTimeDiff(trip.moveAt, now) >= 1000)
                    {
                        trip.moveAt = now ? now : 1;
                        sLog.outError("[MAIDEN-TANK-WAKE] tank=%u inst=%u phase=route-blocked healer=%u returning=%u",
                            bot->GetGUIDLow(), bot->GetInstanceId(), trip.healer.GetCounter(), uint32(trip.returning));
                    }
                    return true;
                }
                trip.moveAt = now ? now : 1;
                return true;
            }

            // ===============================================================
            // Murmur（Shadow Labyrinth 555 / 18708）：两状态站位。
            //   状态 A inside_safe：全团贴内圈（雷暴 25 中心距常量 - 容差），
            //                       远程取 min(内圈, 自身射程)，近战取最大近战距离。
            //   状态 B boom_run  ：boss 读音爆（33923/38796）时全员径向跑出
            //                       音爆 DBC 半径（运行时读）+ 余量。
            // 所有距离一律 CenterDistance3d，与核心判定口径一致。
            // ===============================================================
            uint32 constexpr MurmurSoundWaveCasts[] = { 33923u, 38796u };
            uint32 constexpr MurmurSoundWaveDamage[] = { 33666u, 38795u };
            uint32 constexpr MurmurLogThrottleMs = 2000;

            inline float MurmurBoomRadius()
            {
                for (uint32 id : MurmurSoundWaveDamage)
                {
                    SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(id);
                    if (!info)
                        continue;
                    float const radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(info->EffectRadiusIndex[0]));
                    if (radius > 0.0f)
                        return radius;
                }
                return 34.0f; // 仅 DBC 缺失时的兜底（DBC 本值 34）
            }

            inline bool MurmurCastingBoom(Creature* boss)
            {
                if (!boss) return false;
                for (uint32 id : MurmurSoundWaveCasts)
                    if (partypos::LiveMechanicCast(boss, id))
                        return true;
                return false;
            }

            inline Creature* MurmurBoss(Player* bot)
            {
                if (!bot || !bot->IsAlive() || !bot->IsInWorld() || bot->GetMapId() != 555) return nullptr;
                auto engaged = [&](Unit* unit) -> Creature*
                {
                    return unit && unit->GetEntry() == 18708 && unit->IsCreature()
                        && partypos::EngagedByParty(bot, unit) ? static_cast<Creature*>(unit) : nullptr;
                };
                ObjectGuid previous;
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    auto const it = States().find(bot->GetGUIDLow());
                    if (it != States().end() && it->second.map == bot->GetMapId()
                        && it->second.instance == bot->GetInstanceId()) previous = it->second.boss;
                }
                if (!previous.IsEmpty())
                    if (Creature* boss = engaged(bot->GetMap()->GetCreature(previous))) return boss;
                if (Creature* boss = engaged(bot->GetVictim())) return boss;
                if (Group* group = bot->GetGroup())
                    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                        if (Player* member = ref->getSource(); member && member->IsInMap(bot))
                            if (Creature* boss = engaged(member->GetVictim())) return boss;
                Creature* selected = nullptr;
                for (Unit* unit : partypos::ScanHostiles(bot, 80.0f))
                    if (Creature* boss = engaged(unit); boss && (!selected || boss->GetGUIDLow() < selected->GetGUIDLow()))
                        selected = boss;
                return selected;
            }

            inline bool TickMurmurBand(PlayerbotAI* ai, ai::spread::PositionRule const& rule)
            {
                Player* bot = ai ? ai->GetBot() : nullptr;
                if (!ai || !bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap()
                    || bot->GetMapId() != rule.mapId)
                    return false;
                Creature* boss = MurmurBoss(bot);
                uint32 const botGuid = bot->GetGUIDLow();
                if (!boss)
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    States().erase(botGuid);
                    return false;
                }
                if (MaidenBlocksBaseMovement(bot) || !ai->CanMove())
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    return true;
                }
                uint32 const rawNow = WorldTimer::getMSTime();
                uint32 const now = rawNow ? rawNow : 1;
                bool const casting = MurmurCastingBoom(boss);
                MechanicState st;
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    st = States()[botGuid];
                    st.phase = casting;
                    st.holdUntil = 0;
                    st.boss = boss->GetObjectGuid();
                    st.map = bot->GetMapId();
                    st.instance = bot->GetInstanceId();
                    States()[botGuid] = st;
                }
                bool const boom = casting;

                bool const melee = PlayerbotAI::IsHeal(bot)
                    ? false
                    : (ai->IsMelee(bot) || PlayerbotAI::IsTank(bot));
                uint8 const role = PlayerbotAI::IsHeal(bot)
                    ? partypos::ROLE_HEALER
                    : (melee ? partypos::ROLE_MELEE : partypos::ROLE_RANGED);
                float const usable = partypos::UsableCombatCenterRange(bot, boss, role);
                float const innerTarget = rule.innerRadius - rule.innerMargin;
                // Melee reach is an exclusive upper bound, not a preferred seat.
                // 余量固定 1 码（站长口径），不要按百分比留。
                float const workingRange = melee ? std::max(0.0f, usable - 1.0f) : usable;
                float const insideTarget = workingRange > 0.0f ? std::min(innerTarget, workingRange) : innerTarget;
                // [2026-12-11] 音爆命中含双方 bounding radius：安全半径按体积计算
                float const target = boom ? ai::murmur::BoomEscapeRadius(bot, boss) : insideTarget;

                float const dist = CenterDistance3d(bot, boss);
                BandAction band = boom
                    ? (dist < target ? BandAction::MoveOut : BandAction::Stay)
                    : melee ? (bot->CanReachWithMeleeAttack(boss) ? BandAction::Stay : BandAction::MoveIn)
                    : DistanceBandAction(dist, target, rule.hysteresis);
                ai::spread::Point slot;
                slot.x = bot->GetPositionX();
                slot.y = bot->GetPositionY();
                slot.z = bot->GetPositionZ();
                bool slotValid = true;   // 槽位提供方在机制战斗中始终生效（避免阵型兜底抢位）
                bool slotReachable = (band == BandAction::Stay);
                bool deferTouch = false;
                // [2026-12-11] 站桩也用"全团共用方位角"：不在该方位角上就回位
                bool stationProvided = false;
                if (!boom && ai::murmur::StationPoint(bot, boss, target, slot.x, slot.y, slot.z))
                {
                    stationProvided = true;
                    slotReachable = true;
                    float const bearing = ai::murmur::GroupBearing(bot, boss);
                    float const mine = std::atan2(bot->GetPositionY() - boss->GetPositionY(),
                                                  bot->GetPositionX() - boss->GetPositionX());
                    float const err = std::fabs(std::remainder(mine - bearing, 2.f * float(M_PI)));
                    if (err > float(M_PI) / 15.0f && !bot->IsMoving())
                        band = BandAction::MoveIn;      // 方位角偏了（>12°）→ 回到共用方位角
                }
                // [2026-12-11] 被"摩摩尔之触"点名：跑到 Boss 对面、最远且不吃雷暴（24 码）
                bool touchTarget = false;
                if (!boom && ai::murmur::Touched(bot))
                {
                    // 坦克被点名：也要跑位，但只能跑到近战范围内（不脱手）
                    bool const tank = PlayerbotAI::IsTank(bot);
                    bool const found = tank
                        ? ai::murmur::TankTouchTarget(bot, boss, workingRange, slot.x, slot.y, slot.z)
                        : ai::murmur::TouchTarget(bot, boss, slot.x, slot.y, slot.z);
                    if (found)
                    {
                        touchTarget = true;
                        stationProvided = true;
                        slotReachable = true;
                        band = BandAction::MoveIn;
                    }
                }
                // 音爆：以 Boss 为极点做整圈方位角扫描，选"路程最短且能出圈"的方向
                bool const polarDodge = boom && ai::murmur::BoomDodgePoint(bot, boss, slot.x, slot.y, slot.z);
                if (polarDodge)
                    slotReachable = true;
                if (!slotReachable && !polarDodge && !stationProvided)
                {
                    // Match MoveToPartySlotAction's exact-route arrival tolerance.
                    float timelyLength = 0.0f;
                    if (boom)
                        for (uint32 id : MurmurSoundWaveCasts)
                            if (Spell* cast = partypos::LiveMechanicCast(boss, id))
                                timelyLength = std::max(0.001f, bot->GetSpeed(MOVE_RUN)
                                    * float(cast->GetCastedTime()) / 1000.0f);
                    slotReachable = RadialPoint(bot, boss, target, false, slot, boom, {}, 0.5f, false, timelyLength);
                    if (boom && !slotReachable)
                    {
                        // Touch may choose a direction, never veto evacuation.
                        slotReachable = RadialPoint(bot, boss, target, false, slot, true, {}, 0.5f, true);
                        deferTouch = slotReachable;
                    }
                }

                if (boom && band == BandAction::Stay)
                    bot->GetMotionMaster()->HoldBotPosition(MovementOwner::BossMechanic);
                char const* action = (slotReachable && band != BandAction::Stay)
                    ? (band == BandAction::MoveOut ? "move-out" : "move-in")
                    : "stay";
                bool emit = false;
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    MechanicState& s = States()[botGuid];
                    s.returning = !boom && (st.boom || st.returning) && band != BandAction::Stay;
                    s.boom = boom;
                    s.deferTouch = deferTouch;
                    s.boss = st.boss;
                    s.map = st.map;
                    s.instance = st.instance;
                    s.target = target;
                    s.dist = dist;
                    s.slot = slot;
                    s.slotValid = slotValid;
                    emit = ThrottleLog(s, now, MurmurLogThrottleMs);
                }
                if (emit)
                    sLog.outError("[MURMUR-POS] guid=%u state=%s dist=%.2f target=%.2f action=%s touch=%s",
                        botGuid, boom ? "boom_run" : (touchTarget ? "touch_run" : "inside_safe"),
                        dist, target, action, deferTouch ? "deferred" : "constrained");
                // 位置执行统一交给 MoveToPartySlotAction，机制层不再自己 Clear+Launch spline。
                return false;
            }

            inline float ExplosionRadius(uint32 spell)
            {
                SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(spell);
                float radius = 0;
                if (info)
                    for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                        radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(info->EffectRadiusIndex[i])));
                return radius;
            }

            inline void UpdateTankWall(Player* bot, Creature* boss, MechanicState& state, uint32 now)
            {
                using namespace ai::spread;
                Point const current = At(bot);
                if (!partypos::SafeFromHazards(bot, current.x, current.y))
                {
                    state.slotValid = false;
                    return;
                }
                if (state.slotValid && partypos::SafeFromHazards(bot, state.slot.x, state.slot.y)
                    && partypos::SlotHasLosTo(boss, bot, state.slot.x, state.slot.y, state.slot.z))
                {
                    if (partypos::ReachedPoint2d(bot, state.slot.x, state.slot.y, 0.5f)
                        && bot->IsWithinLOSInMap(boss, true)) return;
                    if (!bot->movespline->Finalized()
                        && (bot->movespline->FinalDestination() - G3D::Vector3(state.slot.x, state.slot.y, state.slot.z)).squaredLength() <= 0.25f)
                        return;
                }
                state.slotValid = false;
                if (!bot->CanReachWithMeleeAttack(boss)) return;
                if (state.moveAt && WorldTimer::getMSTimeDiff(state.moveAt, now) < 1000) return;
                state.moveAt = now ? now : 1;
                state.slotValid = partypos::FindTankWallPoint(bot, boss,
                    state.slot.x, state.slot.y, state.slot.z);
                if (ThrottleLog(state, now, 3000))
                    sLog.outError("[PRINCE-WALL] guid=%u inst=%u found=%u goal=(%.3f,%.3f,%.3f) bossDist=%.2f",
                        bot->GetGUIDLow(), bot->GetInstanceId(), uint32(state.slotValid),
                        state.slot.x, state.slot.y, state.slot.z, CenterDistance3d(bot, boss));
            }

            // Resolve the party's active explosion band through the shared bounded
            // query. Its working range covers either room and never scans the map.
            inline Creature* ExplosionBandBoss(Player* bot)
            {
                if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()
                    || bot->GetMapId() != 532 || !bot->GetMap()) return nullptr;
                Creature* aran = encountertactics::FindCreature(bot, 16524, 120.0f);
                return aran ? aran : encountertactics::FindCreature(bot, 15690, 120.0f);
            }

            inline void TickExplosionBand(PlayerbotAI* ai)
            {
                Player* bot = ai ? ai->GetBot() : nullptr;
                if (!bot || !bot->IsAlive() || !bot->IsInWorld() || bot->GetMapId() != 532) return;
                Creature* boss = ExplosionBandBoss(bot);
                uint32 const guid = bot->GetGUIDLow();
                if (!boss)
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    States().erase(guid);
                    return;
                }
                size_t combatCount=0;
                auto const* combat=ai::spread::CombatRules(combatCount);
                for (size_t i=0;i<combatCount;++i)
                    if (combat[i].mapId==bot->GetMapId() && combat[i].entry==boss->GetEntry()
                        && combat[i].backlineEscapeSpell)
                    {
                        // This encounter uses its shared backline destination,
                        // not a separate radial escape/return slot.
                        std::lock_guard<std::mutex> lock(Mutex());
                        States().erase(guid);
                        return;
                    }
                uint32 const entry = boss->GetEntry();
                uint32 const spell = entry == 16524 ? 29973 : 30852;
                uint32 const now = WorldTimer::getMSTime();
                MechanicState st;
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    st = States()[guid];
                }
                if (st.boss != boss->GetObjectGuid() || st.map != bot->GetMapId()
                    || st.instance != bot->GetInstanceId())
                {
                    st = MechanicState{};
                    st.boss = boss->GetObjectGuid(); st.map = bot->GetMapId(); st.instance = bot->GetInstanceId();
                }
                bool const prince = entry == 15690;
                if (prince)
                {
                    // A nova slot can consume the update before TickSurvival registers
                    // the floor. Refresh at the hazard cache cadence, not per slot query.
                    if (!st.floorScanAt || WorldTimer::getMSTimeDiff(st.floorScanAt, now) >= 1000)
                    {
                        HostileAoeValue::RegisterHostileAoeHazards(ai, true);
                        st.floorScanAt = now;
                    }
                    if (!partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
                    {
                        // Never reserve a wait/return point in fire. The common
                        // escape owns movement until the bot has safe footing.
                        st.slotValid = st.returning = st.homeValid = false;
                        std::lock_guard<std::mutex> lock(Mutex());
                        States()[guid] = st;
                        return;
                    }
                }
                bool const enfeebled = prince && bot->HasAura(30843);
                Player* tank = prince ? dynamic_cast<Player*>(boss->GetVictim()) : nullptr;
                if (tank && !PlayerbotAI::IsTank(tank)) tank = nullptr;
                if (tank == bot && !enfeebled)
                {
                    st.boom = false;
                    st.returning = false;
                    UpdateTankWall(bot, boss, st, now);
                    std::lock_guard<std::mutex> lock(Mutex());
                    States()[guid] = st;
                    return;
                }
                float const radius = ExplosionRadius(spell);
                if (radius <= 0) return; // A missing DBC is not a guessed safe circle.
                float const safe = radius + 3.0f;
                float const dist = CenterDistance3d(bot, boss);
                bool const casting = partypos::LiveMechanicCast(boss, spell);
                bool active = casting || enfeebled;
                ai::spread::Point escape = ai::spread::At(bot);
                uint32 remaining = 0;
                CreatureAI* script = dynamic_cast<CreatureAI*>(boss->AI());
                bool const forecast = entry == 15690 && script
                    && script->GetSpellCastForecast(spell, remaining);
                bool const reachable = dist >= safe || (!(active || forecast))
                    || RadialPoint(bot, boss, safe, false, escape, prince);
                if (!active && forecast)
                {
                    Movement::PointsArray route;
                    float length = 0;
                    bool const routed = dist >= safe || (reachable && ai::spread::Route(bot, escape, route, length, 1.5f));
                    active = !routed || ai::explosion::DepartureDue(remaining, length, bot->GetSpeed(MOVE_RUN), 1500);
                }
                // Latch an early departure until the native timer advances to a
                // new scheduled cast, or this cast is observed then completes.
                if (entry == 15690 && st.boom && !st.phase && forecast && remaining <= st.holdUntil)
                    active = true;
                bool const healer = PlayerbotAI::IsHeal(bot);
                bool const backline = prince && !PlayerbotAI::IsTank(bot) && (healer || ai->IsRanged(bot));
                if (backline && !active)
                {
                    Unit* anchor = healer ? boss->GetVictim() : boss;
                    if (anchor && anchor->IsAlive())
                    {
                        uint8 const role = healer ? partypos::ROLE_HEALER : partypos::ROLE_RANGED;
                        float const range = healer ? std::min(partypos::UsableCombatRange(bot, anchor, role, false),
                            ai::dpsfsm::HealingTargetRange(bot))
                            : partypos::RangedRotationRange(bot, 30.0f);
                        bool const tankLeading = tank && !tank->movespline->Finalized()
                            && (tank->GetMotionMaster()->OwnsBotMovement(MovementOwner::BossMechanic)
                                || tank->GetMotionMaster()->OwnsBotMovement(MovementOwner::Escape));
                        G3D::Vector3 heading(0, 0, 0);
                        if (tankLeading)
                        {
                            auto const& spline = tank->movespline->_Spline();
                            int32 const next = std::min(tank->movespline->GetRawPathIndex() + 1, spline.last());
                            heading = spline.getPoint(next)
                                - G3D::Vector3(tank->GetPositionX(), tank->GetPositionY(), tank->GetPositionZ());
                        }
                        auto const canWork = [&](ai::spread::Point const& point)
                        {
                            if (tankLeading && (point.x - tank->GetPositionX()) * heading.x
                                + (point.y - tank->GetPositionY()) * heading.y > 0.0f) return false;
                            float const reach = range + bot->GetCombatReach() + anchor->GetCombatReach();
                            float const distSq = anchor->GetDistance(point.x, point.y, point.z, DIST_CALC_NONE);
                            return (healer ? distSq < reach * reach : distSq <= reach * reach)
                                && partypos::SlotHasLosTo(anchor, bot, point.x, point.y, point.z);
                        };
                        auto const here = ai::spread::At(bot);
                        st.slot = here;
                        bool const safeHere = partypos::SafeFromHazards(bot, here.x, here.y);
                        float const preferred = std::max(safe, range - 0.75f);
                        st.slotValid = (dist >= radius + 1.0f && canWork(here) && safeHere)
                            || RadialPoint(bot, boss, preferred, true, st.slot, true,
                                [&](ai::spread::Point const& point)
                                {
                                    return ai::spread::Distance(point, ai::spread::At(boss)) >= radius + 1.0f
                                        && canWork(point);
                                })
                            || RadialPoint(bot, boss, radius + 1.0f, false, st.slot, true, canWork)
                            || (canWork(here) && safeHere)
                            || RadialPoint(bot, boss, std::min(preferred, range), true, st.slot, true, canWork);
                        // Do not send ordinary chase through an infernal when no working point is reachable.
                        if (!st.slotValid && safeHere)
                            st.slotValid = true;
                        if (healer && !canWork(here) && ThrottleLog(st, now, 5000))
                        {
                            sLog.outError("[PRINCE-HEAL-POS] healer=%u tank=%u dist=%.2f range=%.2f inRange=%u los=%u slotWorking=%u safeHere=%u",
                                guid, anchor->GetGUIDLow(), bot->GetDistance(anchor), range,
                                uint32(bot->IsWithinDistInMap(anchor, ai::dpsfsm::HealingTargetRange(bot))),
                                uint32(bot->IsWithinLOSInMap(anchor, true)), uint32(canWork(st.slot)), uint32(safeHere));
                        }
                        st.boom = false;
                        st.returning = false;
                        std::lock_guard<std::mutex> lock(Mutex());
                        States()[guid] = st;
                        return;
                    }
                }
                if (prince && !active && !PlayerbotAI::IsTank(bot) && !healer && !backline
                    && partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
                {
                    Unit* target = bot->GetVictim();
                    if (!target || !target->IsAlive() || !target->IsInMap(bot) || !partypos::EngagedByParty(bot, target))
                        target = boss;
                    auto const here = ai::spread::At(bot);
                    if (!bot->CanReachWithMeleeAttack(target) || !bot->IsWithinLOSInMap(target, true))
                    {
                        float const reach = bot->GetCombinedCombatReach(target, true);
                        st.slot = here;
                        st.slotValid = true;
                        partypos::FindNearestCombatPosition(bot, target, 0.0f, std::max(0.5f, reach - 0.25f),
                            st.slot.x, st.slot.y, st.slot.z, false, true);
                        st.boom = false;
                        st.returning = false;
                        std::lock_guard<std::mutex> lock(Mutex());
                        States()[guid] = st;
                        return;
                    }
                }

                st.holdUntil = remaining;
                st.phase = casting;
                if (active && !st.boom)
                    st.returning = st.homeValid;
                if (!active && !st.returning)
                {
                    st.home = ai::spread::At(bot);
                    st.homeValid = true;
                }
                st.boom = active;
                auto const step = ai::explosion::Decide(active, st.returning, dist, safe);
                st.slotValid = step != ai::explosion::Step::Normal;
                if (step == ai::explosion::Step::Return)
                {
                    st.slot = st.home;
                    if ((prince && !partypos::SafeFromHazards(bot, st.home.x, st.home.y))
                        || ai::spread::Distance(ai::spread::At(bot), st.home) <= 0.75f)
                    { st.returning = false; st.slotValid = false; }
                }
                else if (active)
                    st.slot = (step == ai::explosion::Step::Escape && reachable) ? escape : ai::spread::At(bot);
                if (active && (step == ai::explosion::Step::WaitOutside || !reachable)
                    && (!prince || partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY())))
                    bot->GetMotionMaster()->HoldBotPosition(MovementOwner::BossMechanic);
                st.target = safe; st.dist = dist;
                bool const log = ThrottleLog(st, now, 2000);
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    States()[guid] = st;
                }
                if (log && st.slotValid)
                    sLog.outError("[EXPLOSION-POS] guid=%u inst=%u boss=%u spell=%u cast=%u forecast=%u dueMs=%u step=%u dist=%.2f safe=%.2f reachable=%u",
                        guid, bot->GetInstanceId(), entry, spell, uint32(casting), uint32(forecast), remaining,
                        uint32(step), dist, safe, uint32(reachable));
            }

            // ---- 机制槽位提供方（partypos::SlotFor 的优先级 2）------------------
            bool MurmurActive(Player* bot)
            {
                if (!bot) return false;
                std::lock_guard<std::mutex> lock(Mutex());
                auto it = States().find(bot->GetGUIDLow());
                if (it == States().end() || !it->second.slotValid || !bot->IsAlive() || !bot->IsInWorld()) return false;
                if (!it->second.boss.IsEmpty())
                {
                    if (it->second.map != bot->GetMapId() || it->second.instance != bot->GetInstanceId()) return false;
                    Creature* boss = bot->GetMap()->GetCreature(it->second.boss);
                    return boss && boss->IsAlive() && boss->IsInCombat();
                }
                return bot->GetMapId() == 555;
            }

            inline bool MurmurSlot(Player* bot, partypos::Slot& out)
            {
                if (!bot) return false;
                ai::spread::Point point;
                {
                    std::lock_guard<std::mutex> lock(Mutex());
                    auto it = States().find(bot->GetGUIDLow());
                    if (it == States().end() || !it->second.slotValid)
                        return false;
                    point = it->second.slot;
                }
                out.guid = bot->GetGUIDLow();
                out.role = PlayerbotAI::IsHeal(bot)
                    ? partypos::ROLE_HEALER
                    : ((PlayerbotAI::IsTank(bot)
                        || (bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsMelee(bot)))
                        ? partypos::ROLE_MELEE : partypos::ROLE_RANGED);
                out.x = point.x;
                out.y = point.y;
                out.z = point.z;
                return true;
            }

            inline bool DoorBacklineSlot(Player* bot, partypos::Slot& out, bool escapeOnly=false);

            // A ground spell may be sidestepped only while remaining in the
            // encounter target's melee reach. Failure leaves target selection
            // free to attack that target instead of chasing an add through it.
            inline bool MeleeGroundSlot(Player* bot, partypos::Slot& out, bool* affected=nullptr)
            {
                if (affected) *affected = false;
                PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
                if (!ai || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap()
                    || PlayerbotAI::IsHeal(bot) || (!PlayerbotAI::IsTank(bot) && !ai->IsMelee(bot))) return false;
                auto* objects = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("nearest dynamic objects no los");
                if (!objects) return false;
                size_t count = 0;
                auto const* rules = ai::spread::CombatRules(count);
                for (size_t i = 0; i < count; ++i)
                {
                    auto const& rule = rules[i];
                    if (rule.mapId != bot->GetMapId() || !rule.meleeGroundSpell) continue;
                    auto& store = bot->GetMap()->GetObjectsStore();
                    for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
                    {
                        Creature* boss = it->second;
                        if (!boss || boss->GetEntry() != rule.entry || !partypos::EngagedByParty(bot, boss)) continue;
                        struct Circle { float x, y, z, radius; };
                        std::vector<Circle> circles;
                        for (ObjectGuid const& guid : objects->Get())
                        {
                            DynamicObject* ground = bot->GetMap()->GetDynamicObject(guid);
                            if (!ground || !ground->IsInWorld() || ground->GetMap() != bot->GetMap()
                                || ground->GetSpellId() != rule.meleeGroundSpell || !ground->GetDuration()) continue;
                            float const radius = ground->GetRadius() + bot->GetCombatReach();
                            if (!(radius > 0.0f) || !std::isfinite(radius)
                                || !std::isfinite(ground->GetPositionX()) || !std::isfinite(ground->GetPositionY())
                                || !std::isfinite(ground->GetPositionZ())) continue;
                            circles.push_back({ground->GetPositionX(), ground->GetPositionY(), ground->GetPositionZ(), radius});
                        }
                        // PersistentAreaAura uses 3D combat-reach distance. The
                        // same sphere test keeps other floors out of this plan.
                        auto safe = [&](ai::spread::Point const& point)
                        {
                            for (Circle const& circle : circles)
                            {
                                float const dx = point.x - circle.x, dy = point.y - circle.y, dz = point.z - circle.z;
                                if (dx * dx + dy * dy + dz * dz <= circle.radius * circle.radius) return false;
                            }
                            return true;
                        };
                        ai::spread::Point const current = ai::spread::At(bot);
                        if (safe(current)) continue;
                        if (affected) *affected = true;
                        float const reach = bot->GetCombinedCombatReach(boss, true);
                        float const reachSq = reach * reach;
                        auto inMelee = [&](ai::spread::Point const& point)
                        {
                            float const dx = point.x - boss->GetPositionX(), dy = point.y - boss->GetPositionY();
                            float const dz = point.z - boss->GetPositionZ();
                            return std::isfinite(point.z) && dx * dx + dy * dy + dz * dz < reachSq;
                        };
                        if (!(reach > 0.0f) || !inMelee(current)) return false;
                        out.guid = bot->GetGUIDLow();
                        out.role = partypos::RoleOf(bot, boss);
                        out.x = current.x; out.y = current.y; out.z = current.z;
                        std::vector<ai::spread::Point> candidates;
                        float const bearing = std::atan2(current.y - boss->GetPositionY(), current.x - boss->GetPositionX());
                        for (uint32 direction = 0; direction < 16; ++direction)
                        {
                            float const angle = bearing + float(direction) * float(M_PI) / 8.0f;
                            ai::spread::Point point;
                            point.x = boss->GetPositionX() + reach * 0.9f * std::cos(angle);
                            point.y = boss->GetPositionY() + reach * 0.9f * std::sin(angle);
                            point.z = boss->GetPositionZ();
                            if (!partypos::TerrainOK(bot->GetMap(), boss->GetPositionZ(), point.x, point.y, point.z)
                                || !inMelee(point) || !safe(point)
                                || !partypos::SlotHasLosTo(boss, bot, point.x, point.y, point.z)) continue;
                            candidates.push_back(point);
                        }
                        std::sort(candidates.begin(), candidates.end(), [&](ai::spread::Point const& a, ai::spread::Point const& b)
                        { return ai::spread::Distance(current, a) < ai::spread::Distance(current, b); });
                        for (ai::spread::Point const& point : candidates)
                        {
                            Movement::PointsArray path;
                            float length = 0.0f;
                            if (!ai::spread::Route(bot, point, path, length, 0.5f)) continue;
                            bool withinReach = true;
                            for (auto const& node : path)
                            {
                                ai::spread::Point routePoint;
                                routePoint.x = node.x; routePoint.y = node.y; routePoint.z = node.z;
                                if (!inMelee(routePoint)) { withinReach = false; break; }
                            }
                            if (!withinReach) continue;
                            ai::spread::Point end;
                            end.x = path.back().x; end.y = path.back().y; end.z = path.back().z;
                            if (!safe(end)) continue;
                            out.x = end.x; out.y = end.y; out.z = end.z;
                            return true;
                        }
                        // No admissible sidestep: keep swinging from the current
                        // melee position. The caller observes affected=true.
                        return true;
                    }
                }
                return false;
            }

            // Emergency movement may interrupt casting; routine adjustments do not.
            inline bool MurmurMayMoveWhileCasting(Player* bot)
            {
                if (!bot) return false;
                partypos::Slot slot;
                if (DoorBacklineSlot(bot,slot,true)) return true;
                if (MeleeGroundSlot(bot,slot)) return true;
                std::lock_guard<std::mutex> lock(Mutex());
                auto it = States().find(bot->GetGUIDLow());
                return it != States().end() && (it->second.boom || it->second.returning);
            }

            inline bool PrincePositionActive(Player* bot)
            {
                if (!MurmurActive(bot) || bot->GetMapId() != 532) return false;
                std::lock_guard<std::mutex> lock(Mutex());
                auto it = States().find(bot->GetGUIDLow());
                if (it == States().end()) return false;
                Creature* boss = bot->GetMap()->GetCreature(it->second.boss);
                return boss && boss->GetEntry() == 15690;
            }

            Unit* PrinceTankWallTarget(Player* bot)
            {
                if (!bot || bot->GetMapId() != 532 || !PlayerbotAI::IsTank(bot)) return nullptr;
                std::lock_guard<std::mutex> lock(Mutex());
                auto it = States().find(bot->GetGUIDLow());
                if (it == States().end() || !it->second.slotValid || it->second.boom
                    || it->second.map != bot->GetMapId() || it->second.instance != bot->GetInstanceId())
                    return nullptr;
                Creature* boss = bot->GetMap()->GetCreature(it->second.boss);
                return boss && boss->GetEntry() == 15690 && boss->GetVictim() == bot ? boss : nullptr;
            }

            inline bool DoorBacklineSlot(Player* bot, partypos::Slot& out, bool escapeOnly)
            {
                PlayerbotAI* ai = bot ? bot->GetPlayerbotAI() : nullptr;
                if (!ai || !bot->IsAlive() || !bot->IsInWorld() || !bot->GetMap()) return false;
                size_t count = 0;
                auto const* rules = ai::spread::CombatRules(count);
                for (size_t i = 0; i < count; ++i)
                {
                    auto const& rule = rules[i];
                    if (rule.mapId != bot->GetMapId() || !rule.backline) continue;
                    auto& store = bot->GetMap()->GetObjectsStore();
                    for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
                    {
                        Creature* boss = it->second;
                        if (!boss || boss->GetEntry() != rule.entry || !partypos::EngagedByParty(bot, boss)) continue;
                        bool const escape=rule.backlineEscapeSpell
                            && partypos::LiveMechanicCast(boss,rule.backlineEscapeSpell);
                        bool const backline = PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot);
                        if ((escapeOnly && !escape) || (!backline && !escape)) continue;
                        out.guid = bot->GetGUIDLow();
                        out.role = partypos::RoleOf(bot,boss);
                        out.x = rule.backline->x;
                        out.y = rule.backline->y;
                        out.z = rule.backline->z;
                        return true;
                    }
                }
                return false;
            }


            bool SlotMovementHeld(Player* bot)
            {
                return bot->HasAura(29768);
            }

            SlotContext::SlotContext(Player* bot) : fight(FindZulAmanFight(bot))
            {
                bool const akilzon = fight.boss && fight.boss->GetEntry() == NPC_AKILZON;
                stormTarget = akilzon ? AkilzonStormTarget(fight.boss) : nullptr;
                storm = stormTarget || (akilzon && fight.instance->HasAkilzonRain());
                murmur = bot->GetMapId() == 555 && MurmurActive(bot);
            }

            bool SlotContext::StormSlot(Player* bot, partypos::Slot& slot, char const** reason) const
            {
                return ZulAmanSlot(bot, fight, slot, reason);
            }

            // Bear is removed on the run to center, before the spirit drain.
            inline bool ZuljinApproachingEagle(Creature* boss)
            {
                float const hp = boss->GetHealthPercent();
                return hp < 60.0f && hp >= 40.0f && !boss->HasAura(zuljin::BearForm)
                    && !boss->HasAura(zuljin::EagleForm);
            }

            ZulAmanFight FindZulAmanFight(Player* bot)
            {
                if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->GetGroup()
                    || bot->GetMapId() != 568)
                    return {};
                auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
                if (!instance) return {};
                if (Creature* boss = malacrass::ActiveBoss(bot)) return {instance, boss};
                constexpr std::pair<uint32, uint32> encounters[] = {
                    { NPC_AKILZON, TYPE_AKILZON }, { NPC_NALORAKK, TYPE_NALORAKK },
                    { NPC_JANALAI, TYPE_JANALAI }, { NPC_HALAZZI, TYPE_HALAZZI },
                    { NPC_ZULJIN, TYPE_ZULJIN },
                };
                for (auto const& [entry, type] : encounters)
                {
                    if (!bot->IsInCombat() && entry != NPC_JANALAI) continue;
                    if (instance->GetData(type) != IN_PROGRESS) continue;
                    Creature* boss = instance->GetSingleCreatureFromStorage(entry, true);
                    // Split Halazzi uses the same encounter with a different creature entry.
                    if (entry == NPC_HALAZZI && boss && boss->GetEntry() != NPC_HALAZZI) continue;
                    if (entry == NPC_ZULJIN && boss
                        && (boss->HasAura(zuljin::EagleForm) || ZuljinApproachingEagle(boss))
                        && zuljin::ActiveBoss(bot) == boss) return {instance, boss};
                    if (partypos::EngagedByParty(bot, boss) && bot->GetDistance(boss) < 65.0f)
                        return { instance, boss };
                }
                return {};
            }

            inline std::vector<Player*> ZulAmanMembers(Player* bot)
            {
                Group* group = bot->GetGroup();
                std::vector<Player*> members;
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* member = ref->getSource();
                    if (member && member->IsInWorld() && member->IsAlive() && member->IsInMap(bot))
                        members.push_back(member);
                }
                std::sort(members.begin(), members.end(), [group](Player* lhs, Player* rhs)
                {
                    bool const lhsLeader = group->IsLeader(lhs->GetObjectGuid());
                    bool const rhsLeader = group->IsLeader(rhs->GetObjectGuid());
                    if (lhsLeader != rhsLeader) return lhsLeader;
                    return lhs->GetGUIDLow() < rhs->GetGUIDLow();
                });
                return members;
            }

            inline bool ActiveBearCharge(instance_zulaman::BearCharge const& charge)
            {
                return charge.path.size() >= 2
                    && WorldTimer::getMSTimeDiff(charge.started, WorldTimer::getMSTime()) <= charge.duration + 1000;
            }

            inline bool ZulAmanGround(Player* bot, Creature* boss, float x, float y, float z, partypos::Slot& out)
            {
                if ((boss->GetEntry() == NPC_AKILZON && x < 336.259f)
                    || (boss->GetEntry() == NPC_NALORAKK && y > 1378.009f)
                    || (boss->GetEntry() == NPC_JANALAI && !janalai::FirewallPointSafe(bot, x, y))
                    || (boss->GetEntry() == NPC_HALAZZI && (x < 307.0f || y < 1055.0f)))
                    return false;
                bot->UpdateGroundPositionZ(x, y, z);
                out.guid = bot->GetGUIDLow();
                out.role = partypos::RoleOf(bot, boss);
                out.x = x;
                out.y = y;
                out.z = z;
                return true;
            }

            struct ZuljinEaglePlan
            {
                ObjectGuid boss;
                uint32 wave = 0;
                std::map<uint32, partypos::Slot> slots;
            };

            inline float ZuljinEagleRange(Player* member, Creature* boss)
            {
                PlayerbotAI* ai = member->GetPlayerbotAI();
                if (!ai) return 0;
                float maximum = 0, dotRange = 0;
                for (SpellEntry const* spell : zuljin::EagleDamageSpells(member, boss, false))
                {
                    float range = 0;
                    if (!ai->GetSpellRange(spell->SpellName[0], &range, nullptr, boss) || range <= 0) continue;
                    maximum = std::max(maximum, range);
                    // Keep the complete learned DoT set in range. A longer
                    // wand shot must not park the caster beyond every DoT.
                    if (zuljin::PeriodicOffense(spell) && !IsChanneledSpell(spell))
                        dotRange = dotRange ? std::min(dotRange, range) : range;
                }
                if (!maximum && member->getClass() == CLASS_SHAMAN)
                {
                    ai->GetSpellRange("healing wave", &maximum);
                    maximum *= 0.6f;
                }
                return std::max(0.0f, (dotRange ? dotRange : maximum) - 0.75f);
            }

            inline float ZuljinEagleKnockbackRoom(Player* member, Creature* boss)
            {
                float const room = KnockbackDistance(member, boss, sSpellTemplate.LookupEntry<SpellEntry>(zuljin::VortexDamage));
                return room > 0.0f ? room + 1.0f : 0.0f;
            }

            inline bool ZuljinEagleRoom(Player* member, partypos::Slot const& slot, float room)
            {
                if (!std::isfinite(room) || room <= 0.0f) return false;
                Map* map = member->GetMap();
                auto const body = Movement::GetMovementBodySize(*member);
                float const radius = 0.5f * std::min(body.width, body.height);
                auto const floor = Movement::FindKnockbackSupport({slot.x, slot.y, slot.z, false}, slot.z, body.height,
                    [map](float x, float y, float z, float& endX, float& endY, float& endZ)
                    { return map->GetHitPosition(x, y, z, endX, endY, endZ, 0.0f); });
                if (!floor) return false;
                // A reachable seat at a wall or a concave corner can trap a
                // knocked-back player inside the next cyclone pulse.
                for (uint32 i = 0; i < 32; ++i)
                {
                    float const angle = float(i) * float(M_PI) / 16;
                    if (map->SweepCapsule({{slot.x, slot.y, *floor + radius + 0.05f},
                        {slot.x, slot.y, *floor + body.height - radius + 0.05f},
                        {room * std::cos(angle), room * std::sin(angle), 0}, radius}) < 1.0f)
                        return false;
                }
                return true;
            }

            inline bool ZuljinLynxSlot(Player* bot, Creature* boss, partypos::Slot& out)
            {
                // Yield to casts and danger avoidance, and release as soon as covered.
                uint8 const role = partypos::RoleOf(bot, boss);
                if ((role != partypos::ROLE_RANGED && role != partypos::ROLE_MID && role != partypos::ROLE_HEALER)
                    || bot->IsNonMeleeSpellCasted(false, false, true)
                    || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY())) return false;

                if (role == partypos::ROLE_HEALER)
                {
                    // Bring a stranded bridge healer back toward the platform, never chase the lynx's victim.
                    auto const& entry = zuljin::EagleEntries[2];
                    auto& motion = *bot->GetMotionMaster();
                    if (bot->GetPositionY() >= entry.y || bot->GetPositionX() < zuljin::EagleEntries[1].x
                        || bot->GetPositionX() > zuljin::EagleEntries[0].x
                        || motion.OwnsBotMovement(MovementOwner::Escape)
                        || motion.OwnsBotMovement(MovementOwner::MeleeEscape)
                        || motion.OwnsBotMovement(MovementOwner::CastAvoidance)) return false;

                    partypos::Slot home;
                    if (!ZulAmanGround(bot, boss, entry.x, 705.0f, boss->GetPositionZ(), home)
                        || !partypos::SafeFromHazards(bot, home.x, home.y)) return false;
                    float const range = std::min(ai::dpsfsm::HealingTargetRange(bot),
                        partypos::UsableCombatRange(bot, boss, role, false));
                    for (Player* member : ZulAmanMembers(bot))
                    {
                        if (member == bot || member->IsGameMaster() || member->GetPositionY() < entry.y) continue;
                        if (bot->IsWithinDistInMap(member, range) && bot->IsWithinLOSInMap(member, true)) continue;
                        if (ai::spread::Distance({home.x, home.y, home.z}, ai::spread::At(member)) >= range
                            || !partypos::SlotHasLosTo(member, bot, home.x, home.y, home.z)) continue;
                        out = home;
                        return true;
                    }
                    return false;
                }

                // An eagle kiter may still have a clear shot from beyond every healer.
                std::vector<std::pair<Player*, float>> healers;
                // A low-mana healer can be in range but unable to cover successive rushes.
                // Keep the original coverage rule when the entire healing team is low.
                bool hasMana = false;
                for (Player* member : ZulAmanMembers(bot))
                {
                    if (member->IsGameMaster() || partypos::RoleOf(member, boss) != partypos::ROLE_HEALER) continue;
                    if (member->GetPowerPercent(POWER_MANA) >= sPlayerbotAIConfig.lowMana)
                    {
                        if (!hasMana) healers.clear();
                        hasMana = true;
                    }
                    else if (hasMana) continue;
                    float const range = std::min(ai::dpsfsm::HealingTargetRange(member),
                        partypos::UsableCombatRange(member, bot, partypos::ROLE_HEALER, false));
                    healers.emplace_back(member, range);
                }
                for (auto const& [healer, range] : healers)
                    if (healer->IsWithinDistInMap(bot, range) && healer->IsWithinLOSInMap(bot, true)) return false;
                if (healers.empty()) return false;

                float const maximum = partypos::UsableCombatCenterRange(bot, boss, role);
                float const minimum = bot->getClass() == CLASS_HUNTER
                    ? partypos::HunterMinimumShotCenterRange(bot, boss) : 0.0f;
                ai::spread::Point slot;
                auto usable = [&](ai::spread::Point const& point)
                {
                    float const distance = ai::spread::Distance(point, ai::spread::At(boss));
                    if (distance < minimum || distance > maximum || zuljin::AtFireGateCenter(point.x, point.y)
                        || !partypos::SlotHasLosTo(boss, bot, point.x, point.y, point.z)) return false;
                    for (auto const& [healer, range] : healers)
                        if (ai::spread::Distance(point, ai::spread::At(healer)) < range
                            && partypos::SlotHasLosTo(healer, bot, point.x, point.y, point.z)) return true;
                    return false;
                };
                // Stay on the ranged ring even when the nearest approach is blocked.
                return RadialPoint(bot, boss, 16.0f, false, slot, false, usable, 0.5f)
                    && ZulAmanGround(bot, boss, slot.x, slot.y, slot.z, out);
            }

            // Both the short transition and the form itself use the same
            // order so the phase change does not swap the waiting runners.
            inline std::vector<Player*> ZuljinEagleMembers(Player* bot)
            {
                auto members = ZulAmanMembers(bot);
                std::stable_sort(members.begin(), members.end(), [](Player* a, Player* b)
                { return PlayerbotAI::IsHeal(a) < PlayerbotAI::IsHeal(b); });
                return members;
            }

            inline bool ZuljinEagleSlot(Player* bot, Creature* boss, partypos::Slot& out)
            {
                if (boss->HasAura(zuljin::LynxForm)) return ZuljinLynxSlot(bot, boss, out);
                // Map updates may run on different workers. A phase has one
                // shared assignment, rather than a plan per worker thread.
                static std::mutex mutex;
                static std::map<std::pair<uint32, uint32>, ZuljinEaglePlan> plans;
                std::lock_guard<std::mutex> lock(mutex);
                auto const key = std::make_pair(bot->GetInstanceId(), bot->GetGroup()->GetId());
                SpellAuraHolder* form = boss->GetSpellAuraHolder(zuljin::EagleForm);
                size_t runner = 0;
                if (!form)
                {
                    plans.erase(key);
                    if (!ZuljinApproachingEagle(boss) || !zuljin::EagleSpread(bot) || zuljin::WallRole(bot)) return false;
                    for (Player* member : ZuljinEagleMembers(bot))
                    {
                        if (member == bot) break;
                        if (zuljin::EagleSpread(member) && !zuljin::WallRole(member)) ++runner;
                    }
                    if (runner >= std::size(zuljin::EagleEntries)) return false;
                    auto const& join = zuljin::EagleEntries[runner];
                    return partypos::SafeFromHazards(bot, join.x, join.y)
                        && ZulAmanGround(bot, boss, join.x, join.y, boss->GetPositionZ(), out);
                }
                if (Unit* vortex = zuljin::ChasingVortex(bot))
                {
                    zuljin::EaglePoint p;
                    return zuljin::KitePoint(bot, vortex, p) && ZulAmanGround(bot, boss, p.x, p.y, p.z, out);
                }
                if (PlayerbotAI::IsTank(bot))
                {
                    // Eagle does not melee or chase. Tanks still contribute
                    // physical attacks instead of keeping their previous seat.
                    if (bot->CanReachWithMeleeAttack(boss) && bot->IsWithinLOSInMap(boss, true))
                        return ZulAmanGround(bot, boss, bot->GetPositionX(), bot->GetPositionY(),
                            bot->GetPositionZ(), out);
                    auto tanks = ZulAmanMembers(bot);
                    tanks.erase(std::remove_if(tanks.begin(), tanks.end(), [](Player* member)
                        { return !PlayerbotAI::IsTank(member); }), tanks.end());
                    auto const seat = std::find(tanks.begin(), tanks.end(), bot);
                    if (seat == tanks.end()) return false;
                    float const angle = 2.0f * float(M_PI) * float(seat - tanks.begin()) / float(tanks.size());
                    float const radius = bot->GetCombinedCombatReach(boss, true) * 0.70f;
                    float const room = ZuljinEagleKnockbackRoom(bot, boss);
                    for (float offset : {0.0f, 0.5f, -0.5f, 1.0f})
                    {
                        float const bearing = angle + offset * float(M_PI);
                        float const x = boss->GetPositionX() + radius * std::cos(bearing);
                        float const y = boss->GetPositionY() + radius * std::sin(bearing);
                        if (partypos::SafeFromHazards(bot, x, y)
                            && ZulAmanGround(bot, boss, x, y, boss->GetPositionZ(), out)
                            && ZuljinEagleRoom(bot, out, room)) return true;
                    }
                    return false;
                }
                if (!zuljin::EagleSpread(bot)) return false;
                auto& plan = plans[key];
                uint32 const wave = form->GetAuraApplyTime();
                if (plan.boss != boss->GetObjectGuid() || plan.wave != wave)
                {
                    plan = {};
                    plan.boss = boss->GetObjectGuid(); plan.wave = wave;
                    for (Player* member : ZuljinEagleMembers(bot))
                    {
                        bool const healer = PlayerbotAI::IsHeal(member);
                        if (!zuljin::EagleSpread(member)) continue;
                        float const maximum = healer ? 12.0f : ZuljinEagleRange(member, boss);
                        float const spread = 2.0f * zuljin::VortexRadius() + 1.0f;
                        bool const wallRole = zuljin::WallRole(member);
                        if (!wallRole && runner < std::size(zuljin::EagleEntries))
                        {
                            auto const& entry = zuljin::EagleEntries[runner++];
                            float const joinX = entry.x, joinY = entry.y;
                            // Stage off the incoming bridge leg. A new fixate takes
                            // priority above, so late runners never backtrack here.
                            partypos::Slot join;
                            if ((healer || maximum <= 0.0f
                                || std::hypot(joinX - boss->GetPositionX(), joinY - boss->GetPositionY()) <= maximum)
                                && ZulAmanGround(member, boss, joinX, joinY, boss->GetPositionZ(), join)
                                && boss->IsWithinLOS(join.x, join.y, join.z + member->GetCollisionHeight(), true))
                            {
                                PathFinder path(member);
                                if (path.calculate(join.x, join.y, join.z) && path.IsPathComplete())
                                {
                                    plan.slots[member->GetGUIDLow()] = join;
                                    continue;
                                }
                            }
                        }
                        else if (wallRole && !healer)
                        {
                            // Damage dealers can brace against a wall. HoT healers use the
                            // inner candidates below to cover both flanks with room to land.
                            for (auto const& wall : zuljin::WallSeats)
                            {
                                if (std::hypot(wall.x - boss->GetPositionX(), wall.y - boss->GetPositionY()) > maximum)
                                    continue;
                                if (std::any_of(plan.slots.begin(), plan.slots.end(), [&](auto const& other)
                                    { return std::hypot(wall.x - other.second.x, wall.y - other.second.y) < spread; }))
                                    continue;
                                partypos::Slot slot;
                                if (!ZulAmanGround(member, boss, wall.x, wall.y, boss->GetPositionZ(), slot)
                                    || !boss->IsWithinLOS(slot.x, slot.y, slot.z + member->GetCollisionHeight(), true))
                                    continue;
                                PathFinder path(member);
                                if (!path.calculate(slot.x, slot.y, slot.z) || !path.IsPathComplete()) continue;
                                plan.slots[member->GetGUIDLow()] = slot;
                                break;
                            }
                            if (plan.slots.count(member->GetGUIDLow())) continue;
                        }
                        float const room = ZuljinEagleKnockbackRoom(member, boss);
                        struct Candidate { partypos::Slot slot; float separation, radius, travel; };
                        std::vector<Candidate> candidates;
                        for (float radius = maximum; radius >= (healer ? 8.0f : 12.0f); radius -= 2)
                        {
                            for (uint32 i = 0; i < 64; ++i)
                            {
                                float const angle = float(i) * float(M_PI) / 32;
                                float const x = boss->GetPositionX() + radius * std::cos(angle);
                                float const y = boss->GetPositionY() + radius * std::sin(angle);
                                partypos::Slot slot;
                                if (y > 732 || zuljin::AtFireGateCenter(x, y)
                                    || !ZulAmanGround(member, boss, x, y, boss->GetPositionZ(), slot)) continue;
                                float separation = 100;
                                for (auto const& other : plan.slots)
                                    separation = std::min(separation, std::hypot(slot.x - other.second.x, slot.y - other.second.y));
                                if (separation < spread) continue;
                                candidates.push_back({slot, separation, radius,
                                    std::hypot(slot.x - member->GetPositionX(), slot.y - member->GetPositionY())});
                            }
                        }
                        std::stable_sort(candidates.begin(), candidates.end(), [spread](Candidate const& a, Candidate const& b)
                        {
                            // Once there is room between seats, preserve damage
                            // range rather than gaining separation in midfield.
                            bool const aSpread = a.separation >= spread, bSpread = b.separation >= spread;
                            if (aSpread != bSpread) return aSpread;
                            if (aSpread && a.radius != b.radius) return a.radius > b.radius;
                            if (a.separation != b.separation) return a.separation > b.separation;
                            return a.radius != b.radius ? a.radius > b.radius : a.travel < b.travel;
                        });
                        for (auto const& candidate : candidates)
                        {
                            // Check expensive collision clearance only after the
                            // cheap range/separation ranking, once per assignment.
                            if (!ZuljinEagleRoom(member, candidate.slot, room)) continue;
                            PathFinder path(member);
                            if (!path.calculate(candidate.slot.x, candidate.slot.y, candidate.slot.z) || !path.IsPathComplete()) continue;
                            plan.slots[member->GetGUIDLow()] = candidate.slot; break;
                        }
                    }
                    sLog.outError("[ZULJIN-EAGLE-LAYOUT] inst=%u group=%u mode=split-entry assigned=%u",
                        bot->GetInstanceId(), bot->GetGroup()->GetId(), uint32(plan.slots.size()));
                }
                auto const seat = plan.slots.find(bot->GetGUIDLow());
                if (seat == plan.slots.end()) return false;
                out = seat->second;
                // Stand on the safe landing instead of issuing a new path to
                // the impact point. The survival layer owns an unsafe landing.
                if (bot->movespline->Finalized() && zuljin::HoldEagleLanding(bot, out.x, out.y)
                    && partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
                    return ZulAmanGround(bot, boss, bot->GetPositionX(), bot->GetPositionY(),
                        bot->GetPositionZ(), out);
                if (auto const* bend = zuljin::BridgeReturnBend(bot, out.x, out.y))
                    return ZulAmanGround(bot, boss, bend->x, bend->y, bend->z, out);
                // A short sidestep can end in a usable firing position. Avoid
                // crossing back through the vortex just to regain the exact seat.
                float const range = std::hypot(out.x - boss->GetPositionX(), out.y - boss->GetPositionY());
                constexpr float drift = 3.0f;
                if (partypos::ReachedPoint2d(bot, out.x, out.y, drift)
                    && !zuljin::AtFireGateCenter(bot->GetPositionX(), bot->GetPositionY())
                    && bot->GetDistance(boss) <= range && bot->IsWithinLOSInMap(boss, true)
                    && partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
                    return ZulAmanGround(bot, boss, bot->GetPositionX(), bot->GetPositionY(),
                        bot->GetPositionZ(), out);
                // The phase plan owns the seat, not a reservation through a moving vortex.
                // Keep temporary corrections inside the same drift and firing range.
                auto const hazards = hazard::CurrentHazards(bot);
                if (botmove::OutsideHazards(bot, hazards, {out.x, out.y, out.z})) return true;
                auto same = [&](zuljin::WallSeat const& p) { return p.x == out.x && p.y == out.y; };
                if (std::any_of(std::begin(zuljin::WallSeats), std::end(zuljin::WallSeats), same)
                    || std::any_of(std::begin(zuljin::EagleEntries), std::end(zuljin::EagleEntries), same))
                {
                    // Leave room for the adjacent player to drift as well.
                    float const spacing = 2.0f * zuljin::VortexRadius() + 1.0f + drift;
                    for (bool alongX : {true, false})
                    {
                        float const x = out.x + (alongX ? std::copysign(drift, boss->GetPositionX() - out.x) : 0.f);
                        float const y = out.y + (alongX ? 0.f : std::copysign(drift, boss->GetPositionY() - out.y));
                        if (zuljin::AtFireGateCenter(x, y)
                            || std::hypot(x - boss->GetPositionX(), y - boss->GetPositionY()) > range
                            || std::any_of(plan.slots.begin(), plan.slots.end(), [&](auto const& other)
                                { return other.first != seat->first
                                    && std::hypot(x - other.second.x, y - other.second.y) < spacing; }))
                            continue;
                        partypos::Slot candidate;
                        if (!ZulAmanGround(bot, boss, x, y, out.z, candidate)
                            || !botmove::OutsideHazards(bot, hazards, {x, y, candidate.z})
                            || !boss->IsWithinLOS(x, y, candidate.z + bot->GetCollisionHeight(), true)) continue;
                        out = candidate;
                        return true;
                    }
                }
                // Keep a safe landing while the wind passes. Escape owns an unsafe one.
                return bot->movespline->Finalized()
                    && !zuljin::AtFireGateCenter(bot->GetPositionX(), bot->GetPositionY())
                    && botmove::OutsideHazards(bot, hazards, {bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()})
                    && ZulAmanGround(bot, boss, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), out);
            }

            inline float BearChargeDistance(instance_zulaman::BearCharge const& charge,
                float x, float y, G3D::Vector3* closest = nullptr, G3D::Vector3* direction = nullptr)
            {
                float best = std::numeric_limits<float>::max();
                for (size_t i = 1; i < charge.path.size(); ++i)
                {
                    auto const& start = charge.path[i - 1];
                    auto const segment = charge.path[i] - start;
                    float const length = std::hypot(segment.x, segment.y);
                    if (length < 0.01f) continue;
                    float const t = std::clamp(((x - start.x) * segment.x + (y - start.y) * segment.y)
                        / (length * length), 0.0f, 1.0f);
                    auto const projected = start + segment * t;
                    float const distance = std::hypot(x - projected.x, y - projected.y);
                    if (distance >= best) continue;
                    best = distance;
                    if (closest) *closest = projected;
                    if (direction) *direction = segment / length;
                }
                return best;
            }

            inline bool HalazziLashSlot(Player* bot, Creature* boss, partypos::Slot& out)
            {
                auto* mainTank = dynamic_cast<Player*>(boss->GetVictim());
                if (!mainTank || mainTank == bot || !PlayerbotAI::IsTank(mainTank)
                    || !bot->GetGroup()->IsMember(mainTank->GetObjectGuid()))
                    return false;

                float const front = boss->GetAngle(mainTank);
                float const x = boss->GetPositionX(), y = boss->GetPositionY(), z = boss->GetPositionZ();
                if (!PlayerbotAI::IsTank(bot))
                {
                    if (!boss->HasInArc(bot) || boss->GetDistance(bot) > 8.0f)
                        return false;
                    float const rear = front + float(M_PI);
                    float const reach = bot->GetCombinedCombatReach(boss, true) * 0.8f;
                    float const radius = partypos::RoleOf(bot, boss) == partypos::ROLE_MELEE ? reach : 10.0f;
                    return ZulAmanGround(bot, boss, x + radius * std::cos(rear), y + radius * std::sin(rear), z, out);
                }

                for (Player* member : ZulAmanMembers(bot))
                {
                    if (member == mainTank || !PlayerbotAI::IsTank(member)) continue;
                    if (member != bot) return false;
                    break;
                }
                float const reach = std::min(3.0f, bot->GetCombinedCombatReach(boss, true) * 0.8f);
                for (float offset : {0.16f, -0.16f, 0.0f})
                    if (ZulAmanGround(bot, boss, x + reach * std::cos(front + offset),
                            y + reach * std::sin(front + offset), z, out))
                        return true;
                return false;
            }


            // Nalorakk（阿曼尼熊）：在 (-80, 1322, 41) 附近的平台固定站位。
            //   入口在 Y 增大的一侧，首领朝 Y 减小方向，背朝入口。
            //   坦克在正面，近战、治疗和远程按既有后扇区展开。
            //   首领尚未上平台时沿用当前位置，地面高度由公共入口修正。
            inline constexpr float NalorakkFightX = -80.0f;
            inline constexpr float NalorakkFightY = 1322.0f;
            inline constexpr float NalorakkFightZ = 41.0f;
            inline constexpr float NalorakkFixedFacing = float(M_PI) * 1.5f;
            inline constexpr float NalorakkRearRadius = 24.0f;
            inline constexpr float NalorakkPlatformZ = 30.0f;

            Player* AkilzonStormTarget(Creature* boss)
            {
                Spell const* storm = boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                if (!storm || storm->m_spellInfo->Id != 43648) return nullptr;
                Player* target = boss->GetMap()->GetPlayer(storm->m_targets.getUnitTargetGuid());
                return target && target->IsAlive() ? target : nullptr;
            }

            inline bool AkilzonStormSeat(Player* bot, ZulAmanFight const& fight, partypos::Slot& out,
                char const** failure = nullptr)
            {
                auto* instance = fight.instance;
                if (!instance->HasAkilzonRain()) return false;
                Creature* boss = fight.boss;
                auto const members = ZulAmanMembers(bot);
                auto const seat = std::find(members.begin(), members.end(), bot);
                if (seat == members.end()) return false;
                float const angle = 2.0f * float(M_PI) * float(seat - members.begin()) / float(members.size());
                // Seven yards across leaves room for movement error inside the ten-yard eye.
                float const radius = 3.5f;
                uint32 const elapsed = WorldTimer::getMSTimeDiff(instance->GetAkilzonRainStarted(),
                    WorldTimer::getMSTime());
                float const speed = bot->GetSpeed(MOVE_RUN);
                if (speed <= 0.0f) return false;
                float const remaining = float(8500 - std::min(8500u, elapsed));
                float const x = boss->GetPositionX() + radius * std::cos(angle);
                float const y = boss->GetPositionY() + radius * std::sin(angle);
                float const z = boss->GetPositionZ();
                float const distance = std::hypot(bot->GetPositionX() - x, bot->GetPositionY() - y);
                bool const running = instance->IsMovingToAkilzonStorm(bot->GetObjectGuid());
                if (!running && remaining > 1000.0f * distance / speed + 2000.0f) return false;
                if (!ZulAmanGround(bot, boss, x, y, z, out))
                {
                    if (failure) *failure = "ground";
                    return false;
                }
                if (running) return true;
                Movement::PointsArray path;
                float travel = distance;
                if (distance > AkilzonStormArrival && !ai::spread::Route(bot, {out.x, out.y, out.z},
                        path, travel, AkilzonStormArrival, failure, ai::spread::RouteEnd::Advance))
                    return false;
                if (remaining > 1000.0f * std::max(distance, travel) / speed + 500.0f) return false;
                instance->BeginMovingToAkilzonStorm(bot->GetObjectGuid());
                return true;
            }

            bool ZulAmanSlot(Player* bot, ZulAmanFight const& fight, partypos::Slot& out,
                char const** failure)
            {
                Creature* boss = fight.boss;
                if (boss->GetEntry() == NPC_ZULJIN) return ZuljinEagleSlot(bot, boss, out);
                if (boss->GetEntry() == NPC_MALACRASS) return malacrass::HallSlot(bot, boss, out);
                if (boss->GetEntry() == NPC_HALAZZI) return HalazziLashSlot(bot, boss, out);
                if (boss->GetEntry() == NPC_JANALAI) return janalai::PositionSlot(bot, boss, out);
                float const x = boss->GetPositionX(), y = boss->GetPositionY(), z = boss->GetPositionZ();

                if (boss->GetEntry() == NPC_AKILZON)
                {
                    if (Player* target = AkilzonStormTarget(boss))
                    {
                        if (target == bot) return false; // The native storm owns the marked player.
                        float const dx = bot->GetPositionX() - target->GetPositionX();
                        float const dy = bot->GetPositionY() - target->GetPositionY();
                        float const distance = std::hypot(dx, dy);
                        // Stop just inside the eye on the near side of the marked player.
                        float const scale = distance > 4.0f ? 4.0f / distance : 1.0f;
                        if (ZulAmanGround(bot, boss, target->GetPositionX() + dx * scale,
                                target->GetPositionY() + dy * scale, z, out)) return true;
                        if (failure) *failure = "ground";
                        return false;
                    }
                    return AkilzonStormSeat(bot, fight, out, failure);
                }
                bool const tank = PlayerbotAI::IsTank(bot);
                bool const melee = partypos::RoleOf(bot, boss) == partypos::ROLE_MELEE;
                if (auto const& charge = fight.instance->GetBearCharge(); nalorakk::SurgeReturning(boss))
                {
                    float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
                    if (ActiveBearCharge(charge) && melee && !tank && charge.target != bot->GetObjectGuid())
                    {
                        G3D::Vector3 nearest, direction;
                        if (BearChargeDistance(charge, bx, by, &nearest, &direction) < 3.0f)
                        {
                            float const side = (bx - nearest.x) * -direction.y + (by - nearest.y) * direction.x;
                            for (float sign : {side < 0.0f ? -1.0f : 1.0f, side < 0.0f ? 1.0f : -1.0f})
                            {
                                float const sx = nearest.x - direction.y * sign * 4.5f;
                                float const sy = nearest.y + direction.x * sign * 4.5f;
                                if (BearChargeDistance(charge, sx, sy) >= 3.0f
                                    && ZulAmanGround(bot, boss, sx, sy, bz, out))
                                    return true;
                            }
                        }
                    }
                    return ZulAmanGround(bot, boss, bx, by, bz, out);
                }

                // Nalorakk keeps one fixed bearing and, once the bear event has
                // carried him onto the fight platform, one fixed fight point: the
                // layout never rotates with the live tank spot. Before he is on
                // the platform the live position is used so nobody is sent away.
                bool const bear = boss->GetEntry() == NPC_NALORAKK;
                bool const bearPlatform = bear && boss->GetPositionZ() > NalorakkPlatformZ;
                Unit* victim = boss->GetVictim();
                float const front = bear ? NalorakkFixedFacing
                    : victim ? boss->GetAngle(victim) : boss->GetOrientation();
                float const cx = bearPlatform ? NalorakkFightX : x;
                float const cy = bearPlatform ? NalorakkFightY : y;
                float const cz = bearPlatform ? NalorakkFightZ : z;
                if (tank)
                {
                    // Both tanks hold the same front bearing across Surge and taunt swaps.
                    float const offset = bearPlatform || victim == bot ? 0.0f : 0.25f;
                    float const reach = bot->GetCombinedCombatReach(boss, true) * 0.70f;
                    return ZulAmanGround(bot, boss, cx + reach * std::cos(front + offset),
                        cy + reach * std::sin(front + offset), cz, out);
                }

                auto members = ZulAmanMembers(bot);
                members.erase(std::remove_if(members.begin(), members.end(), [melee, boss](Player* member)
                {
                    auto const role = partypos::RoleOf(member, boss);
                    return role == partypos::ROLE_TANK || (role == partypos::ROLE_MELEE) != melee;
                }), members.end());
                auto const seat = std::find(members.begin(), members.end(), bot);
                if (seat == members.end()) return false;
                float const fraction = (float(seat - members.begin()) + 0.5f) / float(members.size());
                float const arc = bear ? (melee ? 1.8f : 2.8f) : (melee ? 1.6f : 2.6f);
                float const angle = front + float(M_PI) + (fraction - 0.5f) * arc;
                float const radius = melee ? bot->GetCombinedCombatReach(boss, true) * 0.75f
                    : bear ? NalorakkRearRadius : 21.0f;
                return ZulAmanGround(bot, boss, cx + radius * std::cos(angle), cy + radius * std::sin(angle), cz, out);
            }

            inline bool ZulAmanMayInterrupt(Player* bot, ZulAmanFight const& fight)
            {
                if (fight.boss->GetEntry() == NPC_ZULJIN)
                    return fight.boss->HasAura(zuljin::EagleForm) && zuljin::ChasingVortex(bot)
                        && bot->IsNonMeleeSpellCasted(false, false, true);
                if (fight.boss->GetEntry() == NPC_MALACRASS) return false;
                if (fight.boss->GetEntry() == NPC_JANALAI)
                {
                    partypos::Slot slot;
                    return (!PlayerbotAI::IsTank(bot) || (janalai::AssignTanks(bot).adds == bot
                        && !janalai::CollectorRecovering(bot))) && ZulAmanSlot(bot, fight, slot)
                        && !partypos::ReachedPoint2d(bot, slot.x, slot.y, 1.5f);
                }
                if (fight.boss->GetEntry() == NPC_HALAZZI) return false;
                if (fight.boss->GetEntry() == NPC_NALORAKK)
                    return partypos::RoleOf(bot, fight.boss) == partypos::ROLE_MELEE
                        && ActiveBearCharge(fight.instance->GetBearCharge());
                if (Player* target = AkilzonStormTarget(fight.boss)) return target != bot;
                partypos::Slot seat;
                return AkilzonStormSeat(bot, fight, seat);
            }

            inline bool EncounterMayMoveWhileCasting(Player* bot)
            {
                partypos::Slot gauntlet;
                if (!PlayerbotAI::IsTank(bot) && akilzon::GauntletSlot(bot, gauntlet))
                    return akilzon::GauntletNeedsMove(bot, gauntlet);
                ai::shareddamage::Choice shared;
                if (ai::shareddamage::GetChoice(bot, shared)) return shared.phase != ai::shareddamage::Phase::Preparing;
                auto const fight = FindZulAmanFight(bot);
                return fight.boss ? ZulAmanMayInterrupt(bot, fight) : MurmurMayMoveWhileCasting(bot);
            }

            inline bool MechanicActive(Player* bot)
            {
                if (bot && bot->GetMapId() == 550 && (alar::OwnsPost(bot) || solarian::OwnsPost(bot))) return true;
                if (vashj::OwnsPost(bot) || karathress::OwnsPost(bot)) return true;
                if (nightbane::Active(bot)) return true;
                // Morogrim owns only the assigned posts. Melee DPS must be
                // able to chase back from a grave through normal combat movement.
                if (morogrim::Engaged(bot) && (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)
                    || (bot->GetPlayerbotAI() && bot->GetPlayerbotAI()->IsRanged(bot)))) return true;
                FixedBossPoint cc;
                if (TankCrowdControlPoint(bot, cc)) return true;
                if (akilzon::GauntletPositionActive(bot)) return true;
                ai::shareddamage::Choice shared;
                if (ai::shareddamage::GetChoice(bot, shared)) return true;
                auto const zulaman = FindZulAmanFight(bot);
                if (zulaman.boss && zulaman.boss->GetEntry() == NPC_ZULJIN)
                {
                    partypos::Slot slot;
                    return ZuljinEagleSlot(bot, zulaman.boss, slot);
                }
                if (zulaman.boss && zulaman.boss->GetEntry() == NPC_JANALAI)
                    return janalai::PositionActive(bot, zulaman.boss);
                if (zulaman.boss && zulaman.boss->GetEntry() == NPC_MALACRASS)
                {
                    partypos::Slot slot;
                    if (!malacrass::HallSlot(bot, zulaman.boss, slot)) return false;
                    // Let the assigned caster land opening CC from the doorway.
                    // Once it lands the caster can join the others in the hall.
                    auto const plan = malacrass::Current(bot);
                    if (!plan.bolts && !plan.lastBoltsEnd)
                        for (auto const& task : plan.controls)
                            if (task.owner == bot->GetObjectGuid()
                                && !malacrass::AuraRemaining(bot->GetMap()->GetUnit(task.target), task.spell))
                                return false;
                    return true;
                }
                if (zulaman.boss && zulaman.boss->GetEntry() == NPC_HALAZZI)
                {
                    partypos::Slot slot;
                    return HalazziLashSlot(bot, zulaman.boss, slot);
                }
                if (zulaman.boss && zulaman.boss->GetEntry() == NPC_AKILZON)
                {
                    if (AkilzonStormTarget(zulaman.boss)) return true;
                    partypos::Slot slot;
                    return AkilzonStormSeat(bot, zulaman, slot);
                }
                if (zulaman.boss)
                    return zulaman.boss->GetEntry() == NPC_NALORAKK;
                partypos::Slot slot;
                return DoorBacklineSlot(bot, slot, true) || MeleeGroundSlot(bot, slot)
                    || MurmurActive(bot) || DoorBacklineSlot(bot, slot);
            }

            inline bool MechanicSlot(Player* bot, partypos::Slot& out)
            {
                if (nightbane::Slot(bot, out)) return true;
                FixedBossPoint cc;
                if (TankCrowdControlPoint(bot, cc))
                {
                    out.guid = bot->GetGUIDLow();
                    out.role = partypos::ROLE_TANK;
                    out.x = cc.seat.x; out.y = cc.seat.y; out.z = cc.seat.z;
                    return true;
                }
                if (akilzon::GauntletSlot(bot, out)) return true;
                ai::shareddamage::Choice shared;
                if (ai::shareddamage::GetChoice(bot, shared)) { out = shared.slot; return true; }
                auto const zulaman = FindZulAmanFight(bot);
                if (zulaman.boss) return ZulAmanSlot(bot, zulaman, out);
                // Emergency backline escape wins over a local melee sidestep.
                // Movement constraints still apply above every mechanic slot.
                if (DoorBacklineSlot(bot, out, true) || MeleeGroundSlot(bot, out)) return true;
                return MurmurActive(bot) ? MurmurSlot(bot, out) : DoorBacklineSlot(bot, out);
            }

            bool MurmurMayShareAuraHazard(Player* bot)
            {
                return MurmurCastingBoom(MurmurBoss(bot));
            }

            inline bool RequiredMechanicRouteHazard(Player* bot, hazard::Hazard const& zone)
            {
                if (bot && akilzon::GauntletRideOf(bot) == akilzon::GauntletRide::Riding
                    && bot->GetMotionMaster()->RequestedBotMovementOwner() == MovementOwner::BossMechanic)
                    return false;
                return !bot || zone.kind != hazard::HazardKind::PlayerAura || zone.spell != 33711
                    || bot->GetMotionMaster()->RequestedBotMovementOwner() != MovementOwner::BossMechanic
                    || !MurmurDefersTouch(bot);
            }

            void EnsureProviders()
            {
                static bool done = false;
                if (done) return;
                done = true;
                partypos::SetMechanicProviders(&MechanicActive, &MechanicSlot, &EncounterMayMoveWhileCasting,
                    &MurmurMayShareAuraHazard);
                botmove::RequiredRouteHazard() = &RequiredMechanicRouteHazard;
            }
        }

        // Escape owners and immediate hazards retain priority over boss carry.
        bool MechanicFixedBossPoint(Player* bot, partypos::Slot const& seat, FixedBossPoint& out)
        {
            FixedBossPoint cc;
            if (TankCrowdControlPoint(bot, cc) && cc.boss
                && std::abs(seat.x - cc.seat.x) < 0.01f && std::abs(seat.y - cc.seat.y) < 0.01f
                && std::abs(seat.z - cc.seat.z) < 0.01f
                && partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
            {
                out = cc;
                return true;
            }
            auto const fight = mechanics::FindZulAmanFight(bot);
            if (!fight.boss || fight.boss->GetEntry() != NPC_JANALAI
                || janalai::AssignTanks(bot).main != bot || !janalai::OnPlatform(bot)
                || fight.boss->HasAura(42621)
                || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY())) return false;
            partypos::Slot normal;
            if (!mechanics::ZulAmanSlot(bot, fight, normal)
                || std::abs(seat.x - normal.x) > 0.01f || std::abs(seat.y - normal.y) > 0.01f
                || std::abs(seat.z - normal.z) > 0.01f) return false;
            for (Creature* bomb : janalai::ArenaCreatures(bot))
                if (bomb && bomb->GetEntry() == 23920
                    && bomb->IsAlive() && bomb->IsInWorld() && bomb->HasAura(42629)) return false;
            float x, y, z;
            if (!janalai::Center(bot, x, y, z)) return false;
            fight.boss->UpdateGroundPositionZ(x, y, z);
            out.boss = fight.boss;
            out.center = {x, y, z};
            out.seat = {seat.x, seat.y, seat.z};
            out.tolerance = ai::spread::BossCarryTolerance;
            return true;
        }

        // 通用分散执行：原 DpsFsm.cpp → ApplyEncounterSpread()，行为逐字保留。
        //   assigned  —— 是否真的拿到槽位（对应原出参 assigned）；
        //   返回值    —— 本 tick 的移动/旋转是否已被占用（对应原 bool 返回）。
        //   adjustAt  —— 上一次挪位的节流时间戳（原 BotMem::spreadAdjustAt）；
        //   logAt     —— [SPREAD-MOVE] 审计日志节流（原 BotMem::spreadLogAt）。
        // 忏悔导致的"身体冻结"不走这里的硬编码光环：统一问圣女机制
        // （mechanics::MaidenBlocksBaseMovement）。
        // 座位移动的唯一执行入口；复用到达容差、PreparedRoute、坦克步进和路径准入。
        // 实战中普通读条在路径成功后让位，急救与坦克仇恨短步维持原流程。
        // Per-thread tables: map updates run on several threads and these are
        // plain throttles keyed by bot guid. A shared map is a data race.
        inline std::map<uint32, uint32>& SeatAdjustAt() { static thread_local std::map<uint32, uint32> m; return m; }
        inline std::map<uint32, uint32>& SeatLogAt() { static thread_local std::map<uint32, uint32> m; return m; }

        bool SlotMayInterruptCast(PlayerbotAI* ai)
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot || ai->IsResurrectingPartyMember() || ai::dpsfsm::HasPendingEmergencyHeal(ai)) return false;
            // A tank's collection/threat cast must finish before an ordinary
            // standing-slot correction. Urgent mechanic escape has its own gate.
            if (PlayerbotAI::IsTank(bot) && bot->IsNonMeleeSpellCasted(false, false, true)) return false;
            if (bot->IsInCombat()) return true;
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->getSource(); member && member->IsAlive() && member->IsInWorld()
                        && member->IsInMap(bot) && member->IsInCombat()) return true;
            return false;
        }

        void InterruptSlotCast(PlayerbotAI* ai, Player* bot)
        {
            for (auto const type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                if (Spell* cast = bot->GetCurrentSpell(type); cast && cast->CanBeInterrupted())
                {
                    uint32 const spell = cast->m_spellInfo->Id;
                    bot->InterruptSpell(type);
                    ai->SpellInterrupted(spell);
                }
        }

        // A complete navigation query can project a requested point onto a
        // nearby edge. Do not restart that finished leg or consume a cast tick.
        bool ExecuteSlotRoute(Player* bot, Movement::PointsArray const& path, float tolerance,
            Movement::PathOrigin origin)
        {
            bool const auditEnd = !path.empty() && eleaudit::Point(bot, "slot-end",
                path.back().x, path.back().y, path.back().z, tolerance, path.size() < 2 ? "short-path" : "route-end");
            if (path.size() < 2 || partypos::ReachedPoint2d(bot, path.back().x, path.back().y, tolerance))
                return false;

            // These routes already contain the current position. FixedPath adds
            // a second start node and loses the route's navigation provenance.
            botmove::PathOptions options;
            options.origin = origin;
            options.playerMovement = true;
            bool const running = botmove::ExecutePath(bot, path, options) && !bot->movespline->Finalized();
            if (auditEnd)
                eleaudit::Point(bot, "slot-end", path.back().x, path.back().y, path.back().z, tolerance,
                    running ? "running" : "not-running");
            return running;
        }

        // The caller selects the movement intent; seating only supplies the route.
        bool ExecuteSeatMove(PlayerbotAI* ai, Player* bot, MovementOwner owner, bool* reserved)
        {
            if (reserved) *reserved = false;
            if (!bot || !ai || !ai->CanMove() || mechanics::MaidenBlocksBaseMovement(bot)) return false;
            MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), owner);
            if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
            uint32& adjustAt = SeatAdjustAt()[bot->GetGUIDLow()];
            uint32& logAt = SeatLogAt()[bot->GetGUIDLow()];
            uint32 const now = WorldTimer::getMSTime();
            ai::spread::Point destination;
            ai::spread::Profile profile;
            Unit* boss = nullptr;
            bool const assigned = ai::spread::Slot(bot,destination,profile,nullptr,&boss);
            bool const akilzon = boss && boss->GetMapId() == 568 && boss->GetEntry() == NPC_AKILZON;
            bool const drivesBoss = PlayerbotAI::IsTank(bot)
                && ((!akilzon && !profile.layout.slotFirst) || (boss && boss->GetVictim() == bot));
            if (PlayerbotAI::IsTank(bot) && profile.layout.slotFirst && !drivesBoss)
            {
                auto& route = ai::combatmovement::StateOf(bot);
                ai::tankcarry::Stop(bot, route.bossCarry, owner);
                route.bossCarryWasMoving = false;
            }
            if (!assigned) return false;
            eleaudit::Point(bot, "seat", destination.x, destination.y, destination.z, profile.geometry.arrivalTolerance, "request");
            if (drivesBoss && profile.layout.slotFirst)
            {
                DriveBossToPoint(ai, bot, boss, destination, profile, owner, adjustAt, logAt, reserved);
                return false;
            }
            if (!bot->GetMotionMaster()->ReserveBotMovement(owner)) return false;
            if (reserved) *reserved = true;
            float const distance = ai::spread::Distance(ai::spread::At(bot),destination);
            bool const tank = drivesBoss && (!profile.layout.liveMelee || bot->GetGUIDLow()==profile.mainTank);
            Unit* tankTarget = profile.layout.liveMelee ? boss : bot->GetVictim();
            uint32 const threatSequence = tank ? ai::dpsfsm::TankThreatSequence(bot) : 0;
            auto trace=[&](char const* reason)
            {
                if(!std::getenv("BOT_KARA_AUDIT") || !bot)return;
                uint32 const stamp=WorldTimer::getMSTime();uint32& at=logAt;
                if(at && WorldTimer::getMSTimeDiff(at,stamp)<2000)return;
                at=stamp?stamp:1;
                G3D::Vector3 const end=bot->movespline->FinalDestination();
                sLog.outError("[SPREAD-MOVE] bot=%u tick=%u owner=%u reason=%s distance=%.2f x=%.3f y=%.3f z=%.3f goalX=%.3f goalY=%.3f goalZ=%.3f endX=%.3f endY=%.3f endZ=%.3f moving=%u casting=%u",
                    bot->GetGUIDLow(),stamp,uint32(owner),reason,distance,bot->GetPositionX(),bot->GetPositionY(),bot->GetPositionZ(),
                    destination.x,destination.y,destination.z,end.x,end.y,end.z,uint32(bot->IsMoving()),uint32(bot->IsNonMeleeSpellCasted(false,false,true)));
            };
            if (tank)
            {
                auto& carry = ai::combatmovement::StateOf(bot).bossCarry;
                if (!tankTarget || tankTarget->GetVictim() != bot)
                {
                    ai::tankcarry::Stop(bot, carry, owner);
                    return false;
                }
                if (ai::tankcarry::Poll(bot, carry, owner, threatSequence)
                    != ai::tankcarry::Progress::Ready)
                    return false;
            }
            bool const maiden = boss && bot->GetMapId()==532 && boss->GetEntry()==16457;
            if (maiden ? partypos::ReachedPoint2d(bot,destination.x,destination.y,profile.geometry.arrivalTolerance)
                       : distance <= profile.geometry.arrivalTolerance)
            {
                trace("arrived");
                if (drivesBoss)
                    ai::tankcarry::Stop(bot, ai::combatmovement::StateOf(bot).bossCarry, owner);
                bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                bot->GetMotionMaster()->HoldBotPosition(owner);
                return false;
            }
            bool const interruptCast = !tank && SlotMayInterruptCast(ai);
            if (bot->IsNonMeleeSpellCasted(false,false,true) && !interruptCast) {trace("casting");return false;}
            if (maiden && !tank)
            {
                // Re-plan from each partial endpoint. A cached prefix cannot
                // reach the seat once the member has traversed its last segment.
                char const* reason=nullptr;
                bool const moving=MoveToPoint(bot,destination,{},nullptr,profile.geometry.arrivalTolerance,
                    false,&reason,ai::spread::RouteEnd::Advance);
                trace(reason ? reason : (moving ? "launch" : "route-denied"));
                if (moving && interruptCast) InterruptSlotCast(ai,bot);
                return moving;
            }
            if (tank && !bot->CanReachWithMeleeAttack(tankTarget)) return false;
            if(!tank && bot->IsMoving() && !bot->movespline->Finalized()
                && (bot->movespline->FinalDestination()-G3D::Vector3(destination.x,destination.y,destination.z)).squaredLength()
                    <=profile.geometry.arrivalTolerance*profile.geometry.arrivalTolerance)
            {trace("prepared-in-flight");return true;}
            if (bot->IsMoving() && adjustAt && WorldTimer::getMSTimeDiff(adjustAt,now)<1000) {trace("in-flight");return !tank;}
            if (tank)
            {
                float const step = std::min(1.5f, distance);
                float const dx = destination.x - bot->GetPositionX(), dy = destination.y - bot->GetPositionY();
                float const length = std::hypot(dx,dy);
                if (length < 0.1f) return false;
                destination.x = bot->GetPositionX() + dx / length * step;
                destination.y = bot->GetPositionY() + dy / length * step;
                bot->UpdateGroundPositionZ(destination.x,destination.y,destination.z);
            }
            Movement::PointsArray path; float cost;char const* routeFailure="route-denied";
            bool const routed=tank
                ? ai::spread::Route(bot,destination,path,cost,profile.geometry.arrivalTolerance,&routeFailure)
                : ai::spread::PreparedRoute(bot,destination,path,cost,&routeFailure);
            if (!routed) {trace(routeFailure);return false;}
            if (!AdmitSeatRoute(bot,destination.x,destination.y,destination.z,path)) {trace("pullback-denied");return false;}
            trace("launch");
            adjustAt = now ? now : 1;
            if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
            if (tank)
            {
                auto const step = BossCarryStep(path);
                if (!ai::pullback::PathAllowed(bot, step)) {trace("step-denied");return false;}
                if (!ai::tankcarry::Launch(bot, step, tankTarget, owner,
                    ai::combatmovement::StateOf(bot).bossCarry, threatSequence, nullptr, true,
                    Movement::PathOrigin::Navmesh, false))
                    return false;
            }
            else
            {
                // PreparedRoute can splice the current position into a cached
                // segment. Keep full collision checks on that new connector.
                if (!ExecuteSlotRoute(bot, path, profile.geometry.arrivalTolerance, Movement::PathOrigin::Unverified))
                    return false;
                if (interruptCast) InterruptSlotCast(ai, bot);
            }
            return !tank;
        }

        // 座位"分配"：只回答 assigned，不再自己移动（执行见 ExecuteSeatMove）。
        inline bool Spread(PlayerbotAI* ai, Player* bot, uint32& adjustAt, uint32& logAt, bool& assigned)
        {
            assigned = false;
            if (!bot || !ai || !ai->CanMove() || mechanics::MaidenBlocksBaseMovement(bot)) return false;
            ai::spread::Point destination;
            ai::spread::Profile profile;
            if (!ai::spread::Slot(bot,destination,profile)) return false;
            assigned = true;
            return false;
        }

        // ------------------------------------------------------------------
        // Add avoidance (instance maps, pre-combat only).
        //
        // A hostile creature that is alive, attackable on sight and not yet
        // fighting the group can be pulled by a member standing too close. When
        // such a creature is inside its own aggro/sight radius, back away along
        // the line from the creature through the member until it is outside that
        // radius plus a hysteresis gap. The retreat is temporary and capped
        // relative to the member's planned seat: once the creature is no longer
        // inside the radius the base spread resumes and walks the member back to
        // the seat. Nothing here reads or rewrites plan.routes / PreparedRoute /
        // AssignSeats - it only issues a short detour movement.
        //
        // 站长要求（2026-11-19）：**召唤物 / 动态生成的单位一律不进防 add 的候选集**。
        //   中立/友方召唤物本来就被 IsEnemy/CanAttackOnSight 排掉；这里主要针对两类：
        //   (1) 真召唤物（TemporarySpawn/Pet/Totem/有 spawner）——Boss 召唤的敌对 add
        //       常常贴脸/叠在 Boss 或人群里，提前后退既躲不掉，又让 bot 多跑一段、
        //       白白浪费位移；
        //   (2) 脚本或传送门**动态生成**的怪（如黑色沼泽传送门一波波刷出来的 add）——
        //       它们不是 TemporarySpawn，但同样没有 `creature` 表的刷点记录；
        //       这类同样躲不掉，不应触发提前后退。
        //   因此只对**自然刷新的怪**做提前后退。判定见 IsDynamicOrSummoned()：
        //   Creature::IsTemporarySummon()/IsPet()/IsTotem()/GetSpawnerGuid() 非空，
        //   或 !Creature::HasStaticDBSpawnData()（没有 `creature` 表刷点记录）。
        //   Log: [ADD-AVOID-SKIP] guid=%u summon=%u spawnid=%u entry=%u（10 s 节流，便于验收）。
        //
        // Threshold source: Unit::GetAttackDistance(bot) - the creature's real
        // aggro radius (detection range + level difference + detect-range auras),
        // measured with the same DIST_CALC_NONE squared distance as
        // UnitAI::DetectOrAttack().
        // Candidate filter mirrors UnitAI::MoveInLineOfSight(): a creature only
        // proactively adds when its AI is REACT_AGGRESSIVE and it can initiate
        // an attack on sight with LOS and an accessible target. Defensive or
        // passive creatures (e.g. Magtheridon's Hellfire Channelers, which only
        // enter combat when attacked) are not adds and must not trigger a retreat.
        namespace
        {
            // 是否属于"动态生成/召唤出来的单位"（不进防 add 候选集）。
            //   来源 1：真召唤物 —— TemporarySpawn（CREATURE_SUBTYPE_TEMPORARY_SUMMON，
            //           Boss/脚本召唤）、Pet、Totem、或 GetSpawnerGuid() 非空（这三种子类型
            //           的 spawner 重载）。
            //   来源 2：没有数据库刷点 —— 本核心表达"来自 `creature` 表刷点记录"的 API 是
            //           `Creature::HasStaticDBSpawnData()`（Creature.h: "listed in `creature`
            //           table and have fixed in DB guid"）；实现为
            //           `GetObjectGuid().GetHigh() != HIGHGUID_PET
            //            && ObjectMgr::GetCreatureData(GetDbGuid()) != nullptr`。
            //           `ObjectMgr::GetCreatureData(guid)` 查 `mCreatureDataMap`，该表就是
            //           启动时从 `creature` 表加载的刷点数据（ObjectMgr.cpp: mCreatureDataMap[guid]）。
            //           正常野外/副本刷点怪由 `Creature::LoadFromDB(dbGuid, ...)` 创建，
            //           dbGuid 就是 `creature.guid`（非 0）→ HasStaticDBSpawnData() == true，
            //           不会被误排除；脚本/传送门用 Creature::Create()/SummonCreature() 现造的
            //           单位没有对应 DB 记录 → 返回 false。
            inline bool IsDynamicOrSummoned(Unit* unit, bool* summonType = nullptr, uint32* spawnId = nullptr)
            {
                if (summonType) *summonType = false;
                if (spawnId) *spawnId = 0;
                if (!unit || unit->GetTypeId() != TYPEID_UNIT)
                    return false;
                Creature* c = static_cast<Creature*>(unit);
                if (spawnId) *spawnId = c->GetDbGuid();
                bool const summoned = c->IsTemporarySummon() || c->IsPet() || c->IsTotem()
                    || !c->GetSpawnerGuid().IsEmpty();
                if (summonType) *summonType = summoned;
                if (summoned)
                    return true;
                return !c->HasStaticDBSpawnData();
            }
        }

        constexpr uint32 AddAvoidCheckIntervalMs = 1000; // scan cadence, per bot
        constexpr float AddAvoidMargin = 2.0f;           // extra yards over the real radius
        constexpr float AddAvoidHysteresis = 3.0f;       // stop this far past the threshold
        constexpr float AddAvoidMaxDisplacement = 15.0f; // never farther than this from the seat
        constexpr float AddAvoidArrivalTolerance = 0.5f; // Route() projection tolerance
        constexpr float AddAvoidMinStep = 0.5f;          // no movement below this
        constexpr uint32 AddAvoidLogThrottleMs = 5000;   // throttle for no-move log lines
        constexpr uint32 AddAvoidSkipLogThrottleMs = 10000; // throttle for the summon-skip log
        constexpr uint32 AddAvoidStateCap = 4096;        // state map guard

        struct AddAvoidState
        {
            uint32 checkedAt = 0;
            uint32 lastLogAt = 0;
            uint32 skipLogAt = 0;
            bool active = false;
            bool anchored = false;
            bool atLimit = false;
            ai::spread::Point anchor;
        };

        inline std::map<uint32, AddAvoidState>& AddAvoidStates()
        {
            static std::map<uint32, AddAvoidState> states;
            return states;
        }

        inline std::mutex& AddAvoidMutex()
        {
            static std::mutex mutex;
            return mutex;
        }

        inline void ResetAddAvoid(uint32 guid)
        {
            std::lock_guard<std::mutex> lock(AddAvoidMutex());
            auto const it = AddAvoidStates().find(guid);
            if (it != AddAvoidStates().end())
            {
                it->second.active = false;
                it->second.anchored = false;
                it->second.atLimit = false;
            }
        }

        // A started fight owns movement: pull, threat and the seated formation must
        // never compete with a retreat, so any combat flag suppresses add avoidance.
        inline bool GroupFightStarted(Player* bot)
        {
            if (!bot) return true;
            if (bot->IsInCombat()) return true;
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->getSource())
                        if (member->IsInWorld() && member->IsAlive() && member->IsInCombat()) return true;
            return false;
        }

        // The party can enter Malacrass's sight before the tank's opener lands.
        // A nearby boss alone is not a pull order.
        inline ObjectGuid OrderedMalacrassPull(Player* bot)
        {
            if (bot->GetMapId() != malacrass::MapId || !bot->GetGroup()) return {};
            auto const plan = tanksplit::GetPullPlan(bot);
            if (!plan.started || !plan.requester || !plan.puller || !plan.target.IsCreature()
                || plan.target.GetEntry() != malacrass::Boss) return {};
            Player* puller = bot->GetMap()->GetPlayer(plan.puller);
            if (!puller || puller->GetGroup() != bot->GetGroup() || !puller->GetPlayerbotAI()) return {};
            auto* order = PullStrategy::Get(puller->GetPlayerbotAI());
            if (!order || !order->HasAcceptedPlayerPull() || !order->HasPullStarted()) return {};
            Unit* target = order->GetTarget();
            return target && target->GetObjectGuid() == plan.target ? plan.target : ObjectGuid();
        }

        // Returns true while the avoid retreat owns this tick (the FSM must then
        // skip its own positioning decision), false otherwise.
        inline bool TickAddAvoidance(PlayerbotAI* ai)
        {
            if (!ai) return false;
            Player* bot = ai->GetBot();
            if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->GetMap()) return false;
            MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Escape);
            if (!bot->GetMotionMaster()->CanChangeMovement()) return false;
            uint32 const guid = bot->GetGUIDLow();
            // Instances only; world behaviour is unchanged. A running fight keeps
            // full ownership of movement. A maiden body freeze also wins.
            if (!bot->GetMap()->IsDungeon() || GroupFightStarted(bot) || mechanics::MaidenBlocksBaseMovement(bot))
            {
                ResetAddAvoid(guid);
                return false;
            }
            uint32 const now = WorldTimer::getMSTime() ? WorldTimer::getMSTime() : 1;
            AddAvoidState state;
            {
                std::lock_guard<std::mutex> lock(AddAvoidMutex());
                auto& states = AddAvoidStates();
                if (states.size() > AddAvoidStateCap) states.clear();
                state = states[guid];
                if (state.checkedAt && WorldTimer::getMSTimeDiff(state.checkedAt, now) < AddAvoidCheckIntervalMs)
                    return state.active; // not due: keep holding only while retreating
                state.checkedAt = now;
                states[guid] = state;
            }
            // Candidate: alive, hostile, attackable on sight, not engaged with the
            // group and not the current target. Threshold is its own real radius.
            Creature* add = nullptr;
            float addDistance = 0.0f, addThreshold = 0.0f, addPenetration = 0.0f;
            uint32 skippedSummonGuid = 0, skippedSummonEntry = 0;
            uint32 skippedSummonType = 0, skippedSpawnId = 0;
            ObjectGuid const currentTarget =
                ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get();
            ObjectGuid const opener = OrderedMalacrassPull(bot);
            // Cover the idle-hostile query and the instance's visible range,
            // including the same margin applied to each real aggro radius below.
            float const radius = std::max(80.0f, bot->GetMap()->GetVisibilityDistance()) + AddAvoidMargin;
            CreatureList nearby;
            MaNGOS::AnyUnitInObjectRangeCheck check(bot, radius);
            MaNGOS::CreatureListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(nearby, check);
            Cell::VisitAllObjects(static_cast<WorldObject const*>(bot), searcher, radius);
            for (Creature* c : nearby)
            {
                if (!c || !c->IsAlive() || !c->IsInWorld()) continue;
                if (c == bot->GetVictim() || c->GetObjectGuid() == currentTarget) continue;
                if (opener && (c->GetObjectGuid() == opener
                    || (c->GetSpawnerGuid() == opener && malacrass::IsActor(c)))) continue;
                if (c->IsInCombat() || c->GetVictim()) continue; // already fighting the group
                if (!bot->IsEnemy(c) || !c->CanAttackOnSight(bot)) continue;
                UnitAI* addAI = c->AI();
                if (!addAI || !addAI->HasReactState(REACT_AGGRESSIVE)) continue; // defensive/passive: only adds when attacked
                if (!c->CanInitiateAttack()) continue;
                // 站长要求（2026-11-19）：召唤物 + 脚本/传送门动态生成的怪一律不进候选集。
                // Boss 召唤的 add 躲不掉，只会让 bot 多跑一段、白白浪费位移；黑色沼泽
                // 传送门那种动态 add 也不是 TemporarySpawn，但同样没有 DB 刷点。判据见
                // IsDynamicOrSummoned()：真召唤物（TempSummon/Pet/Totem/spawner）或
                // 没有 `creature` 表刷点记录。
                bool summonType = false;
                uint32 spawnId = 0;
                if (IsDynamicOrSummoned(c, &summonType, &spawnId))
                {
                    if (!skippedSummonGuid)
                    {
                        skippedSummonGuid = c->GetGUIDLow();
                        skippedSummonEntry = c->GetEntry();
                        skippedSummonType = summonType ? 1u : 0u;
                        skippedSpawnId = spawnId;
                    }
                    continue;
                }
                float const aggro = c->GetAttackDistance(bot);
                if (!(aggro > 0.0f)) continue;
                float const threshold = aggro + AddAvoidMargin;
                float const distanceSq = c->GetDistance(bot, true, DIST_CALC_NONE);
                if (!(distanceSq >= 0.0f)) continue;
                float const distance = std::sqrt(distanceSq);
                float const penetration = threshold - distance;
                if (penetration <= 0.0f) continue; // outside its radius: not a threat
                if (!c->IsWithinLOSInMap(bot, true) || !bot->isInAccessablePlaceFor(c)) continue;
                if (!add || penetration > addPenetration)
                {
                    add = c;
                    addDistance = distance;
                    addThreshold = threshold;
                    addPenetration = penetration;
                }
            }
            if (skippedSummonGuid)
            {
                // 10 s 节流：每个 bot 最多一条，避免每 tick 刷屏。
                std::lock_guard<std::mutex> lock(AddAvoidMutex());
                AddAvoidState& s = AddAvoidStates()[guid];
                if (!s.skipLogAt || WorldTimer::getMSTimeDiff(s.skipLogAt, now) >= AddAvoidSkipLogThrottleMs)
                {
                    s.skipLogAt = now;
                    sLog.outError("[ADD-AVOID-SKIP] guid=%u summon=%u spawnid=%u entry=%u",
                        skippedSummonGuid, skippedSummonType, skippedSpawnId, skippedSummonEntry);
                }
            }
            if (!add)
            {
                {
                    std::lock_guard<std::mutex> lock(AddAvoidMutex());
                    AddAvoidState& s = AddAvoidStates()[guid];
                    s.active = false;
                    s.anchored = false;
                    s.atLimit = false;
                }
                return false;
            }
            // Anchor: the planned seat when a plan exists, else the position where
            // this avoidance started, so the 15 yd cap is measured against the
            // formation instead of a drifting current position.
            ai::spread::Point anchor;
            if (ai::spread::PlannedSlot(bot, anchor))
            {
                // planned seat
            }
            else if (state.anchored)
                anchor = state.anchor;
            else
                anchor = ai::spread::At(bot);
            // Retreat straight away from the add, out to threshold + hysteresis.
            float dx = bot->GetPositionX() - add->GetPositionX();
            float dy = bot->GetPositionY() - add->GetPositionY();
            float length = std::hypot(dx, dy);
            if (length < 0.1f)
            {
                // Standing on the add: keep the retreat direction away from the seat.
                dx = anchor.x - add->GetPositionX();
                dy = anchor.y - add->GetPositionY();
                length = std::hypot(dx, dy);
                if (length < 0.1f) { dx = 1.0f; dy = 0.0f; length = 1.0f; }
            }
            float const ux = dx / length, uy = dy / length;
            float const standoff = addThreshold + AddAvoidHysteresis;
            ai::spread::Point target;
            target.x = add->GetPositionX() + ux * standoff;
            target.y = add->GetPositionY() + uy * standoff;
            target.z = bot->GetPositionZ();
            // Cap the retreat distance from the seat/anchor.
            float const ax = target.x - anchor.x, ay = target.y - anchor.y;
            float const reach = std::hypot(ax, ay);
            if (reach > AddAvoidMaxDisplacement)
            {
                target.x = anchor.x + ax / reach * AddAvoidMaxDisplacement;
                target.y = anchor.y + ay / reach * AddAvoidMaxDisplacement;
            }
            bot->UpdateGroundPositionZ(target.x, target.y, target.z);
            float const step = std::hypot(target.x - bot->GetPositionX(), target.y - bot->GetPositionY());
            bool const atLimit = step < AddAvoidMinStep;
            bool const canMove = ai->CanMove() && !bot->IsNonMeleeSpellCasted(false, false, true);
            bool moved = false;
            if (!atLimit && canMove)
            {
                Movement::PointsArray path;
                float cost = 0;
                char const* failure = "route";
                if (ai::spread::Route(bot, target, path, cost, AddAvoidArrivalTolerance, &failure))
                {
                    moved = ExecuteSlotRoute(bot, path, AddAvoidArrivalTolerance, Movement::PathOrigin::Navmesh);
                }
            }
            bool log = moved;
            {
                std::lock_guard<std::mutex> lock(AddAvoidMutex());
                AddAvoidState& s = AddAvoidStates()[guid];
                s.active = true;
                s.anchored = true;
                s.anchor = anchor;
                if (atLimit && !s.atLimit) log = true; // log the first hold at the cap
                if (!moved && !atLimit && WorldTimer::getMSTimeDiff(s.lastLogAt, now) >= AddAvoidLogThrottleMs)
                    log = true;
                s.atLimit = atLimit;
                if (log) s.lastLogAt = now;
            }
            if (log)
                sLog.outError("[ADD-AVOID] guid=%u add=%u dist=%.2f threshold=%.2f step=%.2f",
                    guid, add->GetGUIDLow(), addDistance, addThreshold, moved ? step : 0.0f);
            return true;
        }

        // Boss 位置机制：按 EncounterSpreadPolicy.h 的 PositionRules() 表查 (map, entry)。
        // 机制只"预定位置"：真正的目标/施法循环照常跑，所以不消耗旋转 tick。
        // Murmur 两状态自本轮起只做状态机/槽位/日志，移动统一由 MoveToPartySlotAction 执行。
        void EnsureMechanicProviders()
        {
            mechanics::EnsureProviders();
        }

        // Runs before movement/cast waits. Do not route this through a low-health
        // trigger: Sonic Boom's immunity must be active before its instant hit.
        bool TryEmergencyProtection(PlayerbotAI* ai)
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot || !bot->IsAlive() || !bot->IsInWorld() || !bot->IsInCombat()
                || bot->GetMapId() != 555 || bot->getClass() != CLASS_MAGE
                || ai->SkillIssuedThisTick()
                || bot->HasAura(45438) || bot->HasAura(30843)) return false;

            Creature* boss = nullptr;
            Spell* boom = nullptr;
            auto& store = bot->GetMap()->GetObjectsStore();
            for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
            {
                Creature* candidate = it->second;
                if (!candidate || candidate->GetEntry() != 18708 || !candidate->IsAlive()
                    || !candidate->IsInWorld() || !partypos::EngagedByParty(bot, candidate)) continue;
                for (uint32 spell : mechanics::MurmurSoundWaveCasts)
                    if ((boom = partypos::LiveMechanicCast(candidate, spell))) break;
                if (boom) { boss = candidate; break; }
            }
            if (!boss || !boom || !boom->GetCastedTime()) return false;
            float const distance = mechanics::CenterDistance3d(bot, boss);
            float const damageRadius = mechanics::MurmurBoomRadius();
            if (distance > damageRadius) return false;

            float pathLength = std::numeric_limits<float>::infinity();
            bool const canMove = ai->CanMove();
            partypos::Slot slot;
            if (canMove && mechanics::MurmurSlot(bot, slot)
                && std::sqrt(boss->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE)) > damageRadius)
            {
                ai::spread::Point goal;
                goal.x = slot.x; goal.y = slot.y; goal.z = slot.z;
                Movement::PointsArray path;
                // The same exact-route tolerance used by planning and execution.
                if (!ai::spread::Route(bot, goal, path, pathLength, 0.5f)
                    || !mechanics::MurmurAuraPathSafe(bot, path))
                    pathLength = std::numeric_limits<float>::infinity();
            }
            uint32 const remaining = boom->GetCastedTime();
            if (!ai::explosion::ProtectionDue(remaining, distance, damageRadius,
                pathLength, canMove ? bot->GetSpeed(MOVE_RUN) : 0.0f, 500u)) return false;

            uint32 const iceBlock = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "ice block")->Get();
            if (!iceBlock || !bot->HasSpell(iceBlock) || !bot->IsSpellReady(iceBlock)) return false;
            SpellCastResult check = SPELL_CAST_OK;
            if (!ai->CanCastSpell(iceBlock, bot, 0, true, nullptr, false, false, false, &check)
                || check != SPELL_CAST_OK) return false;
            for (auto type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                if (Spell* cast = bot->GetCurrentSpell(type); cast && !cast->CanBeInterrupted()) return false;
            // Check the real GCD/cooldown/control rules before sacrificing a cast.
            for (auto type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                if (Spell* cast = bot->GetCurrentSpell(type))
                {
                    uint32 const spell = cast->m_spellInfo->Id;
                    bot->InterruptSpell(type);
                    ai->SpellInterrupted(spell);
                }
            bool const cast = ai->CastSpell(iceBlock, bot, nullptr, false);
            sLog.outError("[MECHANIC-PROTECTION] guid=%u inst=%u boss=%u spell=%u remaining=%u dist=%.3f path=%.3f canMove=%u success=%u",
                bot->GetGUIDLow(), bot->GetInstanceId(), boss->GetEntry(), iceBlock,
                remaining, distance, pathLength, uint32(canMove), uint32(cast));
            return cast;
        }

        // Dedicated encounter positioning selects the intent before shared
        // algorithms execute. Independent defensive executors retain their own
        // identity, so their cleanup cannot release an encounter's route.
        MovementOwner MechanicMovementOwner(Player* bot)
        {
            // Eagle seats and kite legs can be preempted by a local escape.
            // A live Escape spline must also finish before a return can start.
            // Malacrass hall seats (including a stationary CC pull) yield to live ground hazards.
            if (bot && bot->GetMapId() == mechanics::ZulAmanMapId
                && (zuljin::Eagle(bot) || malacrass::HallActive(bot)))
                return MovementOwner::Mechanic;
            // Road gathering is ordinary tank duty. Rescue may preempt it;
            // defensive movement and real Boss mechanics keep their stronger owners.
            if (bot && PlayerbotAI::IsTank(bot) && akilzon::GauntletPositionActive(bot))
            {
                if (partypos::CastCoverActive(bot)) return MovementOwner::CastAvoidance;
                if (aurahazard::Active(bot)) return MovementOwner::AuraSeparation;
                if (partypos::TrackedConeEnemy(bot)) return MovementOwner::TrackedCone;
                return MovementOwner::Mechanic;
            }
            auto const active = partypos::MechanicActiveProvider();
            if (active && active(bot)) return MovementOwner::BossMechanic;
            if (partypos::CastCoverActive(bot)) return MovementOwner::CastAvoidance;
            if (aurahazard::Active(bot)) return MovementOwner::AuraSeparation;
            if (partypos::TrackedConeEnemy(bot)) return MovementOwner::TrackedCone;
            return MovementOwner::BossMechanic;
        }

        void UpdateExplosionSlots(PlayerbotAI* ai)
        {
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot || !bot->GetMap()) return;
            mechanics::EnsureProviders();
            MovementOwner const intent = MechanicMovementOwner(bot);
            MotionMaster::MovementScope owner(*bot->GetMotionMaster(), intent);
            if (!bot->GetMotionMaster()->CanChangeMovement()) return;
            if (bot->GetMapId() == 532) mechanics::TickExplosionBand(ai);
            if (bot->GetMapId() == 555)
            {
                size_t count = 0;
                auto const* rules = ai::spread::PositionRules(count);
                for (size_t i = 0; i < count; ++i)
                    if (rules[i].mapId == bot->GetMapId() && rules[i].mechanic == ai::spread::PositionMechanic::MurmurBand)
                        mechanics::TickMurmurBand(ai, rules[i]);
            }
            if (partypos::MechanicOwnsPosition(bot))
                bot->GetMotionMaster()->ReserveBotMovement(intent);
        }

        Result TickMechanic(PlayerbotAI* ai)
        {
            Result result;
            Player* bot = ai ? ai->GetBot() : nullptr;
            if (!bot || !bot->GetMap())
                return result;
            // Nightbane requests BossMechanic ownership itself. Do not reject
            // that handoff through the lower-priority generic mechanic gate.
            mechanics::EnsureProviders();
            bool nightbaneMoving = false;
            if (nightbane::Tick(ai, nightbaneMoving, &result.consumesTick))
            {
                result.ownsPosition = result.allowsSupport = true;
                result.movementHandled = true;
                return result;
            }
            MovementOwner const intent = MechanicMovementOwner(bot);
            MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), intent);
            if (!bot->GetMotionMaster()->CanChangeMovement()) return result;
            FixedBossPoint cc;
            if (TankCrowdControlPoint(bot, cc))
            {
                result.ownsPosition = true;
                result.allowsSupport = true;
                bot->GetMotionMaster()->ReserveBotMovement(intent);
                return result;
            }
            ai::shareddamage::Choice shared;
            if (ai::shareddamage::Maintain(bot, shared))
            {
                result.ownsPosition = true;
                result.allowsSupport = true;
            }
            if (bot->GetMapId() == 532)
                mechanics::TickExplosionBand(ai);
            size_t count = 0;
            ai::spread::PositionRule const* rules = ai::spread::PositionRules(count);
            for (size_t i = 0; i < count; ++i)
            {
                ai::spread::PositionRule const& rule = rules[i];
                if (rule.mapId != bot->GetMapId())
                    continue;
                bool owns = false;
                switch (rule.mechanic)
                {
                    case ai::spread::PositionMechanic::MaidenWake:
                        owns = mechanics::TickMaidenWake(ai, rule);
                        break;
                    case ai::spread::PositionMechanic::MurmurBand:
                        // false = 本 tick 的位置交给 MoveToPartySlotAction（槽位提供方）。
                        owns = false;
                        (void)mechanics::TickMurmurBand(ai, rule);
                        break;
                    case ai::spread::PositionMechanic::SpawnAnchor:
                        owns = mechanics::TickSpawnAnchor(ai, rule);
                        break;
                    default:
                        break;
                }
                if (owns)
                    result.ownsPosition = true;
            }
            partypos::Slot backline;
            if (mechanics::DoorBacklineSlot(bot, backline))
            {
                result.ownsPosition = true;
                result.allowsSupport = true;
            }
            if (result.ownsPosition || partypos::MechanicOwnsPosition(bot))
                bot->GetMotionMaster()->ReserveBotMovement(intent);
            result.consumesTick = false;
            return result;
        }

        // 基础分散执行。ownsPosition = 已分配到槽位；
        // consumesTick = 本 tick 的移动/旋转已占用。
        Result TickBase(PlayerbotAI* ai, uint32& adjustAt, uint32& logAt)
        {
            Result result;
            if (!ai || !ai->GetBot()) return result;
            // Add avoidance runs before the base spread and owns the tick while the
            // retreat is in progress, so spread cannot pull the member back into the
            // add. When it releases, the normal spread walks the member back to the seat.
            if (TickAddAvoidance(ai))
            {
                result.consumesTick = true;
                return result;
            }
            result.consumesTick = Spread(ai, ai->GetBot(), adjustAt, logAt, result.ownsPosition);
            return result;
        }
    }
}

namespace ai::encounterposition::mechanics
{
    void TraceMurmurMove(Player* bot, char const* reason)
    {
        if (!bot || bot->GetMapId() != 555 || !MurmurActive(bot)) return;
        std::lock_guard<std::mutex> lock(Mutex());
        auto it = States().find(bot->GetGUIDLow());
        if (it == States().end()) return;
        uint32 const now = WorldTimer::getMSTime();
        if (it->second.moveAt && WorldTimer::getMSTimeDiff(it->second.moveAt, now) < 2000) return;
        it->second.moveAt = now ? now : 1;
        sLog.outError("[MURMUR-MOVE] guid=%u inst=%u result=%s moving=%u casting=%u x=%.3f y=%.3f z=%.3f",
            bot->GetGUIDLow(), bot->GetInstanceId(), reason, uint32(bot->IsMoving()),
            uint32(bot->IsNonMeleeSpellCasted(false, false, true)),
            bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }
}

namespace ai::botmove
{
    bool MoveTo(Player* bot, Unit* target, float distance, MoveOptions const& options)
    {
        if (!bot || !target || !bot->IsInMap(target)) return false;
        float const dx = target->GetPositionX() - bot->GetPositionX();
        float const dy = target->GetPositionY() - bot->GetPositionY();
        float const length = std::hypot(dx, dy);
        if (length < 0.01f) return false;
        float const keep = std::min(distance, length);
        float const x = target->GetPositionX() - dx / length * keep;
        float const y = target->GetPositionY() - dy / length * keep;
        return encounterposition::PlanPointMove(bot, {x, y, target->GetPositionZ()}, {}, nullptr,
            options.tolerance, options.backpedal, nullptr, spread::RouteEnd::Exact, nullptr, true,
            keep > 0.f && keep < length ? target : nullptr);
    }
}
