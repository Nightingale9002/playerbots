#include "playerbot/encounters/hydross/hydross.h"

#include "playerbot/BotMovement.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "AI/ScriptDevAI/include/sc_instance.h"

#include <algorithm>
#include <array>
#include <map>
#include <mutex>
#include <vector>

namespace ai::hydross
{
    namespace
    {
        constexpr uint32 MapId = 548;
        constexpr uint32 BossEntry = 21216;
        constexpr uint32 TaintedWaterElemental = 21253;
        constexpr uint32 PurifiedWaterElemental = 21260;
        constexpr uint32 PureSpawn = 22035;
        constexpr uint32 TaintedSpawn = 22036;
        constexpr uint32 Corruption = 37961;
        constexpr std::array<uint32, 4> IceMarks = {38217, 38218, 38231, 40584};
        constexpr std::array<uint32, 4> NatureMarks = {38221, 38222, 38230, 40583};
        constexpr unsigned TransitionMark = 3;

        // Cleansing Field helper (21934), radius 20. Both seats lie on the
        // approach side of the helper, toward the water elemental route.
        constexpr float FieldX = -239.715f;
        constexpr float FieldY = -366.440f;
        constexpr float FloorZ = -0.745f;
        constexpr spread::Point IceSeat{FieldX + 4.0f, FieldY + 12.0f, FloorZ};
        constexpr spread::Point NatureSeat{FieldX + 9.0f, FieldY + 28.0f, FloorZ};
        constexpr float Arrival = 1.5f;
        constexpr float ArenaRadius = 90.0f;
        constexpr float SpawnSearchRadius = 36.0f;
        constexpr float PatrolSearchRadius = 55.0f;
        constexpr uint32 OpeningSpellList = 2121601;
        // Waypoint 18 is where the scripted elemental stops to be purified.
        constexpr spread::Point PatrolIntercept{-232.533f, -345.108f, -0.850228f};

        struct Tanks
        {
            Player* ice = nullptr;
            Player* nature = nullptr;
            Player* adds = nullptr;
        };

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

        struct ReadyTanks
        {
            uint32 instance;
            ObjectGuid ice, nature, adds;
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
                Tanks const ready = LockedTanks(bot);
                if (ready.ice && ready.nature && ready.adds) return ready;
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

        Player* ActiveTank(Tanks const& tanks, Creature const* boss)
        {
            return NatureForm(boss) ? tanks.nature : tanks.ice;
        }

        bool BossTankHasThreat(Creature* boss, Player* active)
        {
            return active && active->IsAlive() && boss->GetVictim() == active
                && boss->getThreatManager().getThreat(active) > 0.0f;
        }

        // A tank can miss the raid-wide mark when Hydross chases another player.
        // Read the current form's marks from the raid, including in that case.
        unsigned MarkStage(Creature* boss, Group* group, bool nature)
        {
            auto const& marks = nature ? NatureMarks : IceMarks;
            std::size_t stage = 0;
            for (GroupReference* ref = group->GetFirstMember(); ref && stage < marks.size(); ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInMap(boss)) continue;
                for (std::size_t i = marks.size(); i > stage; --i)
                    if (member->GetSpellAuraHolder(marks[i - 1], boss->GetObjectGuid()))
                    {
                        stage = i;
                        break;
                    }
            }
            return stage ? static_cast<unsigned>(stage + 2) : 0;
        }

        bool CanBuildRage(Player* bot, Creature* boss, Player* active, unsigned mark)
        {
            ShapeshiftForm const form = bot->GetShapeshiftForm();
            if ((form != FORM_BEAR && form != FORM_DIREBEAR) || mark >= TransitionMark
                || !BossTankHasThreat(boss, active))
                return false;
            auto& threat = boss->getThreatManager();
            return threat.getThreat(bot) < AttackAction::ThreatCeiling(bot, threat.getThreat(active));
        }

        bool Spawn(Unit const* target)
        {
            return target->GetEntry() == PureSpawn || target->GetEntry() == TaintedSpawn;
        }

