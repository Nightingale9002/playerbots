#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/EncounterSpread.h"

#include "playerbot/BotMovement.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/HealingThreatPause.h"
#include "playerbot/TankPullOrders.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/paladin/PaladinAuraPolicy.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/actions/PartyPositionActions.h"
#include "playerbot/strategy/actions/PullActions.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "Spells/SpellAuras.h"
#include "Spells/SpellMgr.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <vector>

namespace ai::hydross
{
    namespace
    {
        constexpr uint32 MapId = 548;
        constexpr uint32 BossEntry = 21216;
        constexpr uint32 PureSpawn = 22035;
        constexpr uint32 TaintedSpawn = 22036;
        constexpr uint32 Corruption = 37961;
        constexpr std::array<uint32, 6> IceMarks = {38215, 38216, 38217, 38218, 38231, 40584};
        constexpr std::array<uint32, 6> NatureMarks = {38219, 38220, 38221, 38222, 38230, 40583};
        constexpr uint32 MarkIntervalMs = 15000;
        constexpr unsigned TransitionMark = 3;
        constexpr uint32 DelayAfterThirdMarkMs = MarkIntervalMs - 10000;

        // Cleansing Field helper (21934). Keep tank seats clear of the field edge
        // by more than Hydross's observed melee follow distance.
        constexpr float FieldX = -239.715f;
        constexpr float FieldY = -366.440f;
        constexpr float FloorZ = -0.745f;
        constexpr spread::Point IceSeat{FieldX + 4.0f, FieldY + 12.0f, FloorZ};
        constexpr spread::Point NatureSeat{-227.79f, -328.83f, -3.88f};
        // Wait just inside the field along the returning bear's route, then pull to IceSeat.
        constexpr spread::Point IcePickupSeat{-234.26f, -349.73f, -0.83f};
        constexpr spread::Point NaturePickupSeat{-229.14f, -333.19f, -3.53f};
        constexpr spread::Point IceAddSeat{-227.70f, -357.80f, -1.04f};
        constexpr spread::Point NatureAddSeat{-236.00f, -332.00f, -2.43f};
        constexpr float SwitchRadius = 20.0f;
        constexpr float Arrival = 1.5f;
        constexpr float ArenaRadius = 90.0f;
        constexpr float SpawnSearchRadius = 36.0f;

        bool InArena(Player* bot)
        {
            return bot && bot->GetMapId() == MapId && bot->GetGroup()
                && partypos::ReachedPoint2d(bot, FieldX, FieldY, ArenaRadius);
        }

        Creature* EncounterBoss(Player* bot)
        {
            if (!InArena(bot)) return nullptr;
            auto* instance = dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
            Creature* boss = instance ? instance->GetSingleCreatureFromStorage(BossEntry, true) : nullptr;
            return boss && boss->IsAlive() && boss->IsInWorld() ? boss : nullptr;
        }

        bool Engaged(Creature* boss)
        {
            return boss && boss->IsInCombat() && !boss->GetCombatManager().IsInEvadeMode();
        }

        struct Hold
        {
            spread::Point boss, tank;
        };

        struct ReadyTanks
        {
            uint32 instance;
            ObjectGuid ice, nature, adds;
            Hold frostHold{IceSeat, IceSeat}, natureHold{NatureSeat, NatureSeat};
        };
        std::mutex readyMutex;
        std::map<uint32, ReadyTanks> readyByGroup;

        Tanks LockedTanks(Player* bot)
        {
            if (!bot->GetGroup()) return {};
            ReadyTanks ready{};
            {
                std::lock_guard<std::mutex> lock(readyMutex);
                auto const found = readyByGroup.find(bot->GetGroup()->GetId());
                if (found == readyByGroup.end() || found->second.instance != bot->GetInstanceId()) return {};
                ready = found->second;
            }
            auto member = [&](ObjectGuid guid) -> Player*
            {
                Player* player = bot->GetMap()->GetPlayer(guid);
                return player && player->GetGroup() == bot->GetGroup() && PlayerbotAI::IsTank(player)
                    ? player : nullptr;
            };
            return {member(ready.ice), member(ready.nature), member(ready.adds)};
        }

