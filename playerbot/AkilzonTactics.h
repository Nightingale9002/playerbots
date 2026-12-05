#pragma once

#include "playerbot/playerbot.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Entities/DynamicObject.h"
#include "Spells/SpellMgr.h"
#include "Maps/MapPersistentStateMgr.h"
#include "Globals/ObjectMgr.h"
#include <array>
#include <map>
#include <set>

namespace ai::akilzon
{
    constexpr uint32 Eagle = 24858;
    constexpr uint32 Seed = 27243;
    constexpr uint32 SeedExplosion = 27285;
    constexpr size_t SeedPackSize = 3;
    constexpr uint32 GauntletEagle = 24159;
    constexpr uint32 GauntletWarrior = 24225;
    inline std::set<Unit*> GauntletEnemies(Player* bot);
    inline bool GauntletSpawnDead(Player* bot, uint32 guid);
    inline bool GauntletFinished(Player* bot);

    inline bool GauntletActive(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup()) return false;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_AKILZON) != NOT_STARTED) return false;
        // The Tempest (阿曼尼暴徒) is the road's last actor. Once it is down the
        // gauntlet is over even while summoned eagles/warriors are still being
        // cleaned up: keeping the road slots alive here sent the casters back to
        // the road seat after the stage had already ended.
        if (GauntletFinished(bot)) return false;
        uint32 const phase = instance->GetData(TYPE_AKILZON_GAUNTLET);
        if (phase == IN_PROGRESS) return true;
        if (phase != SPECIAL) return false;
        // SPECIAL stops spawning but remains stored after the Tempest dies.
        // Keep gathering only while actual gauntlet enemies still engage us.
        auto const enemies = GauntletEnemies(bot);
        return std::any_of(enemies.begin(), enemies.end(), [](Unit* enemy)
        {
            uint32 const entry = enemy->GetEntry();
            return entry == NPC_TEMPEST || entry == NPC_PROTECTOR || entry == NPC_WIND_WALKER
                || entry == GauntletEagle || entry == GauntletWarrior;
        });
    }

    inline Player* GauntletHumanLeader(Player* bot)
    {
        if (!bot || !bot->GetGroup() || !bot->IsInWorld()) return nullptr;
        Player* leader = bot->GetMap()->GetPlayer(bot->GetGroup()->GetLeaderGuid());
        return leader && !leader->GetPlayerbotAI() && leader->IsAlive() && leader->IsInMap(bot)
            && !leader->IsBeingTeleported() ? leader : nullptr;
    }

    inline Player* GauntletTank(Player* bot)
    {
        Player* best = nullptr;
        if (!bot || !bot->GetGroup()) return best;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot) || member->IsBeingTeleported()
                || !PlayerbotAI::IsTank(member)) continue;
            bool const paladin = member->GetPlayerbotAI() && member->getClass() == CLASS_PALADIN;
            bool const incumbent = best && best->GetPlayerbotAI() && best->getClass() == CLASS_PALADIN;
            if (!best || (paladin && !incumbent) || (paladin == incumbent && member->GetGUIDLow() < best->GetGUIDLow()))
                best = member;
        }
        return best;
    }

    inline std::set<Unit*> GauntletEnemies(Player* bot)
    {
        std::set<Unit*> enemies;
        if (!bot || !bot->GetGroup()) return enemies;
        auto inspect = [&](Unit* member)
        {
            auto add = [&](Unit* enemy)
            {
                if (enemy && enemy->GetTypeId() == TYPEID_UNIT && enemy->IsAlive()
                    && enemy->IsInWorld() && enemy->IsInMap(bot) && bot->CanAttack(enemy)) enemies.insert(enemy);
            };
            for (Unit* enemy : member->getAttackers()) add(enemy);
            for (HostileReference* ref = member->getHostileRefManager().getFirst(); ref; ref = ref->next())
                if (ref->getSource()) add(ref->getSource()->getOwner());
        };
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource())
                if (member->IsAlive() && member->IsInWorld() && member->IsInMap(bot))
                {
                    inspect(member);
                    if (Pet* pet = member->GetPet()) inspect(pet);
                }
        return enemies;
    }

    // Native linking order, not GUID/Y order: the road turns at pair three.
    constexpr std::array<uint32, 4> GauntletWalkers = {{5680398, 5680400, 5680399, 5680401}};
    constexpr std::array<uint32, 4> GauntletProtectors = {{5680404, 5680403, 5680402, 5680405}};
    constexpr uint32 GauntletTempest = 5680395;

    inline Player* GauntletPullTank(Player* bot)
    {
        Player* collector = GauntletTank(bot);
        Player* puller = nullptr;
        if (!collector) return nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member != collector && member->IsAlive() && member->IsInWorld()
                && member->IsInMap(bot) && !member->IsBeingTeleported() && PlayerbotAI::IsTank(member)
                && (!puller || member->GetGUIDLow() < puller->GetGUIDLow())) puller = member;
        }
        return puller ? puller : collector;
    }

    inline bool GauntletSpawnDead(Player* bot, uint32 guid)
    {
        // An unloaded grid is not a kill. A live respawn overrides its old timer.
        if (Creature* creature = bot->GetMap()->GetCreature(guid)) return !creature->IsAlive();
        return bot->GetMap()->GetPersistentState()->GetCreatureRespawnTime(guid) > time(nullptr);
    }

    // The road ended when the Tempest died. Remaining spawned adds are ordinary
    // combat targets from then on, not a reason to keep walking road seats.
    inline bool GauntletFinished(Player* bot)
    {
        return GauntletSpawnDead(bot, GauntletTempest);
    }

    struct GauntletProgress
    {
        bool captured = false, released = false, fourthDelivered = false, firstPairsEngaged = false;
        size_t firstReinforcementCount = 0;
        std::set<ObjectGuid> firstReinforcements;
        std::set<uint32> wallPassed, entered;
    };

    inline GauntletProgress& GauntletMemory(Player* bot)
    {
        static thread_local std::map<uint64, GauntletProgress> progress;
        return progress[(uint64(bot->GetInstanceId()) << 32) | bot->GetGroup()->GetId()];
    }

    inline Player* GauntletFollowLeader(Player* bot)
    {
        Player* leader = GauntletHumanLeader(bot);
        if (!leader || !GauntletActive(bot)) return nullptr;
        Player* tank = GauntletTank(bot);
        if (tank && tank->GetPlayerbotAI() && tank->getClass() == CLASS_PALADIN) return nullptr;
        auto& progress = GauntletMemory(bot);
        if (progress.firstPairsEngaged) return nullptr;
        for (size_t i = 0; i < 2; ++i)
            for (uint32 guid : {GauntletWalkers[i], GauntletProtectors[i]})
            {
                if (GauntletSpawnDead(bot, guid)) continue;
                Creature* enemy = bot->GetMap()->GetCreature(guid);
                if (!enemy || !enemy->IsInCombat()) return leader;
            }
        progress.firstPairsEngaged = true;
        return nullptr;
    }

    inline uint32 GauntletStage(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup()) return 0;
        auto& progress = GauntletMemory(bot);
        if (!GauntletActive(bot)) { progress = {}; return 0; }
        Player* collector = GauntletTank(bot);
        if (!collector || !GauntletHumanLeader(bot))
        { progress = {}; return 0; }
        // Opening progression follows windwalker deaths, not protector cleanup.
        if (!GauntletSpawnDead(bot, GauntletWalkers[0]) || !GauntletSpawnDead(bot, GauntletWalkers[1]))
            return 1;
        if (!GauntletSpawnDead(bot, GauntletWalkers[2]))
        { return 2; }
        if (!progress.captured)
        {
            // Native eagles and warriors have independent recurring timers.
            // Freeze the engaged backlog here, rather than waiting for a gap
            // in all future spawns before we can pull the Tempest to stop them.
            for (Unit* enemy : GauntletEnemies(bot))
                if (enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior)
                    progress.firstReinforcements.insert(enemy->GetObjectGuid());
            progress.captured = true;
            progress.firstReinforcementCount = progress.firstReinforcements.size();
        }
        for (auto it = progress.firstReinforcements.begin(); it != progress.firstReinforcements.end(); )
        {
            Unit* enemy = bot->GetMap()->GetUnit(*it);
            // An unloaded reference is not proof of a kill.
            if (enemy && !enemy->IsAlive()) it = progress.firstReinforcements.erase(it);
            else ++it;
        }
        if (!progress.released)
        {
            // Clear half of the frozen backlog, then stop the recurring spawns
            // by engaging Tempest. Newly arriving adds do not reset this goal.
            if (progress.firstReinforcements.size() > progress.firstReinforcementCount / 2) return 3;
            bool ready = true;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)
                    || member->IsBeingTeleported() || collector->GetDistance(member) > 35.0f) ready = false;
            }
            for (Unit* enemy : GauntletEnemies(bot))
            {
                if (enemy->IsCrowdControlled() || !static_cast<Creature*>(enemy)->IsElite()) continue;
                Unit* victim = enemy->GetVictim();
                if (!victim || !victim->IsPlayer() || !PlayerbotAI::IsTank(static_cast<Player*>(victim))
                    || !bot->GetGroup()->IsMember(victim->GetObjectGuid())
                    || enemy->getThreatManager().getThreat(victim) <= 0.0f) ready = false;
            }
            progress.released = ready;
        }
        // Once dispatched, a fresh reinforcement must not recall the puller.
        return progress.released ? 4 : 3;
    }

    inline int GauntletDamagePriority(Player* bot, Unit* enemy)
    {
        if (!enemy || !enemy->IsCreature() || !bot || PlayerbotAI::IsTank(bot)) return -1;
        uint32 const stage = GauntletStage(bot);
        if (!stage) return -1;
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        size_t const walkers = stage == 1 ? 2 : stage == 2 ? 3 : 0;
        for (size_t i = 0; i < walkers; ++i)
            if (guid == GauntletWalkers[i]) return 5;
        if (stage == 3 && GauntletMemory(bot).firstReinforcements.count(enemy->GetObjectGuid())) return 5;
        if (stage >= 4 && (enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior
            || enemy->GetEntry() == NPC_PROTECTOR || enemy->GetEntry() == NPC_WIND_WALKER)) return 5;
        return -1;
    }

    // Walkers share priority 5. Their scripted order is only a same-tier tie-break.
    inline int GauntletDamageOrder(Player* bot, Unit* enemy)
    {
        if (!enemy || !enemy->IsCreature() || !bot || PlayerbotAI::IsTank(bot)) return 0;
        uint32 const stage = GauntletStage(bot);
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        size_t const walkers = stage == 1 ? 2 : stage == 2 ? 3 : 0;
        for (size_t i = 0; i < walkers; ++i)
            if (guid == GauntletWalkers[i]) return int(i) + 1;
        return 0;
    }

    inline bool GauntletDamageHeld(Player* bot, Unit* enemy)
    {
        if (!enemy || !enemy->IsCreature() || static_cast<Creature*>(enemy)->GetDbGuid() != GauntletTempest
            || !bot || PlayerbotAI::IsTank(bot) || !GauntletStage(bot)) return false;
        for (Unit* other : GauntletEnemies(bot))
            if (other != enemy && (other->GetEntry() == GauntletEagle || other->GetEntry() == GauntletWarrior
                || other->GetEntry() == NPC_PROTECTOR || other->GetEntry() == NPC_WIND_WALKER)) return true;
        return false;
    }

    inline bool GauntletAdvanceReady(Player* bot)
    {
        // The first windwalker kill releases the whole raid's walking approach.
        return GauntletStage(bot) && GauntletSpawnDead(bot, GauntletWalkers[0]);
    }

    inline bool GauntletTankAdvance(Player* bot)
    {
        return bot && PlayerbotAI::IsTank(bot) && GauntletAdvanceReady(bot)
            && !GauntletSpawnDead(bot, GauntletTempest);
    }

    inline bool GauntletBurstTarget(Player* bot, Unit* enemy)
    {
        if (!bot || !enemy || !enemy->IsCreature() || !enemy->IsInMap(bot)
            || !partypos::EngagedByParty(bot, enemy) || GauntletStage(bot) != 1) return false;
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        return guid == GauntletWalkers[0] || guid == GauntletWalkers[1];
    }

    inline bool GauntletRunIn(Player* bot)
    {
        if (!GauntletAdvanceReady(bot) || PlayerbotAI::IsTank(bot)) return false;
        auto& entered = GauntletMemory(bot).entered;
        if (bot->GetDistance(223.0f, 1357.0f, 49.19143f, DIST_CALC_NONE) <= 9.0f)
            entered.insert(bot->GetGUIDLow());
        return !entered.count(bot->GetGUIDLow());
    }

    inline DynamicObject* GauntletConsecration(Player* bot, Player* tank);
    inline bool InsideConsecration(Unit* unit, DynamicObject* ground);

    inline bool GauntletFourthDelivered(Player* bot)
    {
        if (GauntletStage(bot) < 4) return false;
        auto& progress = GauntletMemory(bot);
        if (progress.fourthDelivered) return true;
        Player* collector = GauntletTank(bot);
        DynamicObject* ground = GauntletConsecration(bot, collector);
        for (uint32 guid : {GauntletWalkers[3], GauntletProtectors[3]})
        {
            if (GauntletSpawnDead(bot, guid)) continue;
            Creature* enemy = bot->GetMap()->GetCreature(guid);
            if (!enemy || !InsideConsecration(enemy, ground) || enemy->GetVictim() != collector
                || enemy->getThreatManager().getThreat(collector) <= 0.0f) return false;
        }
        // Keep the handoff once both living enemies reached the receiving tank;
        // a later Consecration gap must not recall the dispatched puller.
        progress.fourthDelivered = true;
        return true;
    }

    inline Player* GauntletAssignedTank(Player* bot, Unit* enemy)
    {
        if (!enemy || !GauntletStage(bot) || !enemy->IsCreature()) return nullptr;
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        if (guid == GauntletTempest) return GauntletPullTank(bot);
        for (size_t i = 0; i < GauntletWalkers.size(); ++i)
            if (guid == GauntletWalkers[i] || guid == GauntletProtectors[i])
            {
                if (i < 3) return GauntletTank(bot);
                if (i == 3 && (GauntletFourthDelivered(bot)
                    || InsideConsecration(enemy, GauntletConsecration(bot, GauntletTank(bot)))))
                    return GauntletTank(bot);
                return GauntletPullTank(bot);
            }
        if (enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior)
            return GauntletTank(bot);
        return nullptr;
    }

    inline bool GauntletPermitsPull(Player* bot, Unit* enemy)
    {
        if (!GauntletTankAdvance(bot) || !enemy || !enemy->IsCreature() || !enemy->IsInMap(bot)) return false;
        uint32 const stage = GauntletStage(bot);
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        if (stage == 1) return guid == GauntletWalkers[1] || guid == GauntletProtectors[1];
        if (guid == GauntletTempest) return stage >= 4 && GauntletFourthDelivered(bot);
        size_t const pairs = stage < 4 ? 3 : 4;
        for (size_t i = 0; i < pairs; ++i)
            if (guid == GauntletWalkers[i] || guid == GauntletProtectors[i]) return true;
        return false;
    }


    inline bool GauntletAdvanceSlot(Player* bot, partypos::Slot& out)
    {
        if (!GauntletTankAdvance(bot)) return false;
        uint32 const stage = GauntletStage(bot);
        bool const collector = bot == GauntletTank(bot);
        uint32 guid = 0, phase = 0;
        out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, bot);
        out.x = 236.619034f; out.y = 1383.934814f; out.z = 45.590046f;
        auto pulled = [&](size_t i)
        {
            Creature* walker = bot->GetMap()->GetCreature(GauntletWalkers[i]);
            Creature* protector = bot->GetMap()->GetCreature(GauntletProtectors[i]);
            return (walker && walker->IsAlive() && walker->IsInCombat())
                || (protector && protector->IsAlive() && protector->IsInCombat());
        };
        if (stage == 1)
        {
            // Walk the raid into wave two. Keep the original near-side point
            // until its windwalker dies, rather than sending one tank ahead.
            out.x = 225.0f; out.y = 1380.0f; out.z = 45.38220f;
            Player* lead = GauntletTank(bot);
            if (!collector && lead->GetPositionY() > 1383.0f)
            { out.x = lead->GetPositionX(); out.y = lead->GetPositionY() + 4.0f; out.z = lead->GetPositionZ(); }
        }
        if (!collector && stage == 2 && !pulled(2))
        { guid = GauntletWalkers[2]; phase = 1; }
        if (!collector && stage >= 4)
        {
            if (!GauntletFourthDelivered(bot))
            {
                if (!pulled(3))
                { guid = GauntletSpawnDead(bot, GauntletWalkers[3]) ? GauntletProtectors[3] : GauntletWalkers[3]; phase = 2; }
                else phase = 3;
            }
            else
            {
                Creature* tempest = bot->GetMap()->GetCreature(GauntletTempest);
                if (!tempest || !tempest->IsInCombat()) { guid = GauntletTempest; phase = 4; }
                else
                {
                    // Put the mob at B, accounting for its native chase stop
                    // distance and the tank's current (including bear) model.
                    CreatureData const* spawn = sObjectMgr.GetCreatureData(GauntletTempest);
                    if (!spawn) return false;
                    float const dx = spawn->posX - 249.0f, dy = spawn->posY - 1375.0f;
                    float const length = std::sqrt(dx * dx + dy * dy);
                    float const stop = 0.5f * bot->GetCombinedCombatReach(tempest, true);
                    out.x = 249.0f - stop * dx / length;
                    out.y = 1375.0f - stop * dy / length;
                    out.z = 49.32108f;
                    if (!partypos::TerrainOK(bot->GetMap(), out.z, out.x, out.y, out.z, false)) return false;
                    phase = 5;
                }
            }
        }
        if (guid)
        {
            CreatureData const* spawn = sObjectMgr.GetCreatureData(guid);
            if (!spawn || spawn->mapid != 568) return false;
            out.x = spawn->posX; out.y = spawn->posY; out.z = spawn->posZ;
        }
        static thread_local std::map<uint32, std::array<uint32, 7>> last;
        auto& previous = last[bot->GetGUIDLow()];
        std::array<uint32, 9> const actors = {{GauntletWalkers[0], GauntletProtectors[0],
            GauntletWalkers[1], GauntletProtectors[1], GauntletWalkers[2], GauntletProtectors[2],
            GauntletWalkers[3], GauntletProtectors[3], GauntletTempest}};
        std::array<uint32, 9> runtime = {};
        uint32 known = 0, alive = 0, combat = 0;
        for (size_t i = 0; i < actors.size(); ++i)
            if (Creature* creature = bot->GetMap()->GetCreature(actors[i]))
            {
                known |= 1u << i;
                if (creature->IsAlive()) alive |= 1u << i;
                if (creature->IsInCombat()) combat |= 1u << i;
                runtime[i] = creature->GetGUIDLow();
            }
        uint32 const nativeState = bot->GetMap()->GetInstanceData()->GetData(TYPE_AKILZON_GAUNTLET);
        std::array<uint32, 7> const snapshot = {{stage, guid, known, alive, combat, nativeState, phase}};
        if (previous != snapshot)
        {
            previous = snapshot;
            sLog.outError("[GAUNTLET-STAGE] inst=%u bot=%u stage=%u collector=%u puller=%u goalDbGuid=%u gauntletState=%u phase=%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), stage, GauntletTank(bot)->GetGUIDLow(),
                GauntletPullTank(bot)->GetGUIDLow(), guid, nativeState, phase);
            sLog.outError("[GAUNTLET-ROAD] inst=%u bot=%u known=%u alive=%u combat=%u runtime=%u,%u,%u,%u,%u,%u,%u,%u,%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), known, alive, combat, runtime[0], runtime[1],
                runtime[2], runtime[3], runtime[4], runtime[5], runtime[6], runtime[7], runtime[8]);
        }
        return true;
    }

    inline Player* GauntletReturnTank(Player* bot, std::set<Unit*> const& enemies)
    {
        Player* best = GauntletTank(bot);
        float bestThreat = 0.0f;
        bool bestPickingUp = false;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* tank = ref->getSource();
            if (!tank || !tank->IsAlive() || !tank->IsInWorld() || !tank->IsInMap(bot)
                || tank->IsBeingTeleported() || !PlayerbotAI::IsTank(tank)) continue;
            float threat = 0.0f;
            bool pickingUp = false;
            for (Unit* enemy : enemies)
                if (enemy->GetVictim() == bot)
                {
                    threat += enemy->getThreatManager().getThreat(tank);
                    pickingUp |= tank->GetVictim() == enemy;
                }
            if ((pickingUp && !bestPickingUp) || (pickingUp == bestPickingUp && threat > bestThreat))
            { best = tank; bestThreat = threat; bestPickingUp = pickingUp; }
        }
        return best;
    }

    inline DynamicObject* GauntletConsecration(Player* bot, Player* tank = nullptr)
    {
        if (!tank) tank = GauntletTank(bot);
        if (!tank || tank->getClass() != CLASS_PALADIN || !tank->GetPlayerbotAI()) return nullptr;
        auto* objects = tank->GetPlayerbotAI()->GetAiObjectContext()
            ->GetValue<std::list<ObjectGuid>>("nearest dynamic objects no los");
        DynamicObject* best = nullptr;
        for (ObjectGuid const& guid : objects->Get())
        {
            DynamicObject* ground = tank->GetMap()->GetDynamicObject(guid);
            if (ground && ground->IsInWorld() && ground->GetCasterGuid() == tank->GetObjectGuid()
                && sSpellMgr.GetFirstSpellInChain(ground->GetSpellId()) == 26573
                && ground->GetDuration() && ground->GetRadius() > 0.0f
                && ground->GetDistance(tank, true, DIST_CALC_NONE) <= ground->GetRadius() * ground->GetRadius()
                && (!best || ground->GetDuration() > best->GetDuration())) best = ground;
        }
        return best;
    }

    inline bool InsideConsecration(Unit* unit, DynamicObject* ground)
    {
        return unit && ground && unit->IsInMap(ground)
            && ground->GetDistance(unit, true, DIST_CALC_NONE) <= ground->GetRadius() * ground->GetRadius();
    }

    // Protection permits a burst against the gathered pack. Magical damage
    // remains native; this is a threat-policy exception, not total immunity.
    inline bool ProtectedGauntletAoe(Player* bot, Unit* enemy = nullptr)
    {
        // Area admission must visit every actual victim, including idle mobs
        // outside the group's current threat references.
        if (!enemy || !GauntletActive(bot) || bot->getClass() != CLASS_WARLOCK
            || !(bot->HasAura(1022) || bot->HasAura(5599) || bot->HasAura(10278))) return false;
        DynamicObject* ground = GauntletConsecration(bot);
        return partypos::EngagedByParty(bot, enemy) && InsideConsecration(enemy, ground);
    }


    inline bool GauntletRangedPosition(Player* bot)
    {
        if (!GauntletAdvanceReady(bot)) return false;
        uint8 const role = partypos::RoleOf(bot, bot);
        return role == partypos::ROLE_MID || role == partypos::ROLE_RANGED
            || role == partypos::ROLE_HEALER || GauntletRunIn(bot);
    }

    inline bool GauntletPositionActive(Player* bot)
    {
        if (GauntletTankAdvance(bot)) return true;
        if (!GauntletAdvanceReady(bot)) return false;
        if (!GauntletActive(bot)) return false;
        Player* tank = GauntletTank(bot);
        if (!tank) return false;
        auto const enemies = GauntletEnemies(bot);
        bool loose = false;
        bool const tankRole = PlayerbotAI::IsTank(bot);
        if (GauntletRangedPosition(bot)) return true;
        for (Unit* enemy : enemies)
        {
            Unit* victim = enemy->GetVictim();
            if (victim == bot && bot != tank) return true;
            loose |= victim && (!victim->IsPlayer() || !PlayerbotAI::IsTank(static_cast<Player*>(victim)));
            if (!tankRole && bot->GetPlayerbotAI() && !bot->GetPlayerbotAI()->IsMelee(bot)
                && enemy->GetEntry() == NPC_TEMPEST) return true;
        }
        if (bot == tank) return GauntletConsecration(bot) && (enemies.size() > 2 || loose);
        return !tankRole && bot->getClass() == CLASS_WARLOCK
            && (bot->HasAura(1022) || bot->HasAura(5599) || bot->HasAura(10278));
    }

    inline bool GauntletRouteAllowed(Player* bot, partypos::Slot const& slot,
        std::vector<pullback::Point>* checkedPath = nullptr, pullback::FailureDetails* failure = nullptr)
    {
        // Native idle aggro and floor checks remain authoritative. Reinforcement
        // lanes may cross the route: they must encounter the receiving tank first.
        std::vector<pullback::Point> path;
        if (checkedPath) checkedPath->clear();
        if (!pullback::MoveAllowed(bot, slot.x, slot.y, slot.z, &path, false, nullptr, failure) || path.empty()) return false;
        auto const& end = path.back();
        float const dx = end.x - slot.x, dy = end.y - slot.y, dz = end.z - slot.z;
        if (dx * dx + dy * dy + dz * dz > 0.25f) return false;
        if (checkedPath) *checkedPath = std::move(path);
        return true;
    }


    inline bool GauntletCasterSlot(Player* bot, Player* tank, partypos::Slot& out)
    {
        if (!tank || !GauntletRangedPosition(bot)) return false;
        auto& progress = GauntletMemory(bot);
        out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, bot);
        if (bot->GetPositionY() <= 1383.0f) progress.wallPassed.insert(bot->GetGUIDLow());
        if (!progress.wallPassed.count(bot->GetGUIDLow()))
        { out.x = 219.0f; out.y = 1382.0f; out.z = 44.62169f; }
        else
        {
            size_t index = 0;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (!PlayerbotAI::IsTank(member) && member->GetGUIDLow() < bot->GetGUIDLow()) ++index;
            bool const tempest = GauntletStage(bot) >= 4 && GauntletFourthDelivered(bot);
            float const radius = tempest ? 1.0f : 2.0f;
            float const angle = float(index % 8) * 0.78539816f;
            out.x = 223.0f + radius * std::cos(angle);
            out.y = 1357.0f + radius * std::sin(angle);
            out.z = 49.19143f;
            if (!partypos::TerrainOK(bot->GetMap(), out.z, out.x, out.y, out.z, false)) return false;
        }
        pullback::FailureDetails failure;
        bool const allowed = GauntletRouteAllowed(bot, out, nullptr, &failure);
        static thread_local std::map<uint32, uint32> last;
        uint32 const now = WorldTimer::getMSTime();
        uint32& logged = last[bot->GetGUIDLow()];
        if (!allowed && (!logged || WorldTimer::getMSTimeDiff(logged, now) >= 5000))
        {
            logged = now ? now : 1;
            sLog.outError("[GAUNTLET-RANGED] bot=%u stage=%u result=blocked goal=%.2f,%.2f,%.2f routewhy=%s",
                bot->GetGUIDLow(), GauntletStage(bot), out.x, out.y, out.z, failure.reason ? failure.reason : "none");
        }
        return allowed;
    }

    inline bool GauntletAoeTargetAllowed(Player* bot, Unit* enemy)
    {
        if (!GauntletStage(bot) || (bot->getClass() != CLASS_MAGE && bot->getClass() != CLASS_WARLOCK)) return true;
        Player* tank = GauntletTank(bot);
        DynamicObject* ground = GauntletConsecration(bot, tank);
        return enemy && InsideConsecration(enemy, ground);
    }

    inline void GauntletGroundPoint(Player* bot, uint32 spellId, float& x, float& y, float& z)
    {
        if (!GauntletStage(bot)) return;
        SpellEntry const* spell = sServerFacade.LookupSpellInfo(spellId);
        if (!spell || sSpellMgr.GetFirstSpellInChain(spellId) != 10) return;
        float range = GetSpellMaxRange(sSpellRangeStore.LookupEntry(spell->rangeIndex));
        bot->ApplySpellMod(spellId, SPELLMOD_RANGE, range, false);
        float radius = 0.0f;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[i])));
        bot->ApplySpellMod(spellId, SPELLMOD_RADIUS, radius, false);
        float const dx = x - bot->GetPositionX(), dy = y - bot->GetPositionY(), dz = z - bot->GetPositionZ();
        float const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (range <= 1.0f || distance <= range - 0.5f || distance > range - 0.5f + radius) return;
        float const ratio = (range - 0.5f) / distance;
        float px = bot->GetPositionX() + ratio * dx, py = bot->GetPositionY() + ratio * dy, pz = z;
        if (!partypos::TerrainOK(bot->GetMap(), z, px, py, pz, false)) return;
        float const ex = px - x, ey = py - y, ez = pz - z;
        if (ex * ex + ey * ey + ez * ez > radius * radius) return;
        // Keep the pack covered from its near side; ordinary core cast checks
        // still decide range, line of sight, power and the final landing point.
        x = px; y = py; z = pz;
    }

    // Feed the existing mechanic slot executor: OT returns into the ground
    // effect instead of starting an independent radial flee controller.
    inline bool GauntletSlot(Player* bot, partypos::Slot& out)
    {
        if (GauntletAdvanceSlot(bot, out)) return GauntletRouteAllowed(bot, out);
        if (!GauntletAdvanceReady(bot)) return false;
        if (GauntletStage(bot) == 1)
        {
            Player* lead = GauntletTank(bot);
            if (!lead) return false;
            // Walk together through wave two; fixed support slots start after
            // its windwalker dies, not while the collector is still advancing.
            out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, lead);
            out.x = lead->GetPositionX(); out.y = lead->GetPositionY() + 4.0f; out.z = lead->GetPositionZ();
            return partypos::TerrainOK(bot->GetMap(), out.z, out.x, out.y, out.z, false)
                && GauntletRouteAllowed(bot, out);
        }
        if (!GauntletActive(bot)) return false;
        Player* tank = GauntletTank(bot);
        if (!tank) return false;
        auto const enemies = GauntletEnemies(bot);
        bool pursued = false, loose = false, holding = false;
        for (Unit* enemy : enemies)
        {
            Unit* victim = enemy->GetVictim();
            pursued |= victim == bot;
            holding |= victim == bot && bot != tank;
            loose |= victim && (!victim->IsPlayer() || !PlayerbotAI::IsTank(static_cast<Player*>(victim)));
        }
        bool const tankRole = PlayerbotAI::IsTank(bot);
        if (!tankRole && pursued) tank = GauntletReturnTank(bot, enemies);
        if (!tank) return false;
        bool const protectedCaster = bot->getClass() == CLASS_WARLOCK
            && (bot->HasAura(1022) || bot->HasAura(5599) || bot->HasAura(10278));
        if (!tankRole && (GauntletRunIn(bot) || (!pursued && GauntletRangedPosition(bot))))
        {
            if (GauntletCasterSlot(bot, tank, out)) return true;
            // Keep the current point while no safe route exists; never replace
            // a failed ranged side slot with the centre of the receiving pack.
            out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, tank);
            out.x = bot->GetPositionX(); out.y = bot->GetPositionY(); out.z = bot->GetPositionZ();
            return true;
        }
        DynamicObject* ground = GauntletConsecration(bot, tank);
        if (bot == tank)
        {
            if (!ground || (enemies.size() <= 2 && !loose)) return false;
        }
        else if (!(tankRole ? holding : pursued || protectedCaster)) return false;
        out.guid = bot->GetGUIDLow();
        out.role = partypos::RoleOf(bot, tank);
        out.x = ground ? ground->GetPositionX() : tank->GetPositionX();
        out.y = ground ? ground->GetPositionY() : tank->GetPositionY();
        out.z = ground ? ground->GetPositionZ() : tank->GetPositionZ();
        // An old ground effect must not pull the group away from the tank that
        // is currently receiving the pursuer. Fall back only to that live tank.
        float const range = partypos::UsableCombatCenterRange(bot, tank, out.role);
        if (tank->GetDistance(out.x, out.y, out.z, DIST_CALC_NONE) > range * range)
        { ground = nullptr; out.x = tank->GetPositionX(); out.y = tank->GetPositionY(); out.z = tank->GetPositionZ(); }
        // A pursued caster must bring the enemy to the receiver, rather than
        // stopping at a ground-effect edge six yards away from that tank.
        if (InsideConsecration(bot, ground) && (!pursued || bot->GetDistance(tank) <= 2.0f))
        { out.x = bot->GetPositionX(); out.y = bot->GetPositionY(); out.z = bot->GetPositionZ(); }
        bool const reachable = GauntletRouteAllowed(bot, out);
        if (!tankRole && pursued)
        {
            static thread_local std::map<uint32, uint32> lastLog;
            uint32 const now = WorldTimer::getMSTime();
            uint32& last = lastLog[bot->GetGUIDLow()];
            if (!last || WorldTimer::getMSTimeDiff(last, now) >= 1000)
            {
                last = now ? now : 1;
                sLog.outError("[GAUNTLET-RETURN] bot=%u tank=%u ground=%u inside=%u distance=%.2f goal=%.2f,%.2f,%.2f reachable=%u",
                    bot->GetGUIDLow(), tank->GetGUIDLow(), ground ? ground->GetGUIDLow() : 0,
                    uint32(InsideConsecration(bot, ground)),
                    std::sqrt(bot->GetDistance(out.x, out.y, out.z, DIST_CALC_NONE)), out.x, out.y, out.z, uint32(reachable));
            }
        }
        return reachable;
    }

    inline Player* MainTank(Player* bot)
    {
        Group* group = bot->GetGroup();
        Player* first = nullptr;
        if (!group) return nullptr;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)
                || !PlayerbotAI::IsTank(member)) continue;
            if (group->IsLeader(member->GetObjectGuid())) return member;
            if (!first) first = member;
        }
        return first;
    }

    inline Creature* ActiveBoss(Player* bot)
    {
        if (bot->GetMapId() != 568 || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_AKILZON) != IN_PROGRESS) return nullptr;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_AKILZON, true);
        return boss && boss->IsAlive() ? boss : nullptr;
    }

    inline bool OpeningHeld(Player* bot, Unit* boss)
    {
        Player* tank = MainTank(bot);
        if (!tank || bot == tank) return false;
        if (!boss->IsInCombat()) return true;
        Unit* victim = boss->GetVictim();
        if (victim && victim != tank && victim->IsPlayer()
            && PlayerbotAI::IsTank(static_cast<Player*>(victim))
            && bot->GetGroup()->IsMember(victim->GetObjectGuid()))
            tank = static_cast<Player*>(victim);
        return boss->GetVictim() != tank || boss->getThreatManager().getThreat(tank)
            < std::max(1000.0f, float(sPlayerbotAIConfig.waitForAttackThreatLeadBoss));
    }

    inline bool RecoverBoss(PlayerbotAI* ai, Creature* boss)
    {
        Player* bot = ai->GetBot();
        if (MainTank(bot) != bot || boss->GetVictim() == bot || !boss->CanAttackOnSight(bot)) return false;
        uint32 spell = 0;
        Unit* target = boss;
        switch (bot->getClass())
        {
            case CLASS_DRUID: spell = 6795; break;
            case CLASS_WARRIOR: spell = 355; break;
            case CLASS_PALADIN:
                spell = 31789;
                target = boss->GetVictim();
                if (!target || !target->IsPlayer() || !bot->GetGroup()->IsMember(target->GetObjectGuid()))
                    return false;
                break;
            default: return false;
        }
        return sServerFacade.IsSpellReady(bot, spell) && ai->CanCastSpell(spell, target, 0)
            && ai->CastSpell(spell, target);
    }

    inline std::vector<Creature*> LiveEagles(Creature* boss)
    {
        std::vector<Creature*> eagles;
        auto& store = boss->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* eagle = it->second;
            if (eagle && eagle->GetEntry() == Eagle && eagle->IsAlive() && eagle->IsInWorld()
                && eagle->GetSpawnerGuid() == boss->GetObjectGuid())
                eagles.push_back(eagle);
        }
        return eagles;
    }
}
