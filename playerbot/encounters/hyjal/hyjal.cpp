#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/playerbot.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/EncounterStateStore.h"
#include <algorithm>
#include <iterator>
#include <tuple>
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/BotMovement.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/DpsFsm.h"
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
        constexpr Post Rear{4998.34f, -1742.42f, 1330.87f};

        bool Alliance(Player* bot)
        {
            if (!bot || bot->GetMapId() != 534 || !bot->IsInWorld() || !bot->GetGroup()
                || !bot->IsWithinDist3d(Road.x, Road.y, Road.z, 155.f)) return false;
            Map* map = bot->GetMap();
            return map->GetInstanceData() && map->GetInstanceData()->GetData(TYPE_ANETHERON) != DONE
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

        bool Move(PlayerbotAI* ai, Post const& point)
        {
            Player* bot = ai->GetBot();
            if (ai->IsJumping() || !ai->CanMove() || bot->IsNonMeleeSpellCasted(false)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            botmove::Reserve(bot, MovementOwner::BossMechanic);
            // The approach may use several safe legs. Only the actual post counts as arrival.
            return encounterposition::MoveToPoint(bot, {point.x, point.y, point.z}, {},
                nullptr, PostTolerance, false, nullptr, spread::RouteEnd::Advance);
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

        struct Tanks { Player* main = nullptr; Player* fire = nullptr; };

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

        Post const* RaidSeat(Player* bot, bool heal)
        {
            // Keep slots stable through death and battle resurrection.
            unsigned rank = 0, count = 0;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsInMap(bot) || member->IsGameMaster()
                    || PlayerbotAI::IsTank(member) || PlayerbotAI::IsHeal(member) != heal) continue;
                if (!heal && (!member->GetPlayerbotAI() || member->GetPlayerbotAI()->IsMelee(member))) continue;
                if (member->GetGUIDLow() < bot->GetGUIDLow()) ++rank;
                ++count;
            }
            if (!count || rank >= count) return nullptr;
            if (heal)
            {
                if (count <= std::size(Healers)) return &Healers[rank * std::size(Healers) / count];
                return rank < std::size(EightHealers) ? &EightHealers[rank] : nullptr;
            }
            return &Ranged[rank * std::size(Ranged) / count];
        }

        bool BossPosition(PlayerbotAI* ai)
        {
            Player* bot = ai->GetBot();
            if (bot->HasCharmer() || !bot->IsAlive() || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
                return false;
            Creature* boss = Boss(bot);
            if (!boss) return false;
            if (PlayerbotAI::IsTank(bot))
            {
                Tanks const tanks = Assign(bot);
                if (bot == tanks.main) Place(ai, boss, Center, MainSeat);
                else if (bot == tanks.fire && boss->GetEntry() == NPC_ANETHERON)
                {
                    std::vector<Unit*> adds;
                    Infernals(bot, boss, adds);
                    if (!adds.empty()) Place(ai, adds.front(), Fire, FireSeat);
                }
                // Taking aggro and driving an already secured mob share the ordinary tank rotation.
                return false;
            }
            bool const heal = PlayerbotAI::IsHeal(bot);
            if (!heal && ai->IsMelee(bot)) return false;
            Post const* seat = RaidSeat(bot, heal);
            if (!seat || !SafePost(bot, *seat)) return false;
            if (heal)
            {
                Tanks const tanks = Assign(bot);
                auto covered = [&](Player* tank)
                {
                    return tank && tank->IsWithinDist3d(seat->x, seat->y, seat->z, dpsfsm::HealingTargetRange(bot))
                        && partypos::SlotHasLosTo(tank, bot->GetMap(), seat->x, seat->y, seat->z);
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
            return false;
        }

        std::vector<Creature*> Approaching(Player* bot)
        {
            CreatureList nearby;
            GetCreatureListWithEntryInGrid(nearby, bot,
                {NPC_GHOUL, NPC_NECRO, NPC_ABOMI, NPC_BANSH, NPC_CRYPT}, 45.f);
            std::vector<Creature*> result;
            for (Creature* c : nearby)
                if (Invader(bot, c) && c->IsWithinDist3d(Road.x, Road.y, Road.z, 17.f))
                    result.push_back(c);
            return result;
        }
    }

    bool Invader(Player* bot, Unit* enemy)
    {
        if (!enemy || enemy->GetMapId() != 534 || !Alliance(bot) || !enemy->IsCreature()
            || !enemy->IsInWorld() || !enemy->IsInMap(bot) || !enemy->IsAlive()
            || enemy->GetCombatManager().IsInEvadeMode() || !static_cast<Creature*>(enemy)->IsTemporarySummon())
            return false;
        auto const source = enemy->GetSpawnerGuid();
        switch (enemy->GetEntry())
        {
            case NPC_GHOUL: case NPC_NECRO: case NPC_ABOMI: case NPC_BANSH: case NPC_CRYPT:
                return source.GetEntry() == NPC_JAINA;
            case 17902: case 17903: case 17967: // Skeletons and carrion beetles
                if (source.GetEntry() == NPC_NECRO || source.GetEntry() == NPC_CRYPT)
                    if (Creature* owner = bot->GetMap()->GetCreature(source))
                        return owner->GetSpawnerGuid().GetEntry() == NPC_JAINA;
                return false;
            default: return false;
        }
    }

    Player* SlowMage(Player* bot)
    {
        Player* chosen = nullptr;
        for (GroupReference* it = bot->GetGroup()->GetFirstMember(); it; it = it->next())
        {
            Player* p = it->getSource();
            if (p && p->getClass() == CLASS_MAGE && (!chosen || p->GetGUIDLow() < chosen->GetGUIDLow())
                && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && p->GetPlayerbotAI()
                && p->IsWithinDist3d(Road.x, Road.y, Road.z, 35.f)
                && encountercombat::HasImprovedBlizzard(p)) chosen = p;
        }
        return chosen;
    }

    bool HoldingGate(Player* bot)
    {
        // Spawning the boss resets WAVES before it reaches the gate.
        // ENABLE lasts until the kill or reset, including that approach.
        return Alliance(bot);
    }

    // The gossip starts the event before the first hostile action. Do not wait
    // for a hostile target or a pull order to leave Jaina's side.
    bool Approach(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!Alliance(bot) || bot->IsInCombat() || bot->HasCharmer() || !bot->IsAlive()
            || !dpsfsm::IsNonCombatRecovery(ai) || !partypos::SafeFromHazards(bot, bot->GetPositionX(), bot->GetPositionY()))
            return false;
        unsigned const wave = bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        if (!wave || wave > 8 || partypos::ReachedPoint2d(bot, Road.x, Road.y, 35.f)) return false;
        bool const tank = PlayerbotAI::IsTank(bot);
        auto const& post = !tank ? Rear : bot->getClass() == CLASS_PALADIN ? Road
            : CasterWave(bot, wave) ? Corner : Inside;
        return SafePost(bot, post) && Move(ai, post);
    }

    Player* Owner(Player* bot, Unit* enemy, bool* canAssist)
    {
        if (!enemy || enemy->GetMapId() != 534 || !enemy->IsCreature() || !enemy->IsInCombat()
            || !enemy->IsAlive() || !ActiveEncounter(bot) || !enemy->IsInMap(bot)) return nullptr;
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
            Infernals(bot, boss, targets);
        if (targets.empty()) targets.push_back(boss);
        return true;
    }

    bool Preparing(Player* bot)
    {
        return Alliance(bot) && bot->GetMap()->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES)
            && PlayerbotAI::IsTank(bot) && At(bot, Road) && !Approaching(bot).empty();
    }

    bool Defend(PlayerbotAI* ai, encountercombat::WavePost& post)
    {
        Player* bot = ai->GetBot();
        if (!Alliance(bot)) return false;
        Map* map = bot->GetMap();
        unsigned const wave = map->GetVariableManager().GetVariable(WORLD_STATE_MOUNT_HYJAL_WAVES);
        if (!wave || wave > 8) { post = {}; return !wave && BossPosition(ai); }
        bool const second = map->GetInstanceData()->GetData(TYPE_WINTERCHILL) == DONE;
        unsigned const serial = wave + (second ? 9 : 0);
        if (post.instance != bot->GetInstanceId() || post.wave != serial)
            post = {bot->GetInstanceId(), serial, false, false};

        // SpawnWave lists necromancers/banshees in these waves only.
        bool const caster = CasterWave(bot, wave);
        bool const tank = PlayerbotAI::IsTank(bot);
        bool const collector = tank && bot->getClass() == CLASS_PALADIN;
        if (collector && !post.field)
        {
            if (!SafePost(bot, Road)) return false;
            if (!At(bot, Road)) return Move(ai, Road);
            botmove::Hold(bot, MovementOwner::BossMechanic);
            uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "consecration")->Get();
            DynamicObject* field = id ? bot->GetDynObject(id) : nullptr;
            if (field && field->IsInWorld() && field->GetDuration() && At(field, Road))
            {
                post.field = true;
                sLog.outDebug("[HYJAL-GATE] instance=%u wave=%u tank=%u field=%u cover=%u",
                    post.instance, serial, bot->GetGUIDLow(), id, unsigned(caster));
            }
            else
            {
                if (!id || !bot->IsSpellReady(id) || !Preparing(bot)) return false;
                SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(id);
                return spell && dpsfsm::CanStartDamageArea(bot, spell, bot) && ai->CastSpell(id, bot);
            }
        }

        // Assemble behind the tanks. Melee may close after contact, while
        // tanks and the back line keep their posts during the wave.
        bool const melee = !tank && ai->IsMelee(bot) && !PlayerbotAI::IsHeal(bot);
        if (melee && post.arrived && bot->IsInCombat()) return false;
        Post dest = tank ? (caster ? Corner : Inside) : Rear;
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
        if (!SafePost(bot, dest)) return false;
        // A wider settling radius lets a tank drift back into the casters' sight.
        float const tolerance = post.arrived && !(caster && (tank || healer)) ? 3.f : PostTolerance;
        if (!partypos::ReachedPoint2d(bot, dest.x, dest.y, tolerance))
        {
            bool const moving = Move(ai, dest);
            return moving && !healer;
        }
        post.arrived = true;
        botmove::Hold(bot, MovementOwner::BossMechanic);
        if (bot->getClass() == CLASS_MAGE && !bot->IsNonMeleeSpellCasted(false) && SlowMage(bot) == bot)
        {
            auto adds = Approaching(bot);
            if (encountercombat::TryChaseSlow(ai, adds)) return true;
            if (!adds.empty() && encountercombat::TryBlizzardSlow(ai, adds, Road.x, Road.y, Road.z, true))
                return true;
        }
        return false;
    }
}