        bool Patrol(Unit const* target)
        {
            return (target->GetEntry() == TaintedWaterElemental || target->GetEntry() == PurifiedWaterElemental)
                && partypos::ReachedPoint2d(target, FieldX, FieldY, ArenaRadius);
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

        Unit* Pickup(Player* bot, bool patrol)
        {
            Unit* nearest = nullptr;
            for (Unit* target : partypos::ScanHostiles(bot, patrol ? PatrolSearchRadius : SpawnSearchRadius))
            {
                if (!target->IsAlive() || !bot->CanAttack(target)
                    || (patrol ? !Patrol(target) : !Spawn(target))) continue;
                if (patrol && !target->IsInCombat()
                    && !partypos::ReachedPoint2d(target, PatrolIntercept.x, PatrolIntercept.y, 18.0f)) continue;
                if (!patrol && (target->GetVictim() == bot
                    || (!target->IsInCombat() && target->getThreatManager().getThreat(bot) > 0.0f))) continue;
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

        void BuildRage(Player* bot, Creature* boss)
        {
            // A Maul queued while tanking must not spend rage on the next white swing.
            if (bot->GetCurrentSpell(CURRENT_MELEE_SPELL))
                bot->InterruptSpell(CURRENT_MELEE_SPELL, false);
            if (!bot->CanAttack(boss)) return;
            if ((bot->GetVictim() != boss || !bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING))
                && !bot->Attack(boss, true))
                return;
            if (bot->CanReachWithMeleeAttack(boss) && bot->IsWithinLOSInMap(boss, true))
            {
                if (!bot->HasInArc(boss)) botmove::Face(bot, boss);
            }
            else if (!ChasingBoss(bot, boss)
                && partypos::SafeFromHazards(bot, boss->GetPositionX(), boss->GetPositionY()))
            {
                auto& motion = *bot->GetMotionMaster();
                MotionMaster::MovementScope owner(motion, MovementOwner::BossMechanic);
                motion.MoveChase(boss, 0.0f, M_PI_F);
            }
        }
    }

    void OnReadyCheck(Player* requester)
    {
        if (requester->GetMapId() != MapId) return;
        Creature* boss = EncounterBoss(requester);
        ObjectGuid const selected = requester->GetSelectionGuid();
        Tanks const tanks = boss && !Engaged(boss) && (!selected.IsCreature() || selected == boss->GetObjectGuid())
            ? AssignTanks(requester, false) : Tanks{};
        std::lock_guard<std::mutex> lock(readyMutex);
        uint32 const group = requester->GetGroup()->GetId();
        if (!tanks.ice || !tanks.nature || !tanks.adds)
        {
            readyByGroup.erase(group);
            return;
        }
        readyByGroup[group] = {requester->GetInstanceId(), tanks.ice->GetObjectGuid(),
            tanks.nature->GetObjectGuid(), tanks.adds->GetObjectGuid()};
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
        return (!tanks.ice || playerbot::HydrossResistanceGearReady(tanks.ice))
            && (!tanks.nature || playerbot::HydrossResistanceGearReady(tanks.nature));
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
        if (!InArena(bot) || PlayerbotAI::IsTank(bot)) return false;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss)) return false;
        return MarkStage(boss, bot->GetGroup(), NatureForm(boss)) >= TransitionMark;
    }

