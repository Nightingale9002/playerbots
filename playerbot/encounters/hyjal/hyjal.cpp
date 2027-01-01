#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/playerbot.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/HunterMisdirection.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>
#include "playerbot/PartyControl.h"
#include "playerbot/PartySupply.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/BotMovement.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Entities/DynamicObject.h"
#include "Spells/SpellMgr.h"
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/kalimdor/caverns_of_time/hyjal/hyjal.h"

namespace ai::hyjal
{
    namespace
    {
        struct Post { float x, y, z; };
        constexpr float PostTolerance = 1.5f;
        // Looking out from the base, break caster sight at the left tower
        // (blacksmith side). The back line sees both tank posts and the road.
        constexpr Post Road{4987.36f, -1719.42f, 1335.72f};
        constexpr Post Inside{4987.66f, -1722.23f, 1335.34f};
        constexpr Post Corner{4981.02f, -1740.00f, 1332.63f};
        // Follow the blacksmith side into camp without crossing the back line.
        constexpr Post PullNear{4985.66f, -1750.17f, 1331.33f};
        constexpr Post PullDeep{4999.51f, -1760.07f, 1329.95f};
        constexpr Post Rear{4998.34f, -1742.42f, 1330.87f};

        bool Alliance(Player* bot)
        {
            if (!bot || bot->GetMapId() != 534 || !bot->IsInWorld() || !bot->GetGroup()
                || !bot->IsWithinDist3d(Road.x, Road.y, Road.z, 155.f)) return false;
            Map* map = bot->GetMap();
            return map->GetInstanceData() && map->GetInstanceData()->GetData(TYPE_ANETHERON) != DONE
                && map->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_ENABLE);
        }

        // Show the tank to all three lanes. The field behind him covers both
        // pursuit of the tank and the direct lines to the healers after a heal.
        constexpr Post HordeIntercept{5540.f, -2616.f, 1480.33f};
        constexpr Post HordeGate{5535.5f, -2618.f, 1480.76f};
        constexpr Post HordeCorner{5518.f, -2614.f, 1483.82f};
        constexpr Post HordeRear{5525.f, -2643.f, 1480.87f};
        constexpr Post Camp{5487.f, -2706.f, 1481.89f};
        // Rear gargoyles stop to fight the troll defenders long before Thrall.
        constexpr Post TrollSide{5594.f, -2832.f, 1507.42f};