        Tanks AssignTanks(Player* bot, bool useReady = true)
        {
            if (useReady)
            {
                Tanks ready = LockedTanks(bot);
                if (ready.ice && ready.nature)
                {
                    // A missing collector must never reshuffle the two resistance sets.
                    auto able = [](Player* p) {
                        return p && p->IsInWorld() && p->IsAlive() && !p->HasCharmer() && !p->IsBeingTeleported();
                    };
                    if (able(ready.adds)) return ready;
                    if (Engaged(EncounterBoss(bot)))
                    {
                        ready.adds = nullptr;
                        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                        {
                            Player* p = ref->getSource();
                            if (!able(p) || p == ready.ice || p == ready.nature || !p->IsInMap(bot)
                                || !InArena(p) || !p->GetPlayerbotAI() || p->isRealPlayer() || !PlayerbotAI::IsTank(p)) continue;
                            auto priority = [](Player* p) {
                                return std::make_pair(p->getClass() != CLASS_PALADIN, p->GetGUIDLow());
                            };
                            if (!ready.adds || priority(p) < priority(ready.adds)) ready.adds = p;
                        }
                        // Keep the new collector when the original tank is revived.
                        if (ready.adds)
                        {
                            std::lock_guard<std::mutex> lock(readyMutex);
                            auto it = readyByGroup.find(bot->GetGroup()->GetId());
                            if (it != readyByGroup.end() && it->second.instance == bot->GetInstanceId()
                                && it->second.ice == ready.ice->GetObjectGuid()
                                && it->second.nature == ready.nature->GetObjectGuid())
                                it->second.adds = ready.adds->GetObjectGuid();
                        }
                        return ready;
                    }
                    if (ready.adds) return ready;
                }
            }
            std::vector<Player*> candidates;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource(); member && member->IsInMap(bot)
                    && member->IsAlive() && InArena(member) && PlayerbotAI::IsTank(member))
                    candidates.push_back(member);
            if (candidates.size() < 3) return {};
            std::sort(candidates.begin(), candidates.end(), [](Player* a, Player* b) {
                return a->GetObjectGuid() < b->GetObjectGuid();
            });

            Tanks tanks;
            auto const paladin = std::find_if(candidates.begin(), candidates.end(), [](Player* tank)
            { return tank->getClass() == CLASS_PALADIN; });
            if (paladin != candidates.end()) tanks.adds = *paladin;
            bool const twoBears = std::count_if(candidates.begin(), candidates.end(), [](Player* tank)
            { return tank->getClass() == CLASS_DRUID; }) >= 2;
            auto bossTank = [&](Player* tank)
            { return tank != tanks.adds && (!twoBears || tank->getClass() == CLASS_DRUID); };

            int bestScore = -1;
            for (Player* ice : candidates)
                for (Player* nature : candidates)
                {
                    if (ice == nature || !bossTank(ice) || !bossTank(nature)) continue;
                    int const score = ice->GetResistance(SPELL_SCHOOL_FROST)
                        + nature->GetResistance(SPELL_SCHOOL_NATURE);
                    if (score <= bestScore) continue;
                    bestScore = score;
                    tanks.ice = ice;
                    tanks.nature = nature;
                }
            if (!tanks.adds)
                for (Player* candidate : candidates)
                    if (candidate != tanks.ice && candidate != tanks.nature)
                    {
                        tanks.adds = candidate;
                        break;
                    }
            return tanks;
        }

        bool NatureForm(Creature const* boss)
        {
            return boss->HasAura(Corruption);
        }

        constexpr uint32 WaterTomb = 38235;

        Player* ActiveTank(Tanks const& tanks, Creature const* boss)
        {
            bool const nature = NatureForm(boss);
            Player* scheduled = nature ? tanks.nature : tanks.ice;
            Player* other = nature ? tanks.ice : tanks.nature;
            if (scheduled && (!scheduled->IsAlive() || scheduled->HasAura(WaterTomb))
                && other && other->IsAlive() && !other->HasAura(WaterTomb))
                return other;
            return scheduled;
        }

        bool BossTankHasThreat(Creature* boss, Player* active)
        {
            return active && active->IsAlive() && boss->GetVictim() == active
                && boss->getThreatManager().getThreat(active) > 0.0f;
        }

        struct Mark
        {
            unsigned stage = 0;
            uint32 age = 0;
        };