    Player* AssignedBossTank(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != MapId || target->GetEntry() != BossEntry) return nullptr;
        Creature* boss = EncounterBoss(bot);
        return boss == target ? ActiveTank(AssignTanks(bot), boss) : nullptr;
    }

    bool AllowsTarget(Player* bot, Unit* target)
    {
        if (!target || !InArena(bot) || target->GetMapId() != MapId) return true;
        if (HoldingDamage(bot)) return false;
        bool const bossTarget = target->GetEntry() == BossEntry;
        bool const patrol = Patrol(target);
        if (!bossTarget && !patrol && !Spawn(target)) return true;
        Creature* boss = EncounterBoss(bot);
        if (!boss) return true;
        bool const tank = PlayerbotAI::IsTank(bot);
        if (!tank && !bossTarget && !patrol) return true;
        Tanks const tanks = AssignTanks(bot);
        if (!tanks.ice) return true;
        // The configured threat/engagement exemptions must not bypass the
        // patrol tank's initial pickup.
        if (bossTarget)
        {
            Player* active = ActiveTank(tanks, boss);
            return tank ? bot == active : !Engaged(boss) || boss->GetVictim() == active;
        }
        if (!tank) return target->GetVictim() == tanks.adds;
        return bot == tanks.adds && (!Engaged(boss) || target->GetVictim() == bot
            || BossTankHasThreat(boss, ActiveTank(tanks, boss)));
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
                if (bot == (nature ? tanks.ice : tanks.nature))
                    return CanBuildRage(bot, boss, ActiveTank(tanks, boss),
                        MarkStage(boss, bot->GetGroup(), nature));
            }
        if (!AllowsTarget(bot, target)) return false;
        return !bot || !target || target->GetMapId() != MapId || target->GetEntry() != BossEntry
            || !AttackAction::WaitingForTankThreat(bot->GetPlayerbotAI(), bot, target);
    }

    bool PriorityAdd(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != MapId || (!Spawn(target) && !Patrol(target))
            || !target->IsInCombat()) return false;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss)) return false;
        Tanks const tanks = AssignTanks(bot);
        return tanks.adds && target->GetVictim() == tanks.adds;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!InArena(bot) || bot->isRealPlayer() || !bot->IsAlive()) return false;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss)) return false;
        if (!PlayerbotAI::IsTank(bot))
        {
            if (HoldingDamage(bot)
                || (bot->GetVictim() == boss && !AllowsAttack(bot, boss)))
                dpsfsm::SuspendOffense(bot);
            return false;
        }

        Tanks const tanks = AssignTanks(bot);
        if (!tanks.ice) return false;
        bool const nature = NatureForm(boss);
        Player* active = nature ? tanks.nature : tanks.ice;
        Player* incoming = nature ? tanks.ice : tanks.nature;
        unsigned const mark = MarkStage(boss, bot->GetGroup(), nature);
        spread::Point const seat = nature ? NatureSeat : IceSeat;
        spread::Point const nextSeat = nature ? IceSeat : NatureSeat;
        if (bot == tanks.adds)
        {
            if (!BossTankHasThreat(boss, active)) return false;
            if (Unit* spawn = Pickup(bot, false)) return Engage(ai, spawn);
            if (boss->GetSpellList().Id == OpeningSpellList && mark < TransitionMark)
            {
                if (Unit* patrol = Pickup(bot, true))
                {
                    if (patrol->GetVictim() != bot) return Engage(ai, patrol);
                    return false;
                }
                return MoveToSeat(bot, PatrolIntercept);
            }
            return false;
        }
        if (bot == incoming)
        {
            Unit* const victim = boss->GetVictim();
            if (CanBuildRage(bot, boss, active, mark))
            {
                BuildRage(bot, boss);
                return true;
            }
            if (bot->GetVictim() == boss)
                dpsfsm::SuspendOffense(bot);
            if (ChasingBoss(bot, boss))
                botmove::StopOwned(bot, MovementOwner::BossMechanic);
            if (victim == bot)
                MoveToSeat(bot, seat);
            else if (victim == active && mark >= TransitionMark)
                MoveToSeat(bot, nextSeat);
            else
                botmove::Hold(bot, MovementOwner::BossMechanic);
            return true;
        }
        if (bot != active) return false;
        bool const attacking = bot->GetVictim() == boss && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING);
        if (boss->GetVictim() != bot || !attacking)
        {
            botmove::StopOwned(bot, MovementOwner::BossMechanic);
            if (!attacking) Engage(ai, boss);
            // Run the tank rotation on this update to establish threat.
            return false;
        }
        if (mark >= TransitionMark)
        {
            MoveToSeat(bot, nextSeat);
            return true;
        }
        if (MoveToSeat(bot, seat)) return true;
        return false;
    }
}