        bool Horde(Player* bot)
        {
            if (!bot || bot->GetMapId() != 534 || !bot->IsInWorld() || !bot->GetGroup()
                || (!bot->IsWithinDist3d(Camp.x, Camp.y, Camp.z, 180.f)
                    && !bot->IsWithinDist3d(TrollSide.x, TrollSide.y, TrollSide.z, 65.f))) return false;
            Map* map = bot->GetMap();
            auto* data = map->GetInstanceData();
            return data && data->GetData(TYPE_ANETHERON) == DONE && data->GetData(TYPE_AZGALOR) != DONE
                && map->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_ENABLE);
        }

        bool At(WorldObject* bot, Post const& point)
        {
            return partypos::ReachedPoint2d(bot, point.x, point.y, PostTolerance);
        }

        // Do not reserve movement or hold a post covered by an abomination.
        // Keep the wave state so we can return once the hazard moves away.
        bool SafePost(Player* bot, Post const& point)
        {
            return hazard::SafeFromStoredHazardsAt(bot, point.x, point.y, point.z, true);
        }

        bool Move(PlayerbotAI* ai, Post const& point, Unit* face = nullptr)
        {
            Player* bot = ai->GetBot();
            // Auto Shot persists across targets and must not block redeployment.
            bool const changingFront = bot->getClass() == CLASS_HUNTER && Horde(bot);
            if (ai->IsJumping() || !ai->CanMove() || bot->IsNonMeleeSpellCasted(false, false, changingFront)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            botmove::Reserve(bot, MovementOwner::BossMechanic);
            // The approach may use several safe legs. Only the actual post counts as arrival.
            return encounterposition::MoveToPoint(bot, {point.x, point.y, point.z}, {},
                face, PostTolerance, face != nullptr, nullptr, spread::RouteEnd::Advance);
        }

        // Both bosses use the same clearing between the gate and Jaina.
        // The add burns within 10 yd. Its tank stands beyond the add, not between the two.
        constexpr Post Center{5034.45f, -1745.00f, 1321.86f}, MainSeat{5037.56f, -1747.52f, 1321.98f};
        constexpr Post Fire{5049.60f, -1737.28f, 1322.26f}, FireSeat{5052.27f, -1735.92f, 1322.89f};

        // 31306 sweeps 82 degrees. Split seven healers over the full circle.
        // The two seats flanking the infernal are farther out to clear its aura.
        constexpr Post Healers[] = {
            {5052.47f, -1721.33f, 1321.78f},
            {5029.81f, -1726.58f, 1324.70f},
            {5020.79f, -1738.80f, 1323.08f},
            {5022.42f, -1751.13f, 1322.26f},
            {5031.44f, -1759.70f, 1323.68f},
            {5046.63f, -1759.59f, 1323.38f},
            {5064.19f, -1744.33f, 1328.85f},
        };
        constexpr Post EightHealers[] = {
            {5039.70f, -1728.83f, 1321.53f},
            {5026.73f, -1729.85f, 1323.81f},
            {5021.14f, -1740.67f, 1322.81f},
            {5022.20f, -1751.24f, 1322.25f},
            {5030.12f, -1758.31f, 1323.46f},
            {5042.17f, -1760.15f, 1323.49f},
            {5050.62f, -1750.25f, 1326.09f},
            {5062.96f, -1730.47f, 1324.59f}
        };
        constexpr Post Ranged[] = {
            {5044.21f, -1723.07f, 1321.43f},
            {5036.96f, -1721.13f, 1326.18f},
            {5029.46f, -1721.52f, 1326.98f},
            {5022.45f, -1724.22f, 1325.94f},
            {5016.61f, -1728.94f, 1325.79f},
            {5012.52f, -1735.24f, 1326.05f},
            {5010.58f, -1742.49f, 1325.04f},
            {5010.97f, -1749.99f, 1323.81f},
            {5013.67f, -1757.00f, 1322.79f},
            {5018.39f, -1762.84f, 1321.78f},
            {5024.69f, -1766.93f, 1322.31f},
            {5031.94f, -1768.87f, 1323.31f},
            {5039.44f, -1768.48f, 1323.92f},
            {5046.45f, -1765.78f, 1323.21f},
            {5052.29f, -1761.06f, 1325.21f},
            {5056.38f, -1754.76f, 1328.20f},
            {5058.32f, -1747.51f, 1327.96f}
        };

        bool CasterWave(Player* bot, unsigned wave)
        {
            bool const second = bot->GetMap()->GetInstanceData()->GetData(TYPE_WINTERCHILL) == DONE;
            return second ? wave >= 3 : wave == 4 || wave == 5 || wave >= 7;
        }

        Post const* TankPost(Player* bot, bool caster)
        {
            if (!caster) return &Inside;
            if (!bot->IsInCombat()) return &Corner;

            // A sheep next to the corner must not pull the tanks back onto it
            // after the common CC planner has moved the pack. All tanks use
            // the first clear post, including bears taking over abominations.
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby, bot, NPC_NECRO, 55.f);
            bool corner = true, nearClear = true, deepClear = true, pending = false;
            for (Creature* c : nearby)
            {
                if (!Invader(bot, c)) continue;
                if (!PossibleAttackTargetsValue::ShouldKeepCrowdControlDistance(c, bot))
                {
                    if (!pending && PossibleAttackTargetsValue::IsCcMarked(c, bot))
                        pending = partycontrol::PendingLongControl(bot, bot, c);
                    continue;
                }
                // Allow for the melee pack stopping short of the tank. Actual
                // splash admission still checks each target and its hitbox.
                float const gap = 15.f + ATTACK_DISTANCE + PostTolerance + c->GetCombatReach();
                auto clear = [&](Post const& p)
                {
                    return std::hypot(c->GetPositionX() - p.x, c->GetPositionY() - p.y) >= gap;
                };
                corner &= clear(Corner);
                nearClear &= clear(PullNear);
                deepClear &= clear(PullDeep);
            }
            if (corner) return &Corner;
            // Do not drag a second marked target out of a cast in flight.
            if (pending) return nullptr;
            if (nearClear) return &PullNear;
            // If all posts overlap CC, yield to the common separation planner.
            return deepClear ? &PullDeep : nullptr;
        }

        struct Tanks { Player* main = nullptr; Player* fire = nullptr; };

        // Tie the fire set to the same off-tank through a main-tank death.
        // Re-evaluating by living rank alone would swap gear duties in combat.
        Player* FireTank(Player* bot)
        {
            Group* group = bot->GetGroup();
            Player* fire = nullptr;
            unsigned tanks = 0;
            if (!group || !bot->GetMap()->GetInstanceData()
                || bot->GetMap()->GetInstanceData()->GetData(TYPE_WINTERCHILL) != DONE
                || bot->GetMap()->GetInstanceData()->GetData(TYPE_ANETHERON) == DONE) return nullptr;
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsInWorld() || !p->IsInMap(bot) || p->IsGameMaster()
                    || !PlayerbotAI::IsTank(p)) continue;
                ++tanks;
                if (p->GetObjectGuid() == group->GetMainTankGuid() || p->getClass() != CLASS_DRUID) continue;
                if (!fire || p->GetGUIDLow() > fire->GetGUIDLow()) fire = p;
            }
            return tanks > 1 ? fire : nullptr;
        }

        Tanks Assign(Player* bot)
        {
            Group* group = bot->GetGroup();
            Tanks tanks;
            auto earlier = [marked = group->GetMainTankGuid()](Player* a, Player* b)
            {
                if (!b) return true;
                if (a->GetObjectGuid() == marked) return true;
                if (b->GetObjectGuid() == marked) return false;
                return a->GetGUIDLow() < b->GetGUIDLow();
            };
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsAlive() || !p->IsInWorld() || !p->IsInMap(bot) || p->IsGameMaster()
                    || p->IsBeingTeleported() || !PlayerbotAI::IsTank(p)) continue;
                if (earlier(p, tanks.main))
                {
                    tanks.fire = tanks.main;
                    tanks.main = p;
                }
                else if (earlier(p, tanks.fire)) tanks.fire = p;
            }
            if (tanks.fire)
                if (Player* fire = FireTank(bot); fire && fire->IsAlive() && !fire->IsBeingTeleported())
                {
                    if (tanks.main == fire) tanks.main = tanks.fire;
                    tanks.fire = fire;
                }
            return tanks;
        }

        bool ActiveEncounter(Player* bot)
        {
            return Alliance(bot) && !bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        }

        Creature* Boss(Player* bot)
        {
            uint32 const entry = bot->GetMap()->GetInstanceData()->GetData(TYPE_WINTERCHILL) == DONE
                ? NPC_ANETHERON : NPC_WINTERCHILL;
            Creature* boss = GetClosestCreatureWithEntry(bot, entry, 100.f);
            return boss && boss->IsInCombat() && boss->GetSpawnerGuid().GetEntry() == NPC_JAINA
                && !boss->GetCombatManager().IsInEvadeMode() ? boss : nullptr;
        }

        void Infernals(Player* bot, Creature* boss, std::vector<Unit*>& adds)
        {
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby, boss, NPC_TOWERING_INFERNAL, 80.f);
            for (Creature* add : nearby)
                if (add->IsAlive() && add->IsInCombat() && add->GetSpawnerGuid() == boss->GetObjectGuid()
                    && !add->GetCombatManager().IsInEvadeMode() && bot->CanAttack(add))
                    adds.push_back(add);
            // Get the loose one first, then bring the most distant one back.
            auto key = [bot](Unit* add)
            {
                return std::make_tuple(add->GetVictim() == bot,
                    -add->GetDistance2d(Fire.x, Fire.y), add->GetGUIDLow());
            };
            std::sort(adds.begin(), adds.end(), [&](Unit* a, Unit* b) { return key(a) < key(b); });
        }

        struct Carry { uint32 moveAt = 0, logAt = 0; };

        void Place(PlayerbotAI* ai, Unit* mob, Post const& center, Post const& seat)
        {
            Player* bot = ai->GetBot();
            if (mob->GetVictim() != bot || !SafePost(bot, seat) || !SafePost(bot, center)) return;
            encounterposition::FixedBossPoint point;
            point.boss = mob;
            point.center = {center.x, center.y, center.z};
            point.seat = {seat.x, seat.y, seat.z};
            point.steerHazards = true;
            point.tolerance = PostTolerance;
            if (At(bot, seat) && !encounterposition::FixedBossPointPending(point)) return;
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(), bot->GetGUIDLow()};
            auto state = encounterstate::SharedStore<Carry>().Get(key, WorldTimer::getMSTime());
            encounterposition::DriveBossToPoint(ai, bot, point, MovementOwner::BossMechanic, state->moveAt, state->logAt);
        }

        unsigned BackLineRank(Player* bot, bool heal, unsigned& count)
        {
            // Keep slots stable through death and battle resurrection.
            unsigned rank = 0;
            count = 0;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsInMap(bot) || member->IsGameMaster()
                    || PlayerbotAI::IsTank(member) || PlayerbotAI::IsHeal(member) != heal) continue;
                if (!heal && (!member->GetPlayerbotAI() || member->GetPlayerbotAI()->IsMelee(member))) continue;
                if (member->GetGUIDLow() < bot->GetGUIDLow()) ++rank;
                ++count;
            }
            return rank;
        }

        Post const* RaidSeat(Player* bot, bool heal)
        {
            unsigned count;
            unsigned const rank = BackLineRank(bot, heal, count);
            if (!count || rank >= count) return nullptr;
            if (heal)
            {
                if (count <= std::size(Healers)) return &Healers[rank * std::size(Healers) / count];
                return rank < std::size(EightHealers) ? &EightHealers[rank] : nullptr;
            }
            return &Ranged[rank * std::size(Ranged) / count];
        }

        constexpr uint32 AimedShot = 27065;

        // Healing received uses the strongest reduction only. A full stack of
        // Wound Poison or another equivalent effect already covers the job.
        bool HealingCovered(Unit* target, uint32 untilImpact)
        {
            for (Aura* aura : target->GetAurasByType(SPELL_AURA_MOD_HEALING_PCT))
                if (aura->GetModifier()->m_amount <= -50
                    && (aura->GetAuraDuration() < 0 || aura->GetAuraDuration() > int32(untilImpact)))
                    return true;
            return false;
        }

        struct PendingShot
        {
            ObjectGuid hunter;
            uint32 started = 0, cast = 0, flight = 0;

            bool Pending(Creature* boss, uint32 now)
            {
                if (!hunter) return false;
                Player* source = boss->GetMap()->GetPlayer(hunter);
                Spell* spell = source ? source->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
                if (spell && spell->m_spellInfo->Id == AimedShot
                    && spell->m_targets.getUnitTargetGuid() == boss->GetObjectGuid())
                {
                    started = now;
                    cast = spell->GetCastedTime();
                    return true;
                }
                // An interrupted windup frees the assignment. After launch,
                // keep it until the missile arrives, even if the shooter dies.
                uint32 const elapsed = WorldTimer::getMSTimeDiff(started, now);
                if (elapsed + 150 < cast || elapsed >= cast + flight + 150)
                    hunter.Clear();
                return bool(hunter);
            }
        };

        bool MaintainHealingReduction(PlayerbotAI* ai, Player* bot, Creature* boss)
        {
            if (boss->GetEntry() != NPC_ANETHERON || bot->getClass() != CLASS_HUNTER
                || bot->isRealPlayer() || !bot->HasSpell(AimedShot) || !bot->IsSpellReady(AimedShot)
                || bot->HasGCD(nullptr) || bot->IsMoving() || bot->IsNonMeleeSpellCasted(false, false, true)
                || ai->SkillIssuedThisTick() || !bot->CanAttack(boss)) return false;

            uint32 const now = WorldTimer::getMSTime();
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(), boss->GetGUIDLow()};
            auto shot = encounterstate::SharedStore<PendingShot>().Get(key, now);
            if (shot->Pending(boss, now)) return false;
            SpellEntry const* info = sSpellTemplate.LookupEntry<SpellEntry>(AimedShot);
            if (!info) return false;
            Spell probe(bot, info, false);
            uint32 const cast = GetSpellCastTime(info, bot, &probe);
            float const speed = probe.GetSpellSpeed();
            float const distance = std::sqrt(bot->GetDistance(boss, true, DIST_CALC_NONE));
            uint32 const flight = speed > 0 ? uint32(1000.f * std::max(5.f, distance) / speed) : 0;
            // Allow one decision interval for refresh. Claim only a successful
            // start so a sleeping, blocked or out-of-range hunter cannot hold it.
            if (HealingCovered(boss, cast + flight + 250)
                || AttackAction::WaitingForTankThreat(ai, bot, boss, info)
                || !ai->CanCastSpell(AimedShot, boss, 0)
                || !ai->CastSpell(AimedShot, boss, nullptr, false)) return false;
            *shot = {bot->GetObjectGuid(), now, cast, flight};
            return true;
        }

        // 31299 resolves on the marked player's position after its windup.
        // Map 534 ground samples around the raid and the melee ring.
        constexpr Post Drops[] = {
            {5046.50f, -1707.91f, 1333.09f},
            {5009.59f, -1714.95f, 1332.85f},
            {5014.00f, -1715.37f, 1333.97f},
            {5004.82f, -1724.55f, 1329.69f},
            {4995.76f, -1740.11f, 1331.98f},
            {5000.79f, -1757.77f, 1330.50f},
            {5007.50f, -1768.87f, 1325.32f},
            {5017.84f, -1780.29f, 1322.35f},
            {5034.45f, -1781.00f, 1321.58f},
            {5047.22f, -1778.66f, 1322.44f},
            {5062.88f, -1771.70f, 1327.46f},
            {5068.63f, -1763.79f, 1328.28f},
            {5066.33f, -1728.27f, 1325.21f},
            {5021.68f, -1711.34f, 1334.68f},
            {5004.46f, -1761.03f, 1327.52f},
            {5041.08f, -1778.35f, 1322.50f},
            {5065.86f, -1731.99f, 1326.00f},
            {5049.76f, -1742.58f, 1323.70f},
            {5068.63f, -1726.21f, 1325.70f},
            {5002.90f, -1722.08f, 1330.72f},
            {4998.19f, -1730.64f, 1331.22f},
            {4995.76f, -1749.89f, 1332.51f},
            {5002.90f, -1767.92f, 1327.60f},
            {5009.59f, -1775.05f, 1325.34f},
            {5027.14f, -1783.31f, 1321.51f},
            {5046.50f, -1782.09f, 1322.03f},
            {5055.35f, -1777.93f, 1322.44f},
            {5008.17f, -1766.57f, 1324.93f},
            {5025.83f, -1779.95f, 1321.58f},
            {5045.41f, -1734.04f, 1320.50f},
            {5054.90f, -1715.37f, 1325.10f},
            {5055.35f, -1712.07f, 1327.44f},
            {5010.58f, -1718.05f, 1331.53f},
            {4999.50f, -1736.38f, 1330.44f},
            {4998.71f, -1749.34f, 1332.27f},
            {5014.00f, -1774.63f, 1323.24f},
            {5058.32f, -1771.95f, 1326.39f},
            {5068.29f, -1748.33f, 1328.27f},
            {5058.32f, -1718.05f, 1324.43f},
            {5017.72f, -1713.12f, 1335.01f},
            {5000.61f, -1741.67f, 1329.67f},
            {5021.44f, -1776.41f, 1322.22f},
            {5051.18f, -1776.88f, 1322.55f},
            {5070.19f, -1749.34f, 1328.26f},
            {5068.29f, -1741.67f, 1328.17f},
            {5066.45f, -1745.00f, 1328.25f}
        };

        struct Drop { Post const* spot = nullptr; uint32 at = 0; };

        Player* InfernoTarget(Creature* boss)
        {
            Spell* cast = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            return cast && cast->m_spellInfo->Id == 31299
                ? boss->GetMap()->GetPlayer(cast->m_targets.getUnitTargetGuid()) : nullptr;
        }

        bool DropInfernal(PlayerbotAI* ai, Player* bot, Creature* boss)
        {
            bool const marked = InfernoTarget(boss) == bot;
            uint32 const now = WorldTimer::getMSTime();
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                bot->GetInstanceId(), bot->GetGUIDLow()};
            auto& store = encounterstate::SharedStore<Drop>();
            if (!marked)
            {
                // The summoned infernal is initially passive. Leave its burn
                // immediately, including melee who otherwise have no raid seat.
                auto last = store.Find(key, now);
                if (!last || !last->spot || WorldTimer::getMSTimeDiff(last->at, now) > 4000) return false;
                if (Assign(bot).fire == bot) return false;
                Creature* add = GetClosestCreatureWithEntry(bot, NPC_TOWERING_INFERNAL, 11.f);
                if (!add || add->GetSpawnerGuid() != boss->GetObjectGuid()) return false;
                Post const* back = PlayerbotAI::IsTank(bot) || ai->IsMelee(bot) ? &Center
                    : RaidSeat(bot, PlayerbotAI::IsHeal(bot));
                if (!back || !SafePost(bot, *back) || add->GetDistance2d(back->x, back->y) < 12.f) return false;
                return Move(ai, *back);
            }
            auto drop = store.Get(key, now);
            if (WorldTimer::getMSTimeDiff(drop->at, now) > 4000) drop->spot = nullptr;
            if (bot->IsNonMeleeSpellCasted(false, false, true)) bot->InterruptNonMeleeSpells(false);
            auto run = [&](Post const& point)
            {
                if (!SafePost(bot, point)) return false;
                if (At(bot, point)) botmove::Hold(bot, MovementOwner::BossMechanic);
                else if (!Move(ai, point)) return false;
                drop->spot = &point;
                drop->at = now;
                return true;
            };
            if (drop->spot && run(*drop->spot)) return true;
            // Beyond the burn radius plus margin, prefer a short pickup over
            // running farther out for extra empty space.
            Player* const receiver = Assign(bot).fire;
            std::vector<std::pair<float, Post const*>> choices;
            for (Post const& point : Drops)
            {
                float const travel = bot->GetDistance2d(point.x, point.y);
                if (travel < 11.8f || travel > 21.5f || boss->GetDistance2d(point.x, point.y) < 12.f) continue;
                float space = 16.f;
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* p = ref->getSource();
                    if (p && p != bot && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && !p->IsGameMaster())
                        space = std::min(space, p->GetDistance2d(point.x, point.y));
                }
                float const pickup = receiver ? receiver->GetDistance2d(point.x, point.y)
                    : std::hypot(point.x - Fire.x, point.y - Fire.y);
                float const score = space < 12.f ? space - 100.f : -pickup - .25f * travel;
                choices.emplace_back(score, &point);
            }
            std::sort(choices.begin(), choices.end(), [](auto const& a, auto const& b) { return a.first > b.first; });
            for (auto const& choice : choices)
                if (run(*choice.second)) return true;
            return false;
        }

        // Meet the marked player from the inside. 31302 stuns within 10 yd
        // 1.5 s after spawn. Use the sampled raid floor and stay outside it.
        void Intercept(PlayerbotAI* ai, float x, float y)
        {
            Player* bot = ai->GetBot();
            Post const* best = nullptr;
            float cost = 0.f;
            auto consider = [&](Post const& p)
            {
                float const gap = std::hypot(p.x - x, p.y - y);
                // Allow both players their normal arrival tolerance.
                if (gap < 10.f + 2.f * PostTolerance + 1.f) return;
                float const score = gap + .35f * bot->GetDistance2d(p.x, p.y);
                if ((!best || score < cost) && SafePost(bot, p))
                {
                    best = &p;
                    cost = score;
                }
            };
            consider(Center);
            for (Post const& p : Healers) consider(p);
            for (Post const& p : Ranged) consider(p);
            if (!best) return;
            if (At(bot, *best)) botmove::Hold(bot, MovementOwner::BossMechanic);
            else Move(ai, *best);
        }

        void WaitForInfernal(PlayerbotAI* ai, Player* bot, Creature* boss)
        {
            if (bot->GetVictim() == boss) bot->AttackStop();
            // Reserve 5 rage for Feral Charge and 20 for Mangle. Enrage
            // costs armor, so use it only while free of attackers.
            if (bot->getClass() == CLASS_DRUID && bot->getAttackers().empty()
                && (bot->GetShapeshiftForm() == FORM_BEAR || bot->GetShapeshiftForm() == FORM_DIREBEAR)
                && bot->GetPower(POWER_RAGE) < 250 && bot->HasSpell(5229) && bot->IsSpellReady(5229)
                && !bot->HasAura(5229) && !ai->SkillIssuedThisTick())
                ai->CastSpell(5229, bot, nullptr, false);

            Player* marked = InfernoTarget(boss);
            if (marked && marked != bot && marked->GetGroup() == bot->GetGroup())
            {
                uint32 const now = WorldTimer::getMSTime();
                auto drop = encounterstate::SharedStore<Drop>().Find({reinterpret_cast<std::uintptr_t>(bot->GetMap()),
                    bot->GetInstanceId(), marked->GetGUIDLow()}, now);
                if (drop && drop->spot && WorldTimer::getMSTimeDiff(drop->at, now) <= 4000)
                    Intercept(ai, drop->spot->x, drop->spot->y);
                else Intercept(ai, marked->GetPositionX(), marked->GetPositionY());
            }
            else if (SafePost(bot, Center))
            {
                if (At(bot, Center)) botmove::Hold(bot, MovementOwner::BossMechanic);
                else Move(ai, Center);
            }
        }

        struct InfernalDuty
        {
            ObjectGuid hunter;
            bool contacted = false;
        };

        auto Duty(Unit* add)
        {
            return encounterstate::SharedStore<InfernalDuty>().Get({reinterpret_cast<std::uintptr_t>(add->GetMap()),
                add->GetInstanceId(), add->GetGUIDLow()}, WorldTimer::getMSTime());
        }

        bool RedirectInfernal(PlayerbotAI* ai, Player* bot, Unit* add, Player* tank)
        {
            if (!tank || tank->HasCharmer() || add->IsIgnoringMisdirection()
                || !bot->HasSpell(34477) || !PossibleAttackTargetsValue::AllowsDamageTarget(add, bot)) return false;
            auto claim = Duty(add);
            if (claim->hunter && claim->hunter != bot->GetObjectGuid()) return false;
            bool const armed = bot->HasAura(34477);
            if (armed && bot->getHostileRefManager().GetThreatRedirectionTarget() != tank) return false;
            if (!armed && (claim->hunter || add->GetVictim() == tank || !bot->IsSpellReady(34477))) return false;
            float const minimum = partypos::HunterMinimumShotCenterRange(bot, add);
            if (bot->GetDistance(add, true, DIST_CALC_NONE) < minimum * minimum) return false;
            bool const needTank = !armed && (!bot->IsWithinDistInMap(tank, 30.f) || !bot->IsWithinLOSInMap(tank));
            if (needTank || !bot->IsWithinDistInMap(add, partypos::RangedRotationRange(bot, 35.f))
                || !bot->IsWithinLOSInMap(add, true))
            {
                // Normal damage cannot close range while waiting for the
                // opening threat lead. Only the nearest ready hunter steps up.
                if (!ai->CanMove() || ai->IsJumping() || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
                auto rank = [&](Player* p)
                {
                    return std::make_pair(std::max(p->GetDistance(add), p->GetDistance(tank)), p->GetGUIDLow());
                };
                if (!armed)
                    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* p = ref->getSource();
                        if (p && p != bot && p->getClass() == CLASS_HUNTER && p->IsAlive() && p->IsInWorld()
                            && p->IsInMap(bot) && !p->isRealPlayer() && !p->IsStunned() && !p->HasCharmer()
                            && p->HasSpell(34477) && p->IsSpellReady(34477) && !p->HasAura(34477)
                            && p->GetDistance(add, true, DIST_CALC_NONE) >= minimum * minimum && rank(p) < rank(bot))
                            return false;
                    }
                MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                botmove::Reserve(bot, MovementOwner::BossMechanic);
                return botmove::MoveTo(bot, needTank ? tank : add, 22.f);
            }
            if (armed) return bot->HasGCD(nullptr) || misdirection::Shoot(ai, tank, add);
            if (bot->HasGCD(nullptr) || ai->SkillIssuedThisTick() || bot->IsNonMeleeSpellCasted(false, false, true)
                || !ai->CanCastSpell(34477, tank, 0)) return false;
            // Only a successful cast claims the add. Other hunters keep their
            // two-minute cooldown for later summons.
            bot->InterruptSpell(CURRENT_AUTOREPEAT_SPELL);
            if (!ai->CastSpell(34477, tank, nullptr, false)) return false;
            claim->hunter = bot->GetObjectGuid();
            return true;
        }

        bool BossPosition(PlayerbotAI* ai)
        {
            Player* bot = ai->GetBot();
            if (bot->HasCharmer() || !bot->IsAlive() || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
                return false;
            Creature* boss = Boss(bot);
            if (!boss) return false;
            if (boss->GetEntry() == NPC_ANETHERON && DropInfernal(ai, bot, boss)) return true;
            if (PlayerbotAI::IsTank(bot))
            {
                Tanks const tanks = Assign(bot);
                if (bot == tanks.main) Place(ai, boss, Center, MainSeat);
                else if (bot == tanks.fire && boss->GetEntry() == NPC_ANETHERON)
                {
                    std::vector<Unit*> adds;
                    Infernals(bot, boss, adds);
                    if (boss->GetVictim() == bot) return false;
                    if (adds.empty())
                    {
                        WaitForInfernal(ai, bot, boss);
                        // Leave form recovery to the tank FSM.
                        return bot->getClass() != CLASS_DRUID || bot->GetShapeshiftForm() == FORM_BEAR
                            || bot->GetShapeshiftForm() == FORM_DIREBEAR;
                    }
                    Unit* add = adds.front();
                    if (add->AI() && add->AI()->GetCombatScriptStatus())
                    {
                        Intercept(ai, add->GetPositionX(), add->GetPositionY());
                        return true;
                    }
                    // The core releases combat script control and fires 31302
                    // in one callback. Charge only afterwards, even if a hunter
                    // has already redirected the add. Never charge back during carry.
                    if (bot->hasUnitState(UNIT_STAT_PROPELLED)
                        || bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == EFFECT_MOTION_TYPE) return true;
                    bool const melee = bot->CanReachWithMeleeAttack(add);
                    auto duty = Duty(add);
                    if (melee) duty->contacted = true;
                    if (!duty->contacted && dpsfsm::TryBearPickupCharge(ai, add))
                    {
                        duty->contacted = true;
                        return true;
                    }
                    if (add->GetVictim() == bot) Place(ai, add, Fire, FireSeat);
                    else if (!melee && ai->CanMove() && !ai->IsJumping())
                    {
                        MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
                        botmove::Reserve(bot, MovementOwner::BossMechanic);
                        botmove::MoveTo(bot, add, 2.f);
                    }
                }
                // Taking aggro and driving an already secured mob share the ordinary tank rotation.
                return false;
            }
            bool const heal = PlayerbotAI::IsHeal(bot);
            if (!heal && ai->IsMelee(bot)) return false;
            if (!heal && boss->GetEntry() == NPC_ANETHERON)
            {
                std::vector<Unit*> adds;
                Infernals(bot, boss, adds);
                if (!adds.empty())
                {
                    if (bot->getClass() == CLASS_HUNTER && RedirectInfernal(ai, bot, adds.front(), Assign(bot).fire))
                        return true;
                    // Let the single-target rotation close range instead of
                    // pulling the shooter back to a seat across the clearing.
                    return false;
                }
            }
            Post const* seat = RaidSeat(bot, heal);
            if (!seat || !SafePost(bot, *seat)) return false;
            if (heal)
            {
                Tanks const tanks = Assign(bot);
                auto covered = [&](Player* tank)
                {
                    return tank && tank->IsWithinDist3d(seat->x, seat->y, seat->z, dpsfsm::HealingTargetRange(bot))
                        && partypos::SlotHasLosTo(tank, bot, seat->x, seat->y, seat->z);
                };
                // Keep healing while the boss is being carried. A healer who can
                // currently reach the add tank must not leave that tank uncovered.
                if (!covered(tanks.main)) return false;
                if (boss->GetEntry() == NPC_ANETHERON && tanks.fire && !covered(tanks.fire))
                    for (Unit* attacker : tanks.fire->getAttackers())
                        if (attacker && attacker->GetEntry() == NPC_TOWERING_INFERNAL
                            && attacker->GetSpawnerGuid() == boss->GetObjectGuid()) return false;
            }
            if (!At(bot, *seat))
            {
                bool const moving = Move(ai, *seat);
                return moving && !heal;
            }
            botmove::Hold(bot, MovementOwner::BossMechanic);
            return MaintainHealingReduction(ai, bot, boss);
        }

        struct DefenseShift
        {
            Post const* dispatched = nullptr;
            unsigned wave = 0;
            GuidVector atSpawn, incoming;
            bool contact = false;
        };

        Player* MobileBear(Player* bot)
        {
            unsigned bears = 0;
            Player* chosen = nullptr;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsInWorld() || !p->IsInMap(bot) || !p->IsAlive() || p->IsGameMaster()
                    || p->HasCharmer() || p->IsBeingTeleported() || p->getClass() != CLASS_DRUID
                    || !p->GetPlayerbotAI() || p->isRealPlayer() || !PlayerbotAI::IsTank(p)) continue;
                ++bears;
                if (!chosen || p->GetGUIDLow() < chosen->GetGUIDLow()) chosen = p;
            }
            // Keep a bear at the gate even if the previous guard died.
            return bears > 1 ? chosen : nullptr;
        }

        struct Coverage
        {
            Player* patient = nullptr;
            bool primary = false;
            bool rear = false;
        };

        // One roster for both travel and healing. Never reserve a bot slot for a
        // human healer, or omit a distant tank while the two teams are splitting.
        Coverage CoverageFor(Player* bot, bool wave)
        {
            std::vector<Player*> tanks;
            std::vector<Player*> healers;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsInWorld() || !p->IsInMap(bot) || !p->IsAlive() || p->IsGameMaster()
                    || p->HasCharmer() || p->IsBeingTeleported()) continue;
                if (PlayerbotAI::IsTank(p)) tanks.push_back(p);
                else if (p->GetPlayerbotAI() && !p->isRealPlayer() && PlayerbotAI::IsHeal(p)
                    && !Swarmed(p)) healers.push_back(p);
            }
            auto guid = [](Player* a, Player* b) { return a->GetGUIDLow() < b->GetGUIDLow(); };
            std::sort(tanks.begin(), tanks.end(), guid);
            std::sort(healers.begin(), healers.end(), guid);
            Player* main = nullptr;
            Player* fire = nullptr;
            if (wave)
            {
                for (Player* tank : tanks)
                    if (tank->getClass() == CLASS_PALADIN) { main = tank; break; }
            }
            else
            {
                Tanks const assigned = Assign(bot);
                main = assigned.main;
                fire = assigned.fire;
            }
            if (std::find(tanks.begin(), tanks.end(), main) == tanks.end())
                main = tanks.empty() ? nullptr : tanks.front();
            bool const spare = healers.size() > tanks.size();

            // Prefer paladin, discipline priest and resto druid on separate
            // tanks. Leave holy priest available for the second main tank slot.
            auto take = [&](unsigned preferred)
            {
                auto best = healers.end();
                int bestRank = 100;
                for (auto it = healers.begin(); it != healers.end(); ++it)
                {
                    Player* h = *it;
                    unsigned const cls = h->getClass();
                    int rank = cls == CLASS_PALADIN ? 1 : cls == CLASS_PRIEST ? 2 : cls == CLASS_DRUID ? 3 : 4;
                    if (cls == preferred) rank = 0;
                    if (preferred == CLASS_PRIEST && cls == CLASS_PRIEST
                        && dpsfsm::DetectSpec(h->GetPlayerbotAI()) != dpsfsm::Spec::Discipline) rank = 2;
                    if (rank < bestRank) { best = it; bestRank = rank; }
                }
                if (best == healers.end()) return false;
                bool const mine = *best == bot;
                healers.erase(best);
                return mine;
            };
            auto rear = [wave](Player* t) { return wave && t && t->getClass() == CLASS_DRUID; };
            if (main && take(CLASS_PALADIN)) return {main, spare, rear(main)};
            unsigned off = 0;
            for (Player* t : tanks)
            {
                if (t == main || (!wave && t != fire)) continue;
                if (!take(off++ ? CLASS_DRUID : CLASS_PRIEST)) continue;
                if (rear(t) && Horde(bot))
                {
                    auto shift = encounterstate::SharedStore<DefenseShift>().Find(
                        {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGroup()->GetId()},
                        WorldTimer::getMSTime());
                    if (shift && shift->dispatched) return {MobileBear(bot), false, true};
                }
                return {t, spare, rear(t)};
            }
            if (main && take(CLASS_PRIEST)) return {main, false, rear(main)};
            return {};
        }

        // The same flyers spawn on both approaches. Use their original side,
        // even while chasing a player across camp.
        bool RearSpawn(Creature* c)
        {
            if (c->GetEntry() == NPC_INFERNAL) return true;
            if (c->GetEntry() != NPC_GARGO && c->GetEntry() != NPC_FROST) return false;
            float x, y, z;
            c->GetRespawnCoord(x, y, z);
            auto distanceSq = [x,y](Post const& p)
            {
                return (x-p.x)*(x-p.x) + (y-p.y)*(y-p.y);
            };
            return distanceSq(TrollSide) < distanceSq(HordeGate);
        }

        Post const& HordeStation(Player* bot, unsigned wave, bool* returning = nullptr, Coverage const* duty = nullptr)
        {
            bool const tank = PlayerbotAI::IsTank(bot);
            Post const& front = tank ? HordeCorner : HordeRear;
            Map* map = bot->GetMap();
            auto const* instance = dynamic_cast<instance_mount_hyjal const*>(map->GetInstanceData());
            if (!instance || !wave || wave > 8) return front;

            bool ground = false, trolls = false, wyrm = false, rain = false;
            // A wave boundary does not clear the preceding spawns. Use the
            // original approach so a pursuing fiend never becomes a rear mob.
            for (auto const& guid : instance->GetWaveSpawns())
            {
                Creature* c = map->GetCreature(guid);
                if (!c || !Invader(bot, c)) continue;
                if (c->GetEntry() == NPC_INFERNAL) rain = true;
                else if (!RearSpawn(c)) ground = true;
                else if (c->GetEntry() == NPC_GARGO) trolls = true;
                else wyrm = true;
            }

            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(map),
                bot->GetInstanceId(), bot->GetGroup()->GetId()};
            auto shift = encounterstate::SharedStore<DefenseShift>().Get(key, WorldTimer::getMSTime());
            // SpawnWave appends the full ground pack synchronously. Survivors
            // still need upkeep, but cannot trigger the next retreat from the road.
            unsigned const sequence = wave + (instance->GetData(TYPE_KAZROGAL) == DONE ? 9u : 0u);
            if (shift->wave != sequence)
            {
                shift->wave = sequence;
                shift->contact = false;
                shift->incoming.clear();
                for (auto const& guid : instance->GetWaveSpawns())
                    if (std::find(shift->atSpawn.begin(), shift->atSpawn.end(), guid) == shift->atSpawn.end())
                        shift->incoming.push_back(guid);
                shift->atSpawn = instance->GetWaveSpawns();
            }
            if ((shift->dispatched == &TrollSide && !trolls) || (shift->dispatched == &Camp && !wyrm))
                shift->dispatched = nullptr;
            if (!rain && !trolls && !wyrm)
            {
                if (returning) *returning = !ground;
                return front;
            }

            bool const relief = PlayerbotAI::IsHeal(bot) && (duty ? duty->rear : CoverageFor(bot, true).rear);
            if (rain)
            {
                // The nearer infernals need immediate pickup while the gate is held.
                if (relief || bot->getClass() == CLASS_HUNTER || (tank && bot->getClass() == CLASS_DRUID))
                    return Camp;
            }
            else
            {
                if ((tank && bot != MobileBear(bot))
                    || (!tank && !relief && bot->getClass() != CLASS_HUNTER))
                    return front;
                // The rear gargoyles arrive alongside the gate pack. Split on
                // spawn, even if the previous wave left the group in combat.
                if (trolls) shift->dispatched = &TrollSide;
            }
            if (shift->dispatched) return *shift->dispatched;
            if (ground) return front;

            // Summoned skeletons and beetles are not in the instance wave list.
            CreatureList summons;
            GetCreatureListWithEntryInGrid(summons, bot, {17902, 17903, 17967}, 65.f);
            for (Creature* c : summons)
                if (Invader(bot, c) && c->IsInCombat()) return front;
            if (rain) return Camp;
            if (bot->IsInCombat() || !bot->getAttackers().empty()) return front;
            shift->dispatched = &Camp;
            return *shift->dispatched;
        }

        // Only follow a stationary caster as far as the road. The back line
        // must still be able to heal the tank. Prefer the current spot on ties.
        void GatherAtCasters(Player* bot, Post& dest)
        {
            static constexpr Post spots[] = {HordeCorner, {5525.f, -2613.f, 1483.85f},
                {5531.f, -2608.f, 1482.16f}, {5534.f, -2614.f, 1481.37f},
                {5540.f, -2614.f, 1480.3f}, HordeGate};
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby, bot, {NPC_NECRO, NPC_BANSH}, 35.f);
            unsigned hits[sizeof(spots) / sizeof(spots[0])] = {};
            for (Creature* c : nearby)
                if (Invader(bot, c) && c->IsInCombat() && !c->IsMoving())
                    for (unsigned i = 0; i < std::size(spots); ++i)
                        if (c->IsWithinDist3d(spots[i].x, spots[i].y, spots[i].z, 7.f)
                            && c->IsWithinLOS(spots[i].x, spots[i].y, spots[i].z + 1.5f, true))
                            ++hits[i];

            unsigned best = hits[0];
            for (unsigned i = 1; i < std::size(spots); ++i)
            {
                Post const& p = spots[i];
                if (!hits[i] || hits[i] < best || (hits[i] == best && !At(bot, p)) || !SafePost(bot, p))
                    continue;
                // Do not step back out to a caster and strand the approaching
                // melee train beyond the next Consecration.
                if (std::any_of(bot->getAttackers().begin(), bot->getAttackers().end(), [&](Unit* c)
                    {
                        return c->GetVictim() == bot && (c->GetEntry() == NPC_GHOUL || c->GetEntry() == NPC_CRYPT
                            || c->GetEntry() == NPC_ABOMI || c->GetEntry() == NPC_STALK)
                            && Invader(bot, c) && !c->IsWithinDist3d(p.x, p.y, p.z, 8.f);
                    })) continue;
                for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* h = ref->getSource();
                    if (!h || !h->IsAlive() || !h->IsInWorld() || !h->IsInMap(bot) || !PlayerbotAI::IsHeal(h)
                        || !h->IsWithinDist3d(p.x, p.y, p.z, 36.f)
                        || !h->IsWithinLOS(p.x, p.y, p.z + bot->GetCollisionHeight(), true)) continue;
                    best = hits[i];
                    dest = p;
                    break;
                }
            }
        }

        bool Ride(PlayerbotAI* ai, Post const& dest)
        {
            Player* bot = ai->GetBot();
            if (bot->IsMounted())
            {
                if (bot->IsInCombat() || partypos::ReachedPoint2d(bot, dest.x, dest.y, 15.f))
                    ai->Unmount();
                return false;
            }
            if (bot->IsInCombat() || !bot->getAttackers().empty()
                || partypos::ReachedPoint2d(bot, dest.x, dest.y, 60.f)) return false;
            // Do not issue the next movement leg during the mount cast.
            if (bot->IsNonMeleeSpellCasted(false) || bot->HasGCD(nullptr)) return true;
            if (bot->IsMoving()) botmove::Hold(bot, MovementOwner::BossMechanic);
            return ai->DoSpecificAction("check mount state", Event("hyjal transfer"), true);
        }

        constexpr Post TrollDoor{5621.f, -2838.f, 1510.44f};
        // Take the open track used by the bears before the blind western spur.
        // An Advance leg into the spur otherwise bounces between its two ends.
        constexpr Post TrollFork{5584.92f, -2767.48f, 1496.50f};
        bool ApproachTrollFork(PlayerbotAI* ai)
        {
            Player* bot = ai->GetBot();
            return bot->GetPositionX() < TrollFork.x - PostTolerance
                && partypos::ReachedPoint2d(bot, TrollFork.x, TrollFork.y, 24.f)
                && SafePost(bot, TrollFork) && Move(ai, TrollFork);
        }
        // A mounted healer outruns the bears on the long troll approach.
        // Stage on the road until the assigned bear is in front. Never pull
        // a healer back out of cover or away from a bear already taking hits.
        bool StageRearHealer(PlayerbotAI* ai, Coverage const& duty)
        {
            Player* bot = ai->GetBot();
            if (!duty.rear || !duty.patient || !duty.patient->getAttackers().empty()
                || !bot->getAttackers().empty() || bot->GetPositionY() < TrollFork.y - PostTolerance
                || (duty.patient->GetPositionY() < TrollFork.y && !partypos::ReachedPoint2d(duty.patient,
                    TrollFork.x, TrollFork.y, dpsfsm::HealingTargetRange(bot) - PostTolerance))
                || !partypos::ReachedPoint2d(bot, TrollFork.x, TrollFork.y, 24.f)
                || !SafePost(bot, TrollFork)) return false;
            if (!At(bot, TrollFork)) Move(ai, TrollFork);
            else
            {
                if (bot->IsMounted()) ai->Unmount();
                botmove::Hold(bot, MovementOwner::BossMechanic);
            }
            return true;
        }

        constexpr Post Shelter[] = {{5625.f, -2838.f, 1510.36f}, {5625.f, -2836.f, 1510.98f},
                                    {5629.f, -2852.f, 1510.93f}};

        // At the troll huts only. The door and each sheltered spot are
        // mutually visible. Choose against the actual flyers focusing us.
        Post const* AirCover(Player* bot)
        {
            unsigned best = 0;
            Post const* choice = nullptr;
            CreatureList flyers;
            GetCreatureListWithEntryInGrid(flyers, bot, NPC_GARGO, 45.f);
            for (auto const& p : Shelter)
            {
                unsigned blocked = 0;
                for (Creature* c : flyers)
                    if (c->GetVictim() == bot && Invader(bot, c)
                        && !bot->CanReachWithMeleeAttack(c)
                        && !c->IsWithinLOS(p.x, p.y, p.z + bot->GetCollisionHeight(), true))
                        ++blocked;
                if (blocked && (blocked > best || (blocked == best && At(bot, p))) && SafePost(bot, p))
                {
                    best = blocked;
                    choice = &p;
                }
            }
            return choice;
        }

        Player* SupportTank(Player* bot, float range)
        {
            Player* best = nullptr;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsInWorld() || !p->IsInMap(bot) || !p->IsAlive() || p->HasCharmer()
                    || p->IsBeingTeleported() || !PlayerbotAI::IsTank(p) || p->IsStunned()
                    || !bot->IsWithinDistInMap(p, range) || !bot->IsWithinLOSInMap(p, true)) continue;
                if (!best || bot->GetDistance(p) < bot->GetDistance(best)) best = p;
            }
            return best;
        }

        bool RainAdd(Unit* c)
        {
            if (!c || c->GetMapId() != 534 || c->GetEntry() != NPC_INFERNAL || !c->IsInWorld()) return false;
            uint32 const source = c->GetSpawnerGuid().GetEntry();
            return source == NPC_INFERNAL_RELAY || source == NPC_INFERNAL_TARGET;
        }

        // Select from the fight around the hunter, not from a fixed air waypoint.
        // Rear gargoyles stop wherever they engage, including friendly defenders.
        Unit* RearGargoyle(Player* bot)
        {
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby, bot, NPC_GARGO, 85.f);
            Unit* best = nullptr;
            auto priority = [bot](Unit* c)
            {
                // Burn down one flyer instead of keeping each hunter on its
                // first victim. Equal health must break ties the same way.
                return std::make_tuple(!bot->IsWithinDistInMap(c, 35.f), c->GetHealth(), c->GetGUIDLow());
            };
            for (Creature* c : nearby)
                if (Invader(bot, c) && RearSpawn(c) && c->IsInCombat() && bot->CanAttack(c)
                    && PossibleAttackTargetsValue::AllowsDamageTarget(c, bot)
                    && (!best || priority(c) < priority(best))) best = c;
            return best;
        }

        bool Pursue(PlayerbotAI* ai, Unit* enemy)
        {
            Player* bot = ai->GetBot();
            if (bot->IsMounted() && bot->IsWithinDistInMap(enemy, 40.f)) ai->Unmount();
            float minimum, maximum;
            if (!ai->GetSpellRange("auto shot", &maximum, &minimum, enemy)) return false;
            float const distance = std::sqrt(bot->GetDistance(enemy, true, DIST_CALC_NONE));
            if (distance >= minimum && distance <= maximum && bot->IsWithinLOSInMap(enemy, true))
            {
                // In combat the normal single-target rotation owns the shot.
                if (bot->IsInCombat() || bot->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL)
                    || AttackAction::WaitingForTankThreat(ai, bot, enemy)) return false;
                return ai->CastSpell(75, enemy);
            }
            // Finish the long approach before sampling firing positions. Use
            // the common resumable sweep if the flyer cannot be reached directly.
            if (distance > maximum && !partypos::ReachedPoint2d(bot, TrollSide.x, TrollSide.y, 30.f))
                return SafePost(bot, TrollSide) && Move(ai, TrollSide);
            Post shot{};
            auto sweep = encounterstate::SharedStore<partypos::CombatPositionSweep>().Get(
                {reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGUIDLow()},
                WorldTimer::getMSTime());
            return partypos::FindNearestCombatPosition(bot, enemy, minimum + 1.f, maximum - 1.f,
                       shot.x, shot.y, shot.z, false, true, false, false, false, {}, &*sweep)
                && !At(bot, shot) && Move(ai, shot);
        }

        // Only count event abominations. A bear holding ghouls can still
        // relieve the collector, even when generic tank loads look balanced.
        unsigned AbominationLoad(Player* bear)
        {
            unsigned count = 0;
            for (Unit* mob : bear->getAttackers())
                if (mob->GetEntry() == NPC_ABOMI && mob->GetVictim() == bear && Invader(bear, mob))
                    ++count;
            return count;
        }

        constexpr unsigned BearLimit = 3;

        // Only the wave GUIDs supplied by Jaina or Thrall are eligible.
        // A bear meets the pack at the field, before it reaches the paladin.
        Unit* GateAbomination(Player* bot, Post const& road, bool bear)
        {
            auto const* instance = dynamic_cast<instance_mount_hyjal const*>(bot->GetMap()->GetInstanceData());
            if (!instance) return nullptr;
            Unit* best = nullptr;
            for (auto const& guid : instance->GetWaveSpawns())
            {
                if (guid.GetEntry() != NPC_ABOMI) continue;
                Creature* c = bot->GetMap()->GetCreature(guid);
                if (!Invader(bot, c)) continue;
                if (bear)
                {
                    Unit* victim = c->GetVictim();
                    if (victim && victim->IsPlayer() && victim->getClass() == CLASS_DRUID
                        && PlayerbotAI::IsTank(static_cast<Player*>(victim))) continue;
                    if (bot->CanReachWithMeleeAttack(c))
                        return c;
                    if (victim && victim->IsPlayer() && c->CanReachWithMeleeAttack(victim)) continue;
                    if (c->IsInCombat() && victim && victim->IsPlayer()
                        && !c->IsWithinDist3d(road.x, road.y, road.z, 35.f)) continue;
                }
                else
                {
                    if (!c->IsWithinDistInMap(bot, 18.f)) continue;
                    if (best && (best->GetVictim() == bot) != (c->GetVictim() == bot))
                    {
                        if (c->GetVictim() == bot) best = c;
                        continue;
                    }
                }
                if (!best || bot->GetDistance(c) < bot->GetDistance(best)) best = c;
            }
            return best;
        }

        // One-based indices within each eight-wave chapter of SpawnWave.
        constexpr bool BringsAbominations(bool horde, bool second, unsigned wave)
        {
            if (!wave || wave > 8) return false;
            if (horde)
                return second ? wave == 1 || wave == 5 || wave == 8
                              : wave == 1 || wave == 5 || wave >= 7;
            return second ? wave == 2 || wave == 3 || wave >= 6 : wave >= 5;
        }

        void FreeAction(PlayerbotAI* ai)
        {
            Player* bot = ai->GetBot();
            constexpr uint32 potion = 5634, aura = 6615;
            if (bot->isRealPlayer() || bot->HasAura(aura) || bot->IsStunned()
                || bot->IsNonMeleeSpellCasted(false, false, true)) return;
            ItemPrototype const* proto = sObjectMgr.GetItemPrototype(potion);
            if (proto && bot->IsSpellReady(proto->Spells[0].SpellId, proto) && bot->CanUseItem(proto) == EQUIP_ERR_OK)
                partysupply::UseSupplyItemAction(ai).Use(potion);
        }

        Unit* ShareAbomination(Player* bot, unsigned wave)
        {
            constexpr uint32 Growl = 6795;
            bool const horde = Horde(bot);
            auto onDuty = [&](Player* p)
            {
                return !horde || &HordeStation(p, wave) == &HordeCorner;
            };
            auto available = [&](Player* bear)
            {
                return bear->getClass() == CLASS_DRUID && !bear->isRealPlayer() && bear->GetPlayerbotAI()
                    && PlayerbotAI::IsTank(bear) && onDuty(bear) && bear->HasSpell(Growl)
                    && bear->IsSpellReady(Growl) && bear->CanReactInCombat()
                    && (bear->GetShapeshiftForm() == FORM_BEAR || bear->GetShapeshiftForm() == FORM_DIREBEAR);
            };
            if (!available(bot)) return nullptr;
            unsigned const load = AbominationLoad(bot);
            if (load >= BearLimit) return nullptr;

            std::vector<std::tuple<unsigned, uint32, Player*>> bears;
            bears.emplace_back(load, bot->GetGUIDLow(), bot);
            // Both bears rank the same pack. Rescue first, then take the weakest lead.
            std::vector<std::tuple<float, uint32, Unit*>> targets;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || p == bot || !p->IsInWorld() || !p->IsInMap(bot) || !p->IsAlive()
                    || p->IsGameMaster() || p->HasCharmer()) continue;
                if (available(p))
                {
                    unsigned const other = AbominationLoad(p);
                    if (other < BearLimit) bears.emplace_back(other, p->GetGUIDLow(), p);
                }
            }
            auto const* instance = dynamic_cast<instance_mount_hyjal const*>(bot->GetMap()->GetInstanceData());
            if (!instance) return nullptr;
            for (auto const& guid : instance->GetWaveSpawns())
            {
                if (guid.GetEntry() != NPC_ABOMI) continue;
                Creature* mob = bot->GetMap()->GetCreature(guid);
                if (!Invader(bot, mob) || !mob->GetVictim() || !PossibleAttackTargetsValue::AllowsTarget(mob, bot)) continue;
                Unit* victim = mob->GetVictim();
                Player* tank = victim->IsPlayer() && PlayerbotAI::IsTank(static_cast<Player*>(victim))
                    ? static_cast<Player*>(victim) : nullptr;
                if (tank && (tank->getClass() != CLASS_PALADIN || tank->GetGroup() != bot->GetGroup())) continue;
                targets.emplace_back(tank ? tanksplit::ThreatLead(*mob, *tank) : -1.f, mob->GetGUIDLow(), mob);
            }
            if (targets.empty()) return nullptr;
            std::sort(targets.begin(), targets.end());
            std::sort(bears.begin(), bears.end());
            // Reserve one reachable target per ready bear in the same order on each tick.
            for (auto const& slot : bears)
            {
                Player* bear = std::get<2>(slot);
                auto it = targets.begin();
                while (it != targets.end() && !bear->CanReachWithMeleeAttack(std::get<2>(*it))) ++it;
                if (it == targets.end()) continue;
                if (bear == bot) return std::get<2>(*it);
                targets.erase(it);
            }
            return nullptr;
        }

        // First aggro is enough. A healing threat switch must not send the
        // collector back to intercept or require a melee hit to resume the pull.
        bool GateContact(Player* bot)
        {
            Map* map = bot->GetMap();
            encounterstate::Key const key{reinterpret_cast<std::uintptr_t>(map),
                bot->GetInstanceId(), bot->GetGroup()->GetId()};
            auto shift = encounterstate::SharedStore<DefenseShift>().Find(key, WorldTimer::getMSTime());
            if (!shift) return false;
            if (shift->contact) return true;
            for (auto const& guid : shift->incoming)
            {
                Creature* c = map->GetCreature(guid);
                if (!c || c->GetEntry() == NPC_GARGO || c->GetEntry() == NPC_FROST
                    || c->GetEntry() == NPC_INFERNAL || !Invader(bot, c)) continue;
                Unit* victim = c->GetVictim();
                if (victim && victim->IsPlayer() && static_cast<Player*>(victim)->GetGroup() == bot->GetGroup()
                    && c->IsWithinDist3d(HordeIntercept.x, HordeIntercept.y, HordeIntercept.z, 35.f))
                {
                    shift->contact = true;
                    return true;
                }
            }
            return false;
        }

        std::vector<Creature*> Approaching(Player* bot)
        {
            Post const& road = Horde(bot) ? HordeGate : Road;
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby, bot,
                {NPC_GHOUL, NPC_NECRO, NPC_ABOMI, NPC_BANSH, NPC_CRYPT, NPC_STALK}, 45.f);
            std::vector<Creature*> result;
            for (Creature* c : nearby)
                if (Invader(bot, c) && c->IsWithinDist3d(road.x, road.y, road.z, 17.f))
                    result.push_back(c);
            return result;
        }
    }

    bool HealDuty(Player* bot, Player*& patient, bool& dedicated)
    {
        if (!HoldingGate(bot) || !PlayerbotAI::IsHeal(bot) || bot->isRealPlayer()) return false;
        unsigned const wave = bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        if (wave > 8) return false;
        Coverage const duty = CoverageFor(bot, wave != 0);
        patient = duty.patient;
        // Wave assignments guide positioning and tank upkeep, never exclude
        // injured teammates. Exclusive healing is reserved for boss combat.
        dedicated = !wave && patient && duty.primary && !patient->getAttackers().empty()
            && bot->IsWithinDistInMap(patient, dpsfsm::HealingTargetRange(bot))
            && bot->IsWithinLOSInMap(patient, true);
        return true;
    }

    bool Swarmed(Player* bot)
    {
        return bot && bot->GetMapId() == 534 && bot->HasAura(31306) && !bot->isRealPlayer();
    }

    bool BlocksSwarmHeal(Player* bot, SpellEntry const* spell, Unit* target)
    {
        if (!spell || !Swarmed(bot)) return false;
        // Triggered heals whose parent spell has no direct or periodic heal effect.
        switch (sSpellMgr.GetFirstSpellInChain(spell->Id))
        {
            case 740:   // Tranquility
            case 974:   // Earth Shield
            case 5394:  // Healing Stream Totem
            case 33076: // Prayer of Mending
                return true;
            case 20473: // Holy Shock can also deal damage.
                return !target || bot->CanAssist(target);
        }
        return PlayerbotAI::IsHealSpell(spell);
    }

    unsigned SwarmDamage(Player* healer)
    {
        // 31306 effect 3 deals 4249 + 1..1501 before mitigation.
        return Alliance(healer) && healer->IsInCombat()
            && healer->GetMap()->GetInstanceData()->GetData(TYPE_ANETHERON) == IN_PROGRESS ? 5750u : 0u;
    }

    bool Invader(Player* bot, Unit* enemy)
    {
        if (!enemy || enemy->GetMapId() != 534 || !HoldingGate(bot) || !enemy->IsCreature()
            || !enemy->IsInWorld() || !enemy->IsInMap(bot) || !enemy->IsAlive()
            || enemy->GetCombatManager().IsInEvadeMode() || !static_cast<Creature*>(enemy)->IsTemporarySummon())
            return false;
        auto const source = enemy->GetSpawnerGuid();
        bool const horde = Horde(bot);
        uint32 const leader = horde ? NPC_THRALL : NPC_JAINA;
        switch (enemy->GetEntry())
        {
            case NPC_GHOUL: case NPC_NECRO: case NPC_ABOMI: case NPC_BANSH: case NPC_CRYPT:
                return source.GetEntry() == leader;
            case NPC_STALK: case NPC_GARGO: case NPC_FROST:
                return horde && source.GetEntry() == NPC_THRALL;
            case NPC_INFERNAL:
                return horde && (source.GetEntry() == NPC_INFERNAL_RELAY || source.GetEntry() == NPC_INFERNAL_TARGET);
            case 17902: case 17903: case 17967: // Skeletons and carrion beetles
                if (source.GetEntry() == NPC_NECRO || source.GetEntry() == NPC_CRYPT)
                    if (Creature* owner = bot->GetMap()->GetCreature(source))
                        return owner->GetSpawnerGuid().GetEntry() == leader;
                return false;
            default: return false;
        }
    }

    static bool SafeRainShot(Player* bot, Unit* enemy)
    {
        if (!RainAdd(enemy) || !HordeWave(bot) || !Invader(bot, enemy) || !enemy->IsInCombat()
            || !bot->GetPlayerbotAI() || bot->GetPlayerbotAI()->IsMelee(bot)
            || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)) return false;
        Player* tank = SupportTank(bot, 12.f);
        return tank && enemy->GetVictim() != bot && bot->IsWithinDistInMap(enemy, 30.f)
            && bot->IsWithinLOSInMap(enemy, true) && tank->IsWithinDistInMap(enemy, 30.f)
            && tank->IsWithinLOSInMap(enemy, true);
    }

    bool AllowsRainDamage(Player* bot, Unit* enemy)
    {
        if (!RainAdd(enemy) || !HordeWave(bot) || !Invader(bot, enemy) || PlayerbotAI::IsTank(bot)) return true;
        Unit* victim = enemy->GetVictim();
        if (victim && victim->IsPlayer() && static_cast<Player*>(victim)->GetGroup() == bot->GetGroup()
            && PlayerbotAI::IsTank(static_cast<Player*>(victim)) && victim->CanReachWithMeleeAttack(enemy))
            return true;
        return SafeRainShot(bot, enemy);
    }

    bool StalkerWave(Player* bot)
    {
        if (!Horde(bot) || bot->GetMap()->GetInstanceData()->GetData(TYPE_KAZROGAL) != DONE) return false;
        unsigned const wave = bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        return wave >= 4 && wave <= 8;
    }

    bool NeedsElements(Player* bot, Unit* enemy)
    {
        return enemy && enemy->GetEntry() == NPC_STALK && enemy->IsInCombat() && Invader(bot, enemy);
    }

    Player* SlowMage(Player* bot)
    {
        Post const& road = Horde(bot) ? HordeGate : Road;
        Player* chosen = nullptr;
        for (GroupReference* it = bot->GetGroup()->GetFirstMember(); it; it = it->next())
        {
            Player* p = it->getSource();
            if (p && p->getClass() == CLASS_MAGE && (!chosen || p->GetGUIDLow() < chosen->GetGUIDLow())
                && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && p->GetPlayerbotAI()
                && p->IsWithinDist3d(road.x, road.y, road.z, 35.f)
                && encountercombat::HasImprovedBlizzard(p)) chosen = p;
        }
        return chosen;
    }

    bool ReserveRedirect(Player* bot)
    {
        if (!ActiveEncounter(bot) || bot->getClass() != CLASS_HUNTER
            || bot->GetMap()->GetInstanceData()->GetData(TYPE_WINTERCHILL) != DONE || !Assign(bot).fire)
            return false;
        // Three redirects cover a 120 s cooldown at 50-55 s intervals.
        // Spare hunters retain their ordinary opening redirect to the MT.
        unsigned earlier = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* p = ref->getSource();
            if (p && p->getClass() == CLASS_HUNTER && p->GetGUIDLow() < bot->GetGUIDLow()
                && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && !p->isRealPlayer()
                && p->HasSpell(34477) && ++earlier == 3) return false;
        }
        return true;
    }

    Unit* InfernalFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)) return nullptr;
        if (Horde(bot))
        {
            unsigned const wave = bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
            if (!wave) return nullptr;
            Post const& station = HordeStation(bot, wave);
            if (&station == &TrollSide) return RearGargoyle(bot);
            bool const rear = &station == &Camp;
            if (!rear && wave == 5 && !ai->IsMelee(bot))
            {
                // Split opening fire on the casters, without granting any
                // threat exemption. The regular damage layer still owns AoE.
                CreatureList nearby;
                GetCreatureListWithEntryInGrid(nearby, bot, NPC_NECRO, 35.f);
                std::vector<Creature*> exposed;
                bool saveHealer = false;
                for (Creature* c : nearby)
                {
                    if (!Invader(bot, c) || !c->IsInCombat() || !bot->CanAttack(c)
                        || !PossibleAttackTargetsValue::IgnoresThreat(c)
                        || !PossibleAttackTargetsValue::AllowsDamageTarget(c, bot)
                        || !bot->IsWithinLOSInMap(c, true)) continue;
                    Unit* victim = c->GetVictim();
                    Player* p = victim && victim->IsPlayer() ? static_cast<Player*>(victim) : nullptr;
                    bool const healer = p && PlayerbotAI::IsHeal(p);
                    if (!healer && (saveHealer || (p && !PlayerbotAI::IsTank(p)))) continue;
                    if (healer && !saveHealer)
                    {
                        exposed.clear();
                        saveHealer = true;
                    }
                    exposed.push_back(c);
                }
                if (!exposed.empty())
                {
                    std::sort(exposed.begin(), exposed.end(), [](Creature* a, Creature* b)
                        { return a->GetGUIDLow() < b->GetGUIDLow(); });
                    return exposed[bot->GetGUIDLow() % exposed.size()];
                }
            }
            if (!rear && (ai->IsMelee(bot)
                || wave != (bot->GetMap()->GetInstanceData()->GetData(TYPE_KAZROGAL) == DONE ? 2u : 6u)))
                return nullptr;
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby, bot, {NPC_FROST, NPC_GARGO, NPC_INFERNAL}, 55.f);
            // Spread ranged players across reachable rain adds. Keep the
            // air-wave ordering outside rain waves, including frost wyrms.
            std::vector<Creature*> rain;
            for (Creature* c : nearby)
                if (rear && RainAdd(c) && c->IsInCombat() && Invader(bot, c) && bot->CanAttack(c)
                    && bot->IsWithinDistInMap(c, 30.f) && bot->IsWithinLOSInMap(c, true)
                    && PossibleAttackTargetsValue::AllowsDamageTarget(c, bot)) rain.push_back(c);
            if (!rain.empty())
            {
                std::sort(rain.begin(), rain.end(), [](Creature* a, Creature* b)
                { return a->GetGUIDLow() < b->GetGUIDLow(); });
                unsigned count;
                return rain[BackLineRank(bot, false, count) % rain.size()];
            }
            Creature* best = nullptr;
            auto priority = [](Creature* c)
            {
                return std::make_tuple(c->GetEntry() != NPC_FROST, c->GetHealth(), c->GetGUIDLow());
            };
            for (Creature* c : nearby)
                if (!RainAdd(c) && Invader(bot, c) && RearSpawn(c) == rear
                    && c->IsInCombat() && bot->IsWithinLOSInMap(c, true)
                    && (!best || priority(c) < priority(best))) best = c;
            return best;
        }
        if (!ActiveEncounter(bot) || bot->GetMap()->GetInstanceData()->GetData(TYPE_WINTERCHILL) != DONE) return nullptr;
        Creature* boss = Boss(bot);
        if (!boss) return nullptr;
        std::vector<Unit*> adds;
        Infernals(bot, boss, adds);
        Unit* best = nullptr;
        for (Unit* add : adds)
            if ((!best || add->GetHealth() < best->GetHealth())
                && PossibleAttackTargetsValue::AllowsDamageTarget(add, bot)
                && !AttackAction::WaitingForTankThreat(ai, bot, add))
                best = add;
        return best;
    }

    bool FireGearFor(Player* bot)
    {
        return bot && bot->IsInWorld() && bot->GetMapId() == 534 && bot->GetGroup()
            && bot->getClass() == CLASS_DRUID && bot->IsWithinDist3d(Road.x, Road.y, Road.z, 155.f)
            && FireTank(bot) == bot;
    }

    bool StageForBoss(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!Alliance(bot) || bot->IsInCombat() || bot->HasCharmer()
            || bot->GetMap()->GetInstanceData()->GetData(TYPE_WINTERCHILL) != DONE) return false;
        auto& world = bot->GetMap()->GetVariableManager();
        if (world.GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES)
            || world.GetVariable(WORLD_STATE_MOUNT_HYJAL_ENEMYCOUNT) != 1) return false;
        Post const* seat = &Center;
        if (PlayerbotAI::IsTank(bot))
        {
            Tanks const tanks = Assign(bot);
            // The free fire bear stages centrally until the marked player is known.
            if (bot == tanks.main) seat = &MainSeat;
        }
        else if (PlayerbotAI::IsHeal(bot) || !ai->IsMelee(bot))
            seat = RaidSeat(bot, PlayerbotAI::IsHeal(bot));
        if (!seat || !SafePost(bot, *seat)) return false;
        if (!At(bot, *seat)) return Move(ai, *seat);
        botmove::Hold(bot, MovementOwner::BossMechanic);
        return false;
    }

    bool IdleRebirth(Player* bot)
    {
        if (!HoldingGate(bot) || bot->getClass() != CLASS_DRUID || bot->HasCharmer()
            || !bot->IsAlive() || !bot->getAttackers().empty()) return false;
        auto& world = bot->GetMap()->GetVariableManager();
        if (world.GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES))
            return !world.GetVariable(WORLD_STATE_MOUNT_HYJAL_ENEMYCOUNT);
        if (Horde(bot) || world.GetVariable(WORLD_STATE_MOUNT_HYJAL_ENEMYCOUNT) > 1) return false;
        Creature* boss = Boss(bot);
        if (!boss) return true;
        Tanks const tanks = Assign(bot);
        return bot != tanks.main && (boss->GetEntry() != NPC_ANETHERON || bot != tanks.fire);
    }

    bool ReserveFreeAction(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_PALADIN || bot->isRealPlayer()
            || !HoldingGate(bot) || !PlayerbotAI::IsTank(bot)) return false;
        Map* map = bot->GetMap();
        unsigned const wave = map->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        if (!wave || wave > 8) return false;
        bool const horde = Horde(bot);
        bool const second = map->GetInstanceData()->GetData(horde ? TYPE_KAZROGAL : TYPE_WINTERCHILL) == DONE;
        return BringsAbominations(horde, second, wave) || BringsAbominations(horde, second, wave + 1);
    }

    bool HoldingGate(Player* bot)
    {
        // Spawning the boss resets WAVES before it reaches the gate.
        // ENABLE lasts until the kill or reset, including that approach.
        return Alliance(bot) || Horde(bot);
    }

    // The gossip starts the event before the first hostile action. Do not wait
    // for a hostile target or a pull order to leave Jaina's side.
    bool HordeWave(Player* bot)
    {
        if (!Horde(bot)) return false;
        unsigned const wave = bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        return wave && wave <= 8;
    }

    bool Approach(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!HoldingGate(bot) || bot->IsInCombat() || bot->HasCharmer() || !bot->IsAlive()
            || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY())) return false;
        unsigned const wave = bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        // Leave Thrall together before starting a meal or another buff. Tanks
        // resume their own approach well before the back line is reached.
        if (wave == 1 && Horde(bot) && !partypos::ReachedPoint2d(bot, HordeRear.x, HordeRear.y, 45.f))
        {
            if (Ride(ai, HordeRear)) return true;
            return SafePost(bot, HordeRear) && Move(ai, HordeRear);
        }
        if (!dpsfsm::IsNonCombatRecovery(ai)) return false;
        if (Horde(bot) && wave && wave <= 8)
        {
            bool returning = false;
            Coverage const duty = PlayerbotAI::IsHeal(bot) ? CoverageFor(bot, true) : Coverage{};
            auto const& station = HordeStation(bot, wave, &returning, &duty);
            if (&station == &TrollSide && StageRearHealer(ai, duty)) return true;
            bool const opening = !returning && &station == &HordeCorner && bot->getClass() == CLASS_PALADIN;
            if (&station == &TrollSide && PlayerbotAI::IsHeal(bot) && ApproachTrollFork(ai)) return true;
            if (Ride(ai, opening ? HordeIntercept : station)) return true;
            if (opening)
                return !partypos::ReachedPoint2d(bot, HordeIntercept.x, HordeIntercept.y, 30.f)
                    && SafePost(bot, HordeIntercept) && Move(ai, HordeIntercept);
            if (&station == &TrollSide && (PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)))
                return !At(bot, TrollDoor) && SafePost(bot, TrollDoor) && Move(ai, TrollDoor);
            if (&station == &TrollSide && bot->getClass() == CLASS_HUNTER)
                if (Unit* enemy = RearGargoyle(bot))
                    return Pursue(ai, enemy);
            return !At(bot, station) && SafePost(bot, station) && Move(ai, station);
        }
        if (!wave || wave > 8 || partypos::ReachedPoint2d(bot, Road.x, Road.y, 35.f)) return false;
        bool const tank = PlayerbotAI::IsTank(bot);
        auto const& post = !tank ? Rear : bot->getClass() == CLASS_PALADIN ? Road
            : CasterWave(bot, wave) ? Corner : Inside;
        return SafePost(bot, post) && Move(ai, post);
    }

    Unit* StunSource(Player* bot)
    {
        if (bot->getClass() != CLASS_PALADIN || !bot->IsStunned() || !PlayerbotAI::IsTank(bot)) return nullptr;
        SpellAuraHolder* stun = bot->GetSpellAuraHolder(31610);
        Unit* source = stun ? stun->GetCaster() : nullptr;
        return source && source->GetEntry() == NPC_ABOMI && Invader(bot, source) ? source : nullptr;
    }

    bool OverloadsBear(Player* bot, Unit* enemy, unsigned& added)
    {
        if (enemy->GetEntry() != NPC_ABOMI || enemy->GetVictim() == bot || !Invader(bot, enemy)) return false;
        ++added;
        return AbominationLoad(bot) + added > BearLimit;
    }

    bool DeferPickup(Player* bot, Unit* enemy)
    {
        if (bot->getClass() == CLASS_DRUID && enemy->GetEntry() == NPC_GARGO && Invader(bot, enemy))
        {
            Unit* victim = enemy->GetVictim();
            if (!victim || victim == bot) return false;
            // Let the hunters shoot airborne casters. Rescue once they close
            // on the party, without pulling them back off the other bear.
            if (victim->IsPlayer() && victim->getClass() == CLASS_DRUID
                && PlayerbotAI::IsTank(static_cast<Player*>(victim))) return true;
            return !enemy->CanReachWithMeleeAttack(victim) && !bot->CanReachWithMeleeAttack(enemy);
        }
        if (bot->getClass() != CLASS_DRUID || enemy->GetEntry() != NPC_ABOMI
            || enemy->GetVictim() == bot || !Invader(bot, enemy)) return false;
        if (AbominationLoad(bot) >= BearLimit) return true;
        // A secured paladin target belongs in the handoff pass, never in rescue.
        Unit* victim = enemy->GetVictim();
        return victim && victim->IsPlayer() && victim->getClass() == CLASS_PALADIN
            && PlayerbotAI::IsTank(static_cast<Player*>(victim));
    }

    Unit* AbominationHandoff(Player* bot)
    {
        if (!HoldingGate(bot)) return nullptr;
        unsigned const wave = bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        if (!wave || wave > 8) return nullptr;
        return ShareAbomination(bot, wave);
    }

    Player* Owner(Player* bot, Unit* enemy, bool* canAssist)
    {
        if (!bot || !enemy || enemy->GetMapId() != 534 || !enemy->IsCreature() || !enemy->IsInCombat()
            || !enemy->IsAlive() || !enemy->IsInMap(bot)) return nullptr;
        // Once a bear has actually taken one, do not balance it back to the
        // paladin. Losing the victim immediately releases the claim for rescue.
        if (enemy->GetEntry() == NPC_ABOMI)
        {
            Unit* victim = enemy->GetVictim();
            if (!victim || !victim->IsPlayer() || victim->getClass() != CLASS_DRUID
                || !victim->IsAlive() || !Invader(bot, enemy)) return nullptr;
            Player* bear = static_cast<Player*>(victim);
            return bear->GetGroup() == bot->GetGroup() && PlayerbotAI::IsTank(bear) ? bear : nullptr;
        }
        if (Horde(bot))
        {
            if ((enemy->GetEntry() == NPC_KAZROGAL || enemy->GetEntry() == NPC_AZGALOR)
                && enemy->GetSpawnerGuid().GetEntry() == NPC_THRALL)
            {
                if (canAssist) *canAssist = true;
                return Assign(bot).main;
            }
            if (enemy->GetEntry() == NPC_LESSER_DOOMGUARD) return Assign(bot).fire;
            return nullptr;
        }
        if (!ActiveEncounter(bot)) return nullptr;
        auto const source = enemy->GetSpawnerGuid().GetEntry();
        switch (enemy->GetEntry())
        {
            case NPC_WINTERCHILL: case NPC_ANETHERON:
                if (source != NPC_JAINA) return nullptr;
                if (Player* main = Assign(bot).main)
                {
                    if (canAssist) *canAssist = true;
                    return main;
                }
                return nullptr;
            case NPC_TOWERING_INFERNAL:
                return source == NPC_ANETHERON ? Assign(bot).fire : nullptr;
            default: return nullptr;
        }
    }

    bool TankTargets(Player* bot, std::vector<Unit*>& targets)
    {
        if (!ActiveEncounter(bot)) return false;
        Creature* boss = Boss(bot);
        if (!boss) return false;
        Tanks const tanks = Assign(bot);
        if (boss->GetEntry() == NPC_ANETHERON && tanks.fire == bot)
        {
            Infernals(bot, boss, targets);
            return true;
        }
        if (targets.empty()) targets.push_back(boss);
        return true;
    }

    bool Preparing(Player* bot)
    {
        return HoldingGate(bot) && bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES)
            && PlayerbotAI::IsTank(bot) && At(bot, Horde(bot) ? HordeGate : Road)
            && (Horde(bot) ? GateContact(bot) : !Approaching(bot).empty());
    }

    // Frost Breath snapshots the cast target's position on completion. During
    // the gap between casts keep the current victim apart, even across waves.
    static Creature* BreathSource(Player* bot)
    {
        auto const* instance = dynamic_cast<instance_mount_hyjal const*>(bot->GetMap()->GetInstanceData());
        if (!instance) return nullptr;
        for (ObjectGuid const& guid : instance->GetWaveSpawns())
        {
            if (guid.GetEntry() != NPC_FROST) continue;
            Creature* wyrm = bot->GetMap()->GetCreature(guid);
            if (!Invader(bot, wyrm) || !wyrm->IsInCombat()) continue;
            Spell* cast = wyrm->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (cast && cast->m_spellInfo->Id == 31688
                ? cast->m_targets.getUnitTargetGuid() == bot->GetObjectGuid()
                : wyrm->GetVictim() == bot) return wyrm;
        }
        return nullptr;
    }

    static bool SeparateBreath(PlayerbotAI* ai, Creature* wyrm)
    {
        Player* bot = ai->GetBot();
        auto alone = [bot](float x, float y, float gap)
        {
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (p && p != bot && p->IsAlive() && p->IsInMap(bot) && !p->IsGameMaster()
                    && p->GetDistance2d(x, y) < gap) return false;
            }
            return true;
        };
        if (alone(bot->GetPositionX(), bot->GetPositionY(), 9.f))
        {
            botmove::Hold(bot, MovementOwner::BossMechanic);
            return false;
        }
        Post exit{};
        auto isolated = [&](float x, float y, float)
        {
            return bot->GetDistance2d(x, y) <= 17.f && alone(x, y, 11.f);
        };
        if (!partypos::FindNearestCombatPosition(bot, wyrm, 0.f, 42.f, exit.x, exit.y, exit.z,
                false, false, false, false, false, isolated)) return false;
        if (bot->IsNonMeleeSpellCasted(false, false, true)) bot->InterruptNonMeleeSpells(false);
        return Move(ai, exit);
    }

    bool Defend(PlayerbotAI* ai, encountercombat::WavePost& post)
    {
        Player* bot = ai->GetBot();
        if (!HoldingGate(bot)) return false;
        bool const horde = Horde(bot);
        Post const& road = horde ? HordeGate : Road;
        Map* map = bot->GetMap();
        unsigned const wave = map->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        if (!wave || wave > 8) { post = {}; return !horde && !wave && BossPosition(ai); }
        bool const second = map->GetInstanceData()->GetData(horde ? TYPE_KAZROGAL : TYPE_WINTERCHILL) == DONE;
        if (horde)
            if (Creature* wyrm = BreathSource(bot)) return SeparateBreath(ai, wyrm);
        bool returning = false;
        Coverage const duty = horde && PlayerbotAI::IsHeal(bot) ? CoverageFor(bot, true) : Coverage{};
        Post const* station = horde ? &HordeStation(bot, wave, &returning, &duty) : nullptr;
        bool const response = station == &TrollSide || station == &Camp;
        unsigned const serial = wave + (horde ? 18 : 0) + (second ? 9 : 0)
            + (response ? 36 : returning ? 72 : 0);
        if (post.instance != bot->GetInstanceId() || post.wave != serial)
            post = {bot->GetInstanceId(), serial, false, false};

        // SpawnWave lists necromancers/banshees in these waves only.
        bool const caster = !horde && CasterWave(bot, wave);
        bool const tank = PlayerbotAI::IsTank(bot);
        bool const collector = tank && bot->getClass() == CLASS_PALADIN;
        bool const frontAir = horde && wave == (second ? 2u : 6u);
        bool const layingField = collector && !post.field && !returning && !response && !frontAir;
        // On ranged waves break sight as soon as the field is down.
        bool const pullToCover = horde && collector && !returning && !response
            && (second ? wave == 1 || wave == 5 || wave == 6 || wave == 8
                       : wave == 1 || wave == 3 || wave == 4 || wave == 5 || wave == 8);
        // Do not ride past a bear fighting on the approach to the trolls.
        // Keep cover and the return after clearing ahead of escort movement.
        Post const* shelter = station == &TrollSide && bot->getClass() != CLASS_HUNTER ? AirCover(bot) : nullptr;
        if (!shelter && !returning && duty.patient && !duty.patient->getAttackers().empty())
        {
            float const range = dpsfsm::HealingTargetRange(bot);
            bool const covered = bot->IsWithinDistInMap(duty.patient, range) && bot->IsWithinLOSInMap(duty.patient, true);
            if (!covered)
            {
                if (station == &TrollSide && duty.patient->GetPositionY() < TrollFork.y
                    && ApproachTrollFork(ai)) return false;
                dpsfsm::EscortHealingTarget(ai, duty.patient, range - PostTolerance, PostTolerance);
                return false;
            }
            if (response && bot->IsMounted()) ai->Unmount();
            if (response && SafePost(bot, {bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()}))
            {
                botmove::Hold(bot, MovementOwner::BossMechanic);
                return false;
            }
        }
        if (!shelter && station == &TrollSide && StageRearHealer(ai, duty)) return false;
        if (!shelter && station == &TrollSide && PlayerbotAI::IsHeal(bot) && ApproachTrollFork(ai))
            return false;
        if (horde && Ride(ai, layingField ? road : *station)) return true;
        if (station == &TrollSide)
        {
            if (shelter)
            {
                if (!At(bot, *shelter))
                {
                    bool const moving = Move(ai, *shelter);
                    return moving && !PlayerbotAI::IsHeal(bot);
                }
                botmove::Hold(bot, MovementOwner::BossMechanic);
                return false;
            }
            if (tank || PlayerbotAI::IsHeal(bot)) station = &TrollDoor;
        }
        if (horde && !tank && !PlayerbotAI::IsHeal(bot))
            for (Unit* c : bot->getAttackers())
                if (RainAdd(c) && c->GetVictim() == bot && Invader(bot, c))
                {
                    dpsfsm::SuspendOffense(bot, true);
                    if (Player* pickup = SupportTank(bot, 36.f))
                    {
                        Post const handoff{pickup->GetPositionX(), pickup->GetPositionY(), pickup->GetPositionZ()};
                        if (!partypos::ReachedPoint2d(bot, handoff.x, handoff.y, 4.f) && SafePost(bot, handoff))
                            return Move(ai, handoff);
                    }
                    break;
                }
        if (station == &TrollSide && bot->getClass() == CLASS_HUNTER)
            if (Unit* enemy = RearGargoyle(bot))
                return Pursue(ai, enemy);
        Unit* pursuit = nullptr;
        if (tank && !response && !returning)
        {
            if (collector)
            {
                pursuit = GateAbomination(bot, road, false);
                // Do not spend the next pack's cooldown on a straggler.
                if (pursuit && BringsAbominations(horde, second, wave)) FreeAction(ai);
            }
            else if (bot->getClass() == CLASS_DRUID && !post.arrived && !AbominationLoad(bot))
            {
                if (Unit* add = GateAbomination(bot, road, true))
                {
                    // Let the ordinary tank FSM pick up and taunt on contact.
                    if (bot->CanReachWithMeleeAttack(add))
                    {
                        post.arrived = true;
                        return false;
                    }
                    if (!SafePost(bot, road)) return false;
                    if (!At(bot, road)) return Move(ai, road);
                    botmove::Hold(bot, MovementOwner::BossMechanic);
                    return false;
                }
            }
        }
        if (layingField)
        {
            bool const intercept = horde && !GateContact(bot);
            Post const& point = intercept ? HordeIntercept : road;
            if (!SafePost(bot, point)) return false;
            if (!At(bot, point)) return Move(ai, point, intercept ? nullptr : pursuit);
            botmove::Hold(bot, MovementOwner::BossMechanic);
            if (intercept) return false;
            uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "consecration")->Get();
            DynamicObject* field = id ? bot->GetDynObject(id) : nullptr;
            if (field && field->IsInWorld() && field->GetDuration() && At(field, road))
            {
                post.field = true;
                sLog.outDebug("[HYJAL-GATE] instance=%u wave=%u tank=%u field=%u cover=%u",
                    post.instance, serial, bot->GetGUIDLow(), id, unsigned(caster));
            }
            else
            {
                if (!id || !bot->IsSpellReady(id) || !Preparing(bot)) return false;
                SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(id);
                if (!spell || !dpsfsm::CanStartDamageArea(bot, spell, bot) || !ai->CastSpell(id, bot))
                    return false;
                if (!pullToCover) return true;
                post.field = true;
                if (SafePost(bot, HordeCorner)) Move(ai, HordeCorner, pursuit);
                return true;
            }
        }
        if (pullToCover && post.field && !post.arrived && !At(bot, HordeCorner))
            return SafePost(bot, HordeCorner) && Move(ai, HordeCorner, pursuit);

        // Assemble behind the tanks. Melee may close after contact, while
        // tanks and the back line keep their posts during the wave.
        bool const melee = !tank && ai->IsMelee(bot) && !PlayerbotAI::IsHeal(bot);
        // Only the response team may chase away from its post. Ground tanks
        // must stay within reach of the rear healers even when casters stop short.
        bool cover = false;
        if (horde && !response && !tank)
            for (Unit* c : bot->getAttackers())
                if ((c->GetEntry() == NPC_NECRO || c->GetEntry() == NPC_BANSH
                        || (frontAir && c->GetEntry() == NPC_GARGO && !c->CanReachWithMeleeAttack(bot)))
                    && c->GetVictim() == bot && Invader(bot, c)
                    && !c->IsWithinDist3d(HordeCorner.x, HordeCorner.y, HordeCorner.z, 7.f))
                {
                    cover = true;
                    break;
                }
        bool const gatherRain = station == &Camp && tank
            && std::any_of(bot->getAttackers().begin(), bot->getAttackers().end(),
                [bot](Unit* c) { return RainAdd(c) && c->GetVictim() == bot && Invader(bot, c); });
        if (!cover && !gatherRain && (melee || response) && post.arrived && bot->IsInCombat()) return false;
        if (!horde) station = tank ? TankPost(bot, caster) : &Rear;
        if (!station) return false;
        // On a melee-only approach stay on the field, even before combat starts.
        bool const holdField = horde && collector && post.field && !pullToCover;
        Post dest = cover ? HordeCorner : holdField ? road : *station;
        if (horde && tank && !response && bot->IsInCombat())
        {
            // Only drag the pack under the gate tower for a ranged attacker.
            // Keep an already collected ground pack where it was intercepted.
            CreatureList ranged;
            GetCreatureListWithEntryInGrid(ranged, bot, {NPC_NECRO, NPC_BANSH, NPC_GARGO}, 45.f);
            bool const needsCover = std::any_of(ranged.begin(), ranged.end(), [bot](Creature* c)
            {
                Unit* victim = c->GetVictim();
                return victim && Invader(bot, c) && !c->CanReachWithMeleeAttack(victim)
                    && !c->IsWithinDist3d(HordeCorner.x, HordeCorner.y, HordeCorner.z, 7.f);
            });
            if (needsCover) dest = HordeCorner;
            if (!needsCover && partypos::ReachedPoint2d(bot, HordeCorner.x, HordeCorner.y, 30.f)
                && std::any_of(bot->getAttackers().begin(), bot->getAttackers().end(), [bot](Unit* c)
                    { return c->GetVictim() == bot && Invader(bot, c) && bot->CanReachWithMeleeAttack(c); }))
                dest = {bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()};
            else if (!frontAir && post.arrived)
                GatherAtCasters(bot, dest);
        }
        bool const healer = !tank && PlayerbotAI::IsHeal(bot);
        if (caster && healer && bot->IsInCombat())
        {
            // A nominally close post can be blind around a gate pillar.
            // Let the usual healer correction take over if no safe post sees the tank.
            Player* collectorTank = nullptr;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* p = ref->getSource();
                if (!p || !p->IsInWorld() || !p->IsInMap(bot) || !p->IsAlive() || !p->IsInCombat()
                    || !PlayerbotAI::IsTank(p)) continue;
                if (!collectorTank || p->getClass() == CLASS_PALADIN) collectorTank = p;
                if (p->getClass() == CLASS_PALADIN) break;
            }
            if (collectorTank && (!partypos::AdjustForLos(bot, map, collectorTank, dest.x, dest.y, dest.z)
                || !collectorTank->IsWithinDist3d(dest.x, dest.y, dest.z, dpsfsm::HealingTargetRange(bot))
                || (At(bot, dest) && !bot->IsWithinLOSInMap(collectorTank, true))))
                return false;
        }
        if (!returning && duty.patient && !duty.patient->getAttackers().empty() && !cover
            && (!duty.patient->IsWithinDist3d(dest.x, dest.y, dest.z, dpsfsm::HealingTargetRange(bot))
                || !partypos::SlotHasLosTo(duty.patient, bot, dest.x, dest.y, dest.z))) return false;
        if (!SafePost(bot, dest)) return false;
        // A wider settling radius lets a tank drift back into the casters' sight.
        float const tolerance = post.arrived && !cover && !(horde && tank) && !(caster && (tank || healer)) ? 3.f : PostTolerance;
        if (!partypos::ReachedPoint2d(bot, dest.x, dest.y, tolerance))
        {
            bool const moving = Move(ai, dest, pursuit);
            return moving && !healer;
        }
        post.arrived = true;
        botmove::Hold(bot, MovementOwner::BossMechanic);
        if (bot->getClass() == CLASS_MAGE && !bot->IsNonMeleeSpellCasted(false) && SlowMage(bot) == bot)
        {
            auto adds = Approaching(bot);
            if (encountercombat::TryChaseSlow(ai, adds)) return true;
            if (!adds.empty() && encountercombat::TryBlizzardSlow(ai, adds, road.x, road.y, road.z, true))
                return true;
        }
        return false;
    }
}