        // Tank and raid members may not all be within the boss's mark radius.
        Mark CurrentMark(Creature* boss, Group* group, bool nature)
        {
            struct MarkSample
            {
                Map* map = nullptr;
                ObjectGuid boss;
                uint32 group = 0;
                uint32 tick = 0;
                bool nature = false;
                Mark mark;
            };
            static thread_local MarkSample last;
            Map* const map = boss->GetMap();
            uint32 const now = map->GetCurrentMSTime();
            if (last.map == map && last.boss == boss->GetObjectGuid() && last.group == group->GetId()
                && last.tick == now && last.nature == nature)
                return last.mark;

            auto const& marks = nature ? NatureMarks : IceMarks;
            Mark result;
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInMap(boss)) continue;
                for (unsigned i = marks.size(); i > 0 && i >= result.stage; --i)
                    if (SpellAuraHolder const* aura = member->GetSpellAuraHolder(marks[i - 1], boss->GetObjectGuid()))
                    {
                        uint32 const age = now - aura->GetAuraApplyMSTime();
                        if (i > result.stage || age > result.age)
                            result = {i, age};
                        break;
                    }
            }
            last = {map, boss->GetObjectGuid(), group->GetId(), now, nature, result};
            return result;
        }

        spread::Point TransitionPullPoint(bool nature)
        {
            return nature ? IceSeat : NatureSeat;
        }

        bool PreparingTransition(Mark mark)
        {
            return mark.stage > TransitionMark
                || (mark.stage == TransitionMark && mark.age >= DelayAfterThirdMarkMs);
        }

        bool MovingToPickup(Mark mark, bool nature)
        {
            // The ice bear needs the full third mark to return from the nature adds.
            return nature ? mark.stage >= TransitionMark : PreparingTransition(mark);
        }

        bool CanBuildRage(Player* bot, Creature* boss, Player* active, bool movingToPickup)
        {
            ShapeshiftForm const form = bot->GetShapeshiftForm();
            if ((form != FORM_BEAR && form != FORM_DIREBEAR) || movingToPickup
                || bot->GetPower(POWER_RAGE) >= bot->GetMaxPower(POWER_RAGE)
                || !BossTankHasThreat(boss, active))
                return false;
            auto& threat = boss->getThreatManager();
            return threat.getThreat(bot) < AttackAction::ThreatCeiling(bot, threat.getThreat(active));
        }

        bool Spawn(Unit const* target)
        {
            return target->GetEntry() == PureSpawn || target->GetEntry() == TaintedSpawn;
        }

        // Both forms of the OOC patrol can still be present at the pull.
        // Do not chase an idle patrol outside the collector's pickup range.
        bool CollectorAdd(Unit* target, Player* collector)
        {
            if (Spawn(target)) return true;
            if (target->GetEntry()!=21253 && target->GetEntry()!=21260) return false;
            return collector->CanAttack(target) && (target->IsInCombat()
                || collector->IsWithinDistInMap(target,SpawnSearchRadius));
        }

        enum class WaveState { Empty, Unsecured, Secured };

        WaveState CurrentWave(Player* collector, bool nature)
        {
            struct WaveScan
            {
                Map const* map = nullptr;
                ObjectGuid collector;
                uint32 tick = 0;
                bool nature = false;
                WaveState state = WaveState::Empty;
            };
            // Recovery, Consecration and native swings share one scan per map update.
            static thread_local WaveScan last;
            Map const* map = collector->GetMap();
            uint32 const tick = map->GetCurrentMSTime();
            ObjectGuid const guid = collector->GetObjectGuid();
            if (last.map == map && last.collector == guid && last.tick == tick && last.nature == nature)
                return last.state;

            WaveState state = WaveState::Empty;
            for (Unit* unit : partypos::ScanHostiles(collector, ArenaRadius))
            {
                if (!unit->IsAlive() || !CollectorAdd(unit,collector)
                    || !partypos::ReachedPoint2d(unit, FieldX, FieldY, ArenaRadius)) continue;
                Unit* victim = unit->GetVictim();
                Player* holder = victim && victim->IsPlayer() ? static_cast<Player*>(victim) : nullptr;
                if (!holder || !holder->IsAlive() || holder->GetGroup() != collector->GetGroup()
                    || !PlayerbotAI::IsTank(holder)
                    || !tanksplit::HasSecuredMob(*unit, *holder, tanksplit::ThreatLead(*unit, *holder)))
                {
                    state = WaveState::Unsecured;
                    break;
                }
                state = WaveState::Secured;
            }
            last = {map, guid, tick, nature, state};
            return state;
        }

        bool InPhaseSide(Unit const* unit, Creature const* boss, bool nature)
        {
            Position const& center = boss->GetCombatStartPosition();
            float const radius = SwitchRadius + boss->GetCombatReach();
            bool const inside = unit->GetDistance2d(center.GetPositionX(), center.GetPositionY(), DIST_CALC_NONE)
                < radius * radius;
            return nature != inside;
        }

        bool CanRecoverMana(Player* bot, Creature* boss, Player* active, bool nature, bool preparing)
        {
            if (bot->getClass() != CLASS_PALADIN || preparing || !BossTankHasThreat(boss, active)
                || !InPhaseSide(bot, boss, nature) || !InPhaseSide(boss, boss, nature))
                return false;
            auto& threat = boss->getThreatManager();
            return threat.getThreat(bot) < AttackAction::ThreatCeiling(bot, threat.getThreat(active))
                && CurrentWave(bot, nature) == WaveState::Empty;
        }

        bool MoveToSeat(Player* bot, spread::Point seat)
        {
            MotionMaster::MovementScope owner(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            if (partypos::ReachedPoint2d(bot, seat.x, seat.y, Arrival))
            {
                botmove::Hold(bot, MovementOwner::BossMechanic);
                return false;
            }
            if (!partypos::TerrainOK(bot->GetMap(), seat.z, seat.x, seat.y, seat.z))
                return false;
            return botmove::MoveTo(bot, seat.x, seat.y, seat.z, {false, Arrival});
        }

        Unit* PickupSpawn(Player* bot, Player* partner)
        {
            Unit* nearest = nullptr;
            for (Unit* target : partypos::ScanHostiles(bot, SpawnSearchRadius))
            {
                if (!target->IsAlive() || !CollectorAdd(target,bot) || !bot->CanAttack(target)) continue;
                if (target->GetVictim() == bot
                    || (partner && partner->IsAlive()
                        && (target->GetVictim() == partner || partner->GetVictim() == target))
                    || (!target->IsInCombat() && target->getThreatManager().getThreat(bot) > 0.0f)) continue;
                if (!nearest || bot->GetDistance(target) < bot->GetDistance(nearest)
                    || (bot->GetDistance(target) == bot->GetDistance(nearest)
                        && target->GetObjectGuid() < nearest->GetObjectGuid()))
                    nearest = target;
            }
            return nearest;
        }

        bool Engage(PlayerbotAI* ai, Unit* target)
        {
            AttackAction attack(ai, "hydross pickup");
            return attack.AttackOrdered(ai->GetBot(), target);
        }

        bool ChasingBoss(Player* bot, Creature* boss)
        {
            auto& motion = *bot->GetMotionMaster();
            return motion.GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE
                && motion.GetCurrent() && motion.GetCurrent()->GetCurrentTarget() == boss;
        }

        void MeleeBoss(Player* bot, Creature* boss, bool pickup = false)
        {
            if (!bot->CanAttack(boss)) return;
            if ((bot->GetVictim() != boss || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
                && !bot->Attack(boss, true))
                return;
            if (bot->CanReachWithMeleeAttack(boss) && bot->IsWithinLOSInMap(boss, true))
            {
                if (pickup && ChasingBoss(bot, boss))
                    botmove::StopOwned(bot, MovementOwner::BossMechanic);
                if (!bot->HasInArc(boss)) botmove::Face(bot, boss);
            }
            else if (!ChasingBoss(bot, boss)
                && partypos::SafeFromHazards(bot, boss->GetPositionX(), boss->GetPositionY()))
            {
                auto& motion = *bot->GetMotionMaster();
                MotionMaster::MovementScope owner(motion, MovementOwner::BossMechanic);
                // A pickup must approach from the bear's side. Chasing the
                // rear of the moving boss crosses the field before the first hit.
                if (pickup) motion.MoveChase(boss);
                else motion.MoveChase(boss, 0.0f, M_PI_F);
            }
        }
    }

    Creature* CollectorRecoveryBoss(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_PALADIN || bot->GetMapId() != MapId) return nullptr;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss)) return nullptr;
        Tanks const tanks = AssignTanks(bot);
        if (bot != tanks.adds) return nullptr;
        bool const nature = NatureForm(boss);
        bool const preparing = PreparingTransition(CurrentMark(boss, bot->GetGroup(), nature));
        return CanRecoverMana(bot, boss, ActiveTank(tanks, boss), nature, preparing) ? boss : nullptr;
    }

    std::optional<Tanks> OnReadyCheck(Player* requester)
    {
        if (requester->GetMapId() != MapId) return std::nullopt;
        Creature* boss = EncounterBoss(requester);
        ObjectGuid const selected = requester->GetSelectionGuid();
        bool const active = boss && !Engaged(boss) && (!selected.IsCreature() || selected == boss->GetObjectGuid());
        Tanks const tanks = active ? AssignTanks(requester, false) : Tanks{};
        std::lock_guard<std::mutex> lock(readyMutex);
        uint32 const group = requester->GetGroup()->GetId();
        if (!tanks.ice || !tanks.nature || !tanks.adds)
        {
            readyByGroup.erase(group);
            if (!active) return std::nullopt;
            return Tanks{};
        }
        readyByGroup[group] = {requester->GetInstanceId(), tanks.ice->GetObjectGuid(),
            tanks.nature->GetObjectGuid(), tanks.adds->GetObjectGuid()};
        return tanks;
    }

    ResistanceGear GearFor(Player* member)
    {
        if (member->getClass() != CLASS_DRUID || !EncounterBoss(member)) return ResistanceGear::None;
        Tanks const tanks = LockedTanks(member);
        if (member == tanks.ice) return ResistanceGear::Frost;
        if (member == tanks.nature) return ResistanceGear::Nature;
        return ResistanceGear::None;
    }

    bool ReadyForPull(Player* tank, Unit* target)
    {
        if (target->GetMapId() != MapId || target->GetEntry() != BossEntry || target->IsInCombat())
            return true;
        Tanks const tanks = LockedTanks(tank);
        return (!tanks.ice || playerbot::ResistanceGearReady(tanks.ice))
            && (!tanks.nature || playerbot::ResistanceGearReady(tanks.nature))
            && (!tanks.adds || playerbot::ResistanceGearReady(tanks.adds));
    }

    Player* ResistanceTank(Player* member, bool frost)
    {
        if (!EncounterBoss(member)) return nullptr;
        Tanks const tanks = AssignTanks(member);
        Player* tank = frost ? tanks.ice : tanks.nature;
        return tank && tank->GetSubGroup() == member->GetSubGroup() ? tank : nullptr;
    }

    bool HoldingDamage(Player* bot)
    {
        if (!InArena(bot)) return false;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss)) return false;
        bool const nature = NatureForm(boss);
        return PreparingTransition(CurrentMark(boss, bot->GetGroup(), nature));
    }

    bool WalkInOpening(Player* tank, Unit* target)
    {
        return tank && tank->getClass() == CLASS_DRUID && PlayerbotAI::IsTank(tank)
            && target && target->GetMapId() == MapId && target->GetEntry() == BossEntry;
    }

    double DamageWindowSeconds(Player* bot, Unit* target)
    {
        if (!HasFormation(target) || !bot->GetGroup()) return std::numeric_limits<double>::infinity();
        Creature* boss = static_cast<Creature*>(target);
        bool const nature = NatureForm(boss);
        Mark const mark = CurrentMark(boss, bot->GetGroup(), nature);
        if (mark.stage > TransitionMark) return 0.0;
        // Before the first mark, assume it could land immediately.
        unsigned const intervals = TransitionMark - std::max(1u, mark.stage);
        uint32 const budget = intervals * MarkIntervalMs + DelayAfterThirdMarkMs;
        return mark.age < budget ? (budget - mark.age) / 1000.0 : 0.0;
    }

    Player* HealingAnchor(Player* member)
    {
        Creature* boss = EncounterBoss(member);
        if (!Engaged(boss)) return nullptr;
        Tanks const tanks = AssignTanks(member);
        // Keep the healer in range of the actual holder during handback.
        for (Player* holder : {tanks.ice, tanks.nature})
            if (BossTankHasThreat(boss, holder)) return holder;
        Player* tank = ActiveTank(tanks, boss);
        return tank && tank->IsAlive() ? tank : nullptr;
    }

    Player* AssignedBossTank(Player* bot, Unit* target, Player** scheduled)
    {
        if (!target || target->GetMapId() != MapId || target->GetEntry() != BossEntry) return nullptr;
        Creature* boss = EncounterBoss(bot);
        if (boss != target) return nullptr;
        Tanks const tanks = AssignTanks(bot);
        if (scheduled) *scheduled = NatureForm(boss) ? tanks.nature : tanks.ice;
        return ActiveTank(tanks, boss);
    }

    bool HasTankDuty(Player* bot)
    {
        if (!Engaged(EncounterBoss(bot))) return false;
        Tanks const tanks = AssignTanks(bot);
        return bot == tanks.ice || bot == tanks.nature || bot == tanks.adds;
    }

    bool IsCollector(Player* bot)
    {
        return bot && bot->getClass() == CLASS_PALADIN && EncounterBoss(bot) && AssignTanks(bot).adds == bot;
    }

    bool HasFormation(Unit const* target)
    {
        return target && target->GetTypeId() == TYPEID_UNIT
            && target->GetMapId() == MapId && target->GetEntry() == BossEntry;
    }

    encountertactics::FormationGeometry FormationFor(Player* bot, Unit* target)
    {
        Creature* boss = static_cast<Creature*>(target);
        bool const nature = NatureForm(boss);
        Group* group = bot->GetGroup();
        bool preparing = group && PreparingTransition(CurrentMark(boss, group, nature));
        if (preparing)
        {
            Tanks const tanks = AssignTanks(bot);
            Player* next = nature ? tanks.ice : tanks.nature;
            if (next && next->HasAura(WaterTomb)) preparing = false;
        }
        Hold frost{IceSeat, IceSeat}, poison{NatureSeat, NatureSeat};
        if (group)
        {
            // Learn only a settled, assigned human tank. Never learn a taunt,
            // a temporary victim or the position halfway through a crossing.
            Unit* victim = boss->GetVictim();
            Player* player = victim && victim->GetTypeId() == TYPEID_PLAYER ? static_cast<Player*>(victim) : nullptr;
            bool const settled = player && player->isRealPlayer() && player->GetGroup() == group
                && Engaged(boss) && !preparing && !player->HasAura(WaterTomb)
                && !player->IsMoving() && !boss->IsMoving() && boss->CanReachWithMeleeAttack(player);
            std::lock_guard<std::mutex> lock(readyMutex);
            auto it = readyByGroup.find(group->GetId());
            if (it != readyByGroup.end() && it->second.instance == bot->GetInstanceId())
            {
                ReadyTanks& ready = it->second;
                if (!Engaged(boss))
                {
                    ready.frostHold = frost;
                    ready.natureHold = poison;
                }
                else if (settled && player->GetObjectGuid() == (nature ? ready.nature : ready.ice))
                {
                    Hold& hold = nature ? ready.natureHold : ready.frostHold;
                    hold = {{boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ()},
                            {player->GetPositionX(), player->GetPositionY(), player->GetPositionZ()}};
                }
                frost = ready.frostHold;
                poison = ready.natureHold;
            }
        }
        Hold const& destination = nature != preparing ? poison : frost;
        constexpr spread::Point pull{FieldX, FieldY, FloorZ};
        encountertactics::FormationGeometry geometry{destination.boss, destination.tank, {frost.boss, poison.boss},
            {{pull, frost.boss}, {frost.boss, poison.boss}, {frost.tank, NaturePickupSeat},
             {poison.tank, IcePickupSeat}, {IceAddSeat, NatureAddSeat},
             {frost.tank, IceAddSeat}, {poison.tank, NatureAddSeat}},
            {frost.tank, poison.tank}};
        if (frost.boss.x != frost.tank.x || frost.boss.y != frost.tank.y
            || poison.boss.x != poison.tank.x || poison.boss.y != poison.tank.y)
        {
            geometry.meleeCorridors.push_back({frost.tank, poison.tank});
            geometry.meleeCorridors.push_back({frost.boss, frost.tank});
            geometry.meleeCorridors.push_back({poison.boss, poison.tank});
        }
        return geometry;
    }

    Player* FrostTotemAnchor(Player* shaman)
    {
        if (!shaman || shaman->getClass() != CLASS_SHAMAN || !EncounterBoss(shaman)) return nullptr;
        Player* ice = AssignTanks(shaman).ice;
        return ice && ice->IsAlive() && ice->GetSubGroup() == shaman->GetSubGroup() ? ice : shaman;
    }

    Player* SpawnRescueTarget(Player* collector)
    {
        if (!CollectorWave(collector)) return nullptr;
        Creature* boss = EncounterBoss(collector);
        Player* active = ActiveTank(AssignTanks(collector), boss);
        Player* best = nullptr;
        unsigned pressure = 0;
        for (GroupReference* ref = collector->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == collector || member == active || member == boss->GetVictim()
                || !member->IsAlive() || !member->IsInMap(collector)
                || !collector->IsWithinDistInMap(member, 40.0f)) continue;
            unsigned count = 0;
            for (Unit* attacker : member->getAttackers())
                if (attacker->IsAlive() && attacker->GetVictim() == member && CollectorAdd(attacker,collector)) ++count;
            if (count && (!best || count > pressure
                || (count == pressure && member->GetHealthPercent() < best->GetHealthPercent())))
            {
                best = member;
                pressure = count;
            }
        }
        return best;
    }

    bool CollectorWave(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_PALADIN || !InArena(bot)) return false;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss) || HoldingDamage(bot)) return false;
        // Place the ground effect as soon as a wave spawns. Its first pulse
        // is delayed and the collector never selects or taunts the boss.
        return AssignTanks(bot).adds == bot && CurrentWave(bot, NatureForm(boss)) != WaveState::Empty;
    }

    bool HoldConsecration(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_PALADIN || bot->GetMapId() != MapId) return false;
        Creature* boss = EncounterBoss(bot);
        return Engaged(boss) && AssignTanks(bot).adds == bot
            && CurrentWave(bot, NatureForm(boss)) != WaveState::Unsecured;
    }

    bool AllowsTankSplash(Player* bot, Unit* target, SpellEntry const* spell)
    {
        if (!bot || !target || target->GetMapId() != MapId || !spell) return false;
        uint32 const first = sSpellMgr.GetFirstSpellInChain(spell->Id);
        if (first == 26573)
            return (HasFormation(target) || Spawn(target)) && CollectorWave(bot);

        // Swipe may catch transition spawns without giving up the boss.
        if (first != 779 || bot->getClass() != CLASS_DRUID || !Spawn(target)) return false;
        Creature* boss = EncounterBoss(bot);
        return Engaged(boss) && bot->GetVictim() == boss && BossTankHasThreat(boss, bot)
            && bot == ActiveTank(AssignTanks(bot), boss) && !HoldingDamage(bot);
    }

    bool AllowsTarget(Player* bot, Unit* target)
    {
        if (!target || !InArena(bot) || target->GetMapId() != MapId) return true;
        bool const spawn = Spawn(target);
        if (HoldingDamage(bot)) return false;
        bool const bossTarget = target->GetEntry() == BossEntry;
        if (!bossTarget && !spawn) return true;
        Creature* boss = EncounterBoss(bot);
        if (!boss) return true;
        bool const tank = PlayerbotAI::IsTank(bot);
        if (!tank && !bossTarget) return true;
        Tanks const tanks = AssignTanks(bot);
        if (!tanks.ice) return true;
        if (bossTarget)
        {
            Player* active = ActiveTank(tanks, boss);
            return tank ? bot == active : !Engaged(boss) || boss->GetVictim() == active;
        }
        bool const nature = NatureForm(boss);
        Player* active = ActiveTank(tanks, boss);
        if (bot == tanks.adds)
            return !Engaged(boss) || target->GetVictim() == bot || BossTankHasThreat(boss, active);
        if (!Engaged(boss) || bot == active || bot != (nature ? tanks.ice : tanks.nature)) return false;
        return true;
    }

    bool AllowsSpell(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask)
    {
        if (caster == bot
            && !paladinaura::AllowsCollectorRecoverySpell(bot, CollectorRecoveryBoss(bot), spell))
            return false;
        if (caster == bot && bot->GetMapId() == MapId && bot->getClass() == CLASS_PALADIN
            && (spell->Id == 31789 || spell->Id == 31790 || sSpellMgr.GetFirstSpellInChain(spell->Id) == 1022))
        {
            Creature* boss = EncounterBoss(bot);
            if (Engaged(boss))
            {
                Unit* rescued = target->IsPlayer() ? target : target->GetVictim();
                Tanks const tanks = AssignTanks(bot);
                if (rescued && (rescued == boss->GetVictim() || rescued == ActiveTank(tanks, boss)))
                    return false;
                if (rescued && (rescued == tanks.ice || rescued == tanks.nature)
                    && sSpellMgr.GetFirstSpellInChain(spell->Id) == 1022 && HoldingDamage(bot))
                    return false;
            }
        }
        if (caster == bot && !bot->isRealPlayer() && target->GetTypeId() == TYPEID_PLAYER
            && bot->GetMapId() == MapId)
        {
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            {
                if (!(mask & (1 << i)) || !IsAuraApplyEffect(spell, SpellEffectIndex(i))) continue;
                uint32 const aura = spell->EffectApplyAuraName[i];
                if (aura == SPELL_AURA_PERIODIC_HEAL || aura == SPELL_AURA_RAID_PROC_FROM_CHARGE_WITH_VALUE)
                    return !HoldingDamage(bot);
            }
        }
        // Damage over time follows normal attack admission. The transition
        // still stops new casts, but existing damage auras can keep ticking.
        return true;
    }

    bool AllowsAttack(Player* bot, Unit* target)
    {
        // The off-tank has native white swings only. Harmful spells and taunts
        // still go through AllowsTarget and remain assigned to the active tank.
        if (target && target->GetEntry() == BossEntry && InArena(bot) && PlayerbotAI::IsTank(bot))
            if (Creature* boss = EncounterBoss(bot); boss == target && Engaged(boss))
            {
                Tanks const tanks = AssignTanks(bot);
                bool const nature = NatureForm(boss);
                if (bot == tanks.adds)
                    return CanRecoverMana(bot, boss, ActiveTank(tanks, boss), nature,
                        PreparingTransition(CurrentMark(boss, bot->GetGroup(), nature)));
                if (bot == (nature ? tanks.ice : tanks.nature) && bot != ActiveTank(tanks, boss))
                {
                    Player* active = ActiveTank(tanks, boss);
                    return CanBuildRage(bot, boss, active,
                        MovingToPickup(CurrentMark(boss, bot->GetGroup(), nature), nature));
                }
            }
        if (!AllowsTarget(bot, target)) return false;
        return !bot || !target || target->GetMapId() != MapId
            || (target->GetEntry() != BossEntry && !Spawn(target))
            || !AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(), bot, target);
    }

    bool PriorityAdd(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != MapId || !Spawn(target)
            || !target->IsInCombat()) return false;
        return Engaged(EncounterBoss(bot));
    }

    bool HoldRangedSlot(Player* bot, Unit* target)
    {
        return target && target->GetMapId() == MapId && target->IsAlive() && target->IsInCombat()
            && CollectorAdd(target, bot) && Engaged(EncounterBoss(bot))
            && partypos::TacticalSpreadAssigned(bot);
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!InArena(bot) || bot->isRealPlayer()) return false;
        Creature* boss = EncounterBoss(bot);
        // A patrol entering combat is not a Hydross pull. Keep the ready
        // check limited to assignments and gear until the boss itself engages.
        if (!bot->IsAlive() || !Engaged(boss)) return false;
        bool const nature = NatureForm(boss);
        Mark const mark = CurrentMark(boss, bot->GetGroup(), nature);
        bool const preparing = PreparingTransition(mark);
        if (preparing)
        {
            // Cancel before the reset, including Prayer of Mending which credits
            // the player receiving the bounce. Never cancel a human's auras.
            healingpause::CancelPeriodicHealing(bot, true);
            dpsfsm::SuspendOffense(bot);
            if (bot->GetCurrentSpell(CURRENT_MELEE_SPELL))
                bot->InterruptSpell(CURRENT_MELEE_SPELL, false);
        }

        // The formation leader can be the bear whose encounter movement ends this update.
        partypos::ComputeIfLeader(bot, boss);
        if (!PlayerbotAI::IsTank(bot))
        {
            if (!preparing && bot->GetVictim() == boss && !AllowsAttack(bot, boss))
                dpsfsm::SuspendOffense(bot);

            if (!preparing && !PlayerbotAI::IsHeal(bot) && !bot->GetVictim() && bot->CanAttack(boss))
            {
                Player* active = ActiveTank(AssignTanks(bot), boss);
                if (active && active->IsAlive() && boss->getThreatManager().getThreat(active) > 0.0f)
                {
                    // Range recovery reads this target even outside the normal damage scan.
                    auto* selected = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target");
                    if (!HoldRangedSlot(bot, ai->GetUnit(selected->Get())))
                    {
                        selected->Set(boss->GetObjectGuid());
                        bot->SetSelectionGuid(boss->GetObjectGuid());
                    }
                }
            }

            // Combat can start before the first formation update. Keep moving to
            // the assigned slot across combat entry, then release the rotation.
            if (partypos::TacticalSpreadAssigned(bot)
                && !(PlayerbotAI::IsHeal(bot) && (dpsfsm::HasPendingEmergencyHeal(ai)
                    || bot->IsNonMeleeSpellCasted(false, false, true))))
            {
                Event event;
                MoveToPartySlotAction move(ai);
                if (move.ExecuteForFsm(event) == PartySlotMoveResult::HoldRotation)
                {
                    if (bot->IsInCombat() && !ai->SkillIssuedThisTick()) dpsfsm::TickEmergencyRecovery(ai);
                    return true;
                }
            }
            return false;
        }

        Tanks const tanks = AssignTanks(bot);
        if (!tanks.ice) return false;
        Player* active = ActiveTank(tanks, boss);
        Player* incoming = active == tanks.ice ? tanks.nature : tanks.ice;
        // Cancel only the physical protection blessing, never Forbearance.
        // The active check also covers a transition that occurred early.
        if (bot == active || (preparing && bot == incoming))
            for (uint32 id : {1022u, 5599u, 10278u})
                if (bot->HasAura(id)) bot->RemoveAurasDueToSpellByCancel(id);
        spread::Point const seat = nature ? NatureSeat : IceSeat;
        spread::Point const pickupSeat = nature ? IcePickupSeat : NaturePickupSeat;
        if (bot == tanks.adds)
        {
            // Only the boss triggers the phase boundary. Let the collector
            // finish an unsecured pickup across it without oscillating home.
            if (preparing || boss->GetVictim() == bot
                || (!InPhaseSide(bot, boss, nature) && CurrentWave(bot, nature) != WaveState::Unsecured))
            {
                if (!preparing && bot->GetVictim())
                    dpsfsm::SuspendOffense(bot);
                bool const nextSide = preparing ? !nature : nature;
                MoveToSeat(bot, nextSide ? NatureAddSeat : IceAddSeat);
                return true;
            }
            if (CanRecoverMana(bot, boss, active, nature, preparing))
            {
                if (!ChasingBoss(bot, boss)) botmove::StopOwned(bot, MovementOwner::BossMechanic);
                MeleeBoss(bot, boss);
                return false;
            }
            if (bot->GetVictim() == boss)
            {
                dpsfsm::SuspendOffense(bot);
                if (ChasingBoss(bot, boss)) botmove::StopOwned(bot, MovementOwner::BossMechanic);
            }
            if (!BossTankHasThreat(boss, active)) return false;
            botmove::StopOwned(bot, MovementOwner::BossMechanic);
            // AttackOrdered starts the chase. Do not consume the update that
            // runs the paladin rotation, including ranged rescue and Consecration.
            if (Unit* spawn = PickupSpawn(bot, incoming)) Engage(ai, spawn);
            return false;
        }
        if (bot != active && bot != incoming) return false;

        Unit* const bossVictim = boss->GetVictim();
        bool const movingToPickup = MovingToPickup(mark, nature);
        if (bot == incoming && !movingToPickup && bossVictim != bot)
        {
            Unit* current = bot->GetVictim();
            if (Unit* spawn = PickupSpawn(bot, tanks.adds))
            {
                botmove::StopOwned(bot, MovementOwner::BossMechanic);
                if (Engage(ai, spawn)) return false;
            }
            if (current && current->IsAlive() && Spawn(current))
                return false;
        }

        // Selection survives the handoff independently of melee and spell admission.
        ObjectGuid const bossGuid = boss->GetObjectGuid();
        auto* currentTarget = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target");
        if (currentTarget->Get() != bossGuid) currentTarget->Set(bossGuid);
        if (bot->GetSelectionGuid() != bossGuid) bot->SetSelectionGuid(bossGuid);

        if (bot == incoming)
        {
            if (CanBuildRage(bot, boss, active, movingToPickup))
            {
                // A Maul queued while tanking must not spend rage on the next white swing.
                if (bot->GetCurrentSpell(CURRENT_MELEE_SPELL))
                    bot->InterruptSpell(CURRENT_MELEE_SPELL, false);
                MeleeBoss(bot, boss);
                return true;
            }
            if (!preparing && bot->GetVictim())
                dpsfsm::SuspendOffense(bot);
            if (ChasingBoss(bot, boss))
                botmove::StopOwned(bot, MovementOwner::BossMechanic);
            if (bossVictim == bot)
                MoveToSeat(bot, seat);
            else if (movingToPickup)
                MoveToSeat(bot, pickupSeat);
            else
                botmove::Hold(bot, MovementOwner::BossMechanic);
            return true;
        }
        if (preparing)
        {
            // Tomb can land after the crossing spline has already started.
            // Return to the current seat until the next bear can act.
            Player* next = nature ? tanks.ice : tanks.nature;
            if (next && next->HasAura(WaterTomb))
            {
                MoveToSeat(bot, seat);
                return true;
            }
            MoveToSeat(bot, TransitionPullPoint(nature));
            return true;
        }
        if (!BossTankHasThreat(boss, bot))
        {
            MeleeBoss(bot, boss, true);
            return !bot->CanReachWithMeleeAttack(boss);
        }
        if (ChasingBoss(bot, boss))
            botmove::StopOwned(bot, MovementOwner::BossMechanic);
        bool const attacking = bot->GetVictim() == boss && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING);
        if (!attacking)
        {
            botmove::StopOwned(bot, MovementOwner::BossMechanic);
            Engage(ai, boss);
            // The boss is already secured. Start the return on this update.
            return MoveToSeat(bot, seat);
        }
        // Hydross can engage through proximity before the queued opener is emitted.
        // Complete that opener before the encounter claims movement for the tank seat.
        if (PullStrategy* pull = PullStrategy::Get(ai);
            pull && pull->IsPullPendingToStart() && pull->GetTarget() == boss && !pull->IsPlayerPullback())
        {
            pull->OnPullStarted();
            tankorders::MarkPullOrigin(bot);
            Event event("hydross engaged");
            PullEndAction finish(ai);
            finish.Execute(event);
        }
        if (MoveToSeat(bot, seat)) return true;
        return false;
    }
}
