#include "playerbot/encounters/hydross/hydross.h"

#include "playerbot/BotMovement.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/TankPullOrders.h"
#include "playerbot/strategy/DpsFsm.h"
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
        constexpr unsigned StopDotMark = 2;
        constexpr unsigned TransitionMark = 3;
        constexpr float NominalRunSpeed = 7.0f;

        // Cleansing Field helper (21934). Keep tank seats clear of the field edge
        // by more than Hydross's observed melee follow distance.
        constexpr float FieldX = -239.715f;
        constexpr float FieldY = -366.440f;
        constexpr float FloorZ = -0.745f;
        constexpr spread::Point IceSeat{FieldX + 4.0f, FieldY + 12.0f, FloorZ};
        constexpr spread::Point NatureSeat{-227.79f, -328.83f, -3.88f};
        constexpr spread::Point NaturePickupSeat{-229.14f, -333.19f, -3.53f};
        constexpr spread::Point IceAddSeat{-227.70f, -357.80f, -1.04f};
        constexpr spread::Point NatureAddSeat{-236.00f, -332.00f, -2.43f};
        constexpr float SwitchRadius = 20.0f;
        constexpr float Arrival = 1.5f;
        constexpr float ArenaRadius = 90.0f;
        constexpr float SpawnSearchRadius = 36.0f;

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

        void UpdatePhaseHealing(Player* bot, Creature* boss, bool nature)
        {
            struct Phase
            {
                uint32 instance;
                ObjectGuid boss;
                bool nature;
            };
            static std::mutex phaseMutex;
            static std::map<uint32, Phase> phases;

            Group* group = bot->GetGroup();
            {
                std::lock_guard<std::mutex> lock(phaseMutex);
                if (!boss)
                {
                    auto const found = phases.find(group->GetId());
                    if (found != phases.end() && found->second.instance == bot->GetInstanceId())
                        phases.erase(found);
                    return;
                }

                Phase const next{bot->GetInstanceId(), boss->GetObjectGuid(), nature};
                auto [it, inserted] = phases.try_emplace(group->GetId(), next);
                Phase const previous = it->second;
                it->second = next;
                if (inserted || previous.instance != next.instance || previous.boss != next.boss
                    || previous.nature == next.nature) return;
            }

            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInMap(boss)
                    || !member->GetPlayerbotAI() || member->isRealPlayer()) continue;

                // Snapshot the spell IDs before cancelling holders. Cancel does not bloom Lifebloom.
                std::set<uint32> spells;
                for (Aura const* aura : member->GetAurasByType(SPELL_AURA_PERIODIC_HEAL))
                    if (aura->IsPositive() && !aura->GetHolder()->IsPassive()) spells.insert(aura->GetId());
                for (uint32 spell : spells)
                    member->RemoveAurasDueToSpellByCancel(spell);
            }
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

        uint32 DelayAfterThirdMark(bool nature)
        {
            spread::Point const start = nature ? NatureSeat : IceSeat;
            spread::Point const end = TransitionPullPoint(nature);
            float const distance = std::hypot(end.x - start.x, end.y - start.y);
            // Leave two seconds for the boss to follow the tank across the field boundary.
            float const lead = std::clamp(distance / NominalRunSpeed + 2.0f, 5.0f, 10.0f);
            return MarkIntervalMs - uint32(lead * 1000.0f);
        }

        bool PreparingTransition(Mark mark, bool nature)
        {
            return mark.stage > TransitionMark
                || (mark.stage == TransitionMark && mark.age >= DelayAfterThirdMark(nature));
        }

        bool MovingToPickup(Mark mark, bool nature)
        {
            // The ice bear needs the full third mark to return from the nature adds.
            return nature ? mark.stage >= TransitionMark : PreparingTransition(mark, nature);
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

        bool WaveAlive(Player* collector, bool nature)
        {
            struct WaveScan
            {
                Map const* map = nullptr;
                ObjectGuid collector;
                uint32 tick = 0;
                bool nature = false;
                bool alive = false;
            };
            // Recovery decisions and native swings share one area scan per map update.
            static thread_local WaveScan last;
            Map const* map = collector->GetMap();
            uint32 const tick = map->GetCurrentMSTime();
            ObjectGuid const guid = collector->GetObjectGuid();
            if (last.map == map && last.collector == guid && last.tick == tick && last.nature == nature)
                return last.alive;

            auto const hostiles = partypos::ScanHostiles(collector, ArenaRadius);
            bool const alive = std::any_of(hostiles.begin(), hostiles.end(), [](Unit* unit)
            {
                return Spawn(unit) && unit->IsAlive() && partypos::ReachedPoint2d(unit, FieldX, FieldY, ArenaRadius);
            });
            last = {map, guid, tick, nature, alive};
            return alive;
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
                && !WaveAlive(bot, nature);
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
                if (!target->IsAlive() || !bot->CanAttack(target) || !Spawn(target)) continue;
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

        void MeleeBoss(Player* bot, Creature* boss)
        {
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

    Creature* CollectorRecoveryBoss(Player* bot)
    {
        if (!bot || bot->getClass() != CLASS_PALADIN || bot->GetMapId() != MapId) return nullptr;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss)) return nullptr;
        Tanks const tanks = AssignTanks(bot);
        if (bot != tanks.adds) return nullptr;
        bool const nature = NatureForm(boss);
        bool const preparing = PreparingTransition(CurrentMark(boss, bot->GetGroup(), nature), nature);
        return CanRecoverMana(bot, boss, ActiveTank(tanks, boss), nature, preparing) ? boss : nullptr;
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
        if (!InArena(bot)) return false;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss)) return false;
        bool const nature = NatureForm(boss);
        return PreparingTransition(CurrentMark(boss, bot->GetGroup(), nature), nature);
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
        uint32 const budget = intervals * MarkIntervalMs + DelayAfterThirdMark(nature);
        return mark.age < budget ? (budget - mark.age) / 1000.0 : 0.0;
    }

    Player* HealingAnchor(Player* member)
    {
        Creature* boss = EncounterBoss(member);
        if (!Engaged(boss)) return nullptr;
        Player* tank = ActiveTank(AssignTanks(member), boss);
        return tank && tank->IsAlive() ? tank : nullptr;
    }

    Player* AssignedBossTank(Player* bot, Unit* target)
    {
        if (!target || target->GetMapId() != MapId || target->GetEntry() != BossEntry) return nullptr;
        Creature* boss = EncounterBoss(bot);
        return boss == target ? ActiveTank(AssignTanks(bot), boss) : nullptr;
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
        bool const preparing = group && PreparingTransition(CurrentMark(boss, group, nature), nature);
        spread::Point const destination = nature != preparing ? NatureSeat : IceSeat;
        spread::Point const current{boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ()};
        return {destination, destination, {IceSeat, NatureSeat},
            {{current, destination}, {IceSeat, NatureSeat}},
            {IceSeat, NatureSeat}};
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
        Player* active = nature ? tanks.nature : tanks.ice;
        if (bot == tanks.adds)
            return !Engaged(boss) || target->GetVictim() == bot || BossTankHasThreat(boss, active);
        if (!Engaged(boss) || bot != (nature ? tanks.ice : tanks.nature)) return false;
        return true;
    }

    bool AllowsSpell(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask)
    {
        if (caster == bot
            && !paladinaura::AllowsCollectorRecoverySpell(bot, CollectorRecoveryBoss(bot), spell))
            return false;
        if (target->GetEntry() != BossEntry || target->GetMapId() != MapId)
            return true;

        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!(mask & (1 << i)) || !IsAuraApplyEffect(spell, SpellEffectIndex(i)))
                continue;
            uint32 const aura = spell->EffectApplyAuraName[i];
            if (aura != SPELL_AURA_PERIODIC_DAMAGE && aura != SPELL_AURA_PERIODIC_DAMAGE_PERCENT
                && aura != SPELL_AURA_PERIODIC_LEECH)
                continue;

            Creature* boss = EncounterBoss(bot);
            if (boss != target)
                return true;
            bool const nature = NatureForm(boss);
            Mark const mark = Engaged(boss) ? CurrentMark(boss, bot->GetGroup(), nature) : Mark{};
            if (mark.stage >= StopDotMark)
                return false;
            int32 const baseDuration = GetSpellDuration(spell);
            int32 const maxDuration = GetSpellMaxDuration(spell);
            if (baseDuration <= 0 || maxDuration < 0)
                return false;
            int32 duration = std::max(baseDuration, maxDuration);
            if (!spell->HasAttribute(SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS))
                if (Player* owner = caster->GetSpellModOwner())
                    owner->ApplySpellMod(spell->Id, SPELLMOD_DURATION, duration, false);
            // Before the first mark, budget as if that mark were about to land.
            uint32 const remaining = (TransitionMark - 1) * MarkIntervalMs + DelayAfterThirdMark(nature);
            return duration > 0 && uint32(duration) + mark.age <= remaining;
        }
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
                        PreparingTransition(CurrentMark(boss, bot->GetGroup(), nature), nature));
                if (bot == (nature ? tanks.ice : tanks.nature))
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

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!InArena(bot) || bot->isRealPlayer()) return false;
        Creature* boss = EncounterBoss(bot);
        if (!Engaged(boss))
        {
            UpdatePhaseHealing(bot, nullptr, false);
            return false;
        }
        if (!bot->IsAlive()) return false;
        bool const nature = NatureForm(boss);
        Mark const mark = CurrentMark(boss, bot->GetGroup(), nature);
        bool const preparing = PreparingTransition(mark, nature);
        UpdatePhaseHealing(bot, boss, nature);
        if (preparing)
        {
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
                    ObjectGuid const guid = boss->GetObjectGuid();
                    ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(guid);
                    bot->SetSelectionGuid(guid);
                }
            }

            if (!bot->IsInCombat() && partypos::TacticalSpreadAssigned(bot))
            {
                Event event;
                MoveToPartySlotAction move(ai);
                return move.ExecuteForFsm(event) == PartySlotMoveResult::HoldRotation;
            }
            return false;
        }

        Tanks const tanks = AssignTanks(bot);
        if (!tanks.ice) return false;
        Player* active = nature ? tanks.nature : tanks.ice;
        Player* incoming = nature ? tanks.ice : tanks.nature;
        spread::Point const seat = nature ? NatureSeat : IceSeat;
        spread::Point const pickupSeat = nature ? IceSeat : NaturePickupSeat;
        if (bot == tanks.adds)
        {
            if (preparing || !InPhaseSide(bot, boss, nature) || boss->GetVictim() == bot)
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
            if (Unit* spawn = PickupSpawn(bot, incoming)) return Engage(ai, spawn);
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
                // The ice bear goes directly to its tank seat.
                MoveToSeat(bot, pickupSeat);
            else
                botmove::Hold(bot, MovementOwner::BossMechanic);
            return true;
        }
        if (preparing)
        {
            MoveToSeat(bot, TransitionPullPoint(nature));
            return true;
        }
        bool const attacking = bot->GetVictim() == boss && bot->hasUnitState(UNIT_STAT_MELEE_ATTACKING);
        if (boss->GetVictim() != bot || !attacking)
        {
            botmove::StopOwned(bot, MovementOwner::BossMechanic);
            if (!attacking) Engage(ai, boss);
            // Run the tank rotation on this update to establish threat.
            return false;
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
