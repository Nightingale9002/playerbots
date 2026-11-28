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

    inline bool GauntletActive(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup()) return false;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_AKILZON) != NOT_STARTED) return false;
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

    inline Player* GauntletTank(Player* bot)
    {
        Player* best = nullptr;
        if (!bot || !bot->GetGroup()) return best;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot) || member->IsBeingTeleported()
                || !PlayerbotAI::IsTank(member)) continue;
            bool const paladin = member->getClass() == CLASS_PALADIN;
            bool const incumbent = best && best->getClass() == CLASS_PALADIN;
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

    struct GauntletProgress
    {
        bool captured = false, released = false, fourthDelivered = false;
        std::set<ObjectGuid> firstReinforcements;
    };

    inline GauntletProgress& GauntletMemory(Player* bot)
    {
        static thread_local std::map<uint64, GauntletProgress> progress;
        return progress[(uint64(bot->GetInstanceId()) << 32) | bot->GetGroup()->GetId()];
    }

    inline uint32 GauntletStage(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup()) return 0;
        auto& progress = GauntletMemory(bot);
        if (!GauntletActive(bot)) { progress = {}; return 0; }
        Player* collector = GauntletTank(bot);
        if (!collector || !collector->GetPlayerbotAI()
            || !collector->GetPlayerbotAI()->HasStrategy("dungeon route", ::BotState::BOT_STATE_COMBAT))
        { progress = {}; return 0; }
        if (!GauntletSpawnDead(bot, GauntletWalkers[0]) || !GauntletSpawnDead(bot, GauntletWalkers[1]))
        { progress = {}; return 1; }
        if (!GauntletSpawnDead(bot, GauntletWalkers[2]))
        { progress = {}; return 2; }
        if (!progress.captured)
        {
            // Native eagles and warriors have independent recurring timers.
            // Freeze the engaged backlog here, rather than waiting for a gap
            // in all future spawns before we can pull the Tempest to stop them.
            for (Unit* enemy : GauntletEnemies(bot))
                if (enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior)
                    progress.firstReinforcements.insert(enemy->GetObjectGuid());
            progress.captured = true;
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
            if (!progress.firstReinforcements.empty()) return 3;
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

    inline bool GauntletDamageHeld(Player* bot, Unit* enemy)
    {
        if (!enemy || !enemy->IsCreature() || static_cast<Creature*>(enemy)->GetDbGuid() != GauntletTempest
            || !bot || PlayerbotAI::IsTank(bot) || !GauntletStage(bot)) return false;
        for (Unit* other : GauntletEnemies(bot))
            if (other != enemy && (other->GetEntry() == GauntletEagle || other->GetEntry() == GauntletWarrior
                || other->GetEntry() == NPC_PROTECTOR || other->GetEntry() == NPC_WIND_WALKER)) return true;
        return false;
    }

    inline bool GauntletTankAdvance(Player* bot)
    {
        return bot && PlayerbotAI::IsTank(bot) && GauntletStage(bot) != 0
            && !GauntletSpawnDead(bot, GauntletTempest);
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
                if (i == 0) return GauntletTank(bot);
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
        if (guid == GauntletTempest) return stage >= 4 && GauntletFourthDelivered(bot);
        size_t const pairs = stage == 1 ? 2 : stage < 4 ? 3 : 4;
        for (size_t i = 0; i < pairs; ++i)
            if (guid == GauntletWalkers[i] || guid == GauntletProtectors[i]) return true;
        return false;
    }

    inline bool GauntletAdvanceSlot(Player* bot, partypos::Slot& out)
    {
        if (!GauntletTankAdvance(bot)) return false;
        uint32 const stage = GauntletStage(bot);
        bool const collector = bot == GauntletTank(bot);
        uint32 guid = stage == 1 ? GauntletWalkers[1] : GauntletWalkers[2];
        if (stage == 1 && collector)
        {
            Creature* first = bot->GetMap()->GetCreature(GauntletWalkers[0]);
            Creature* protector = bot->GetMap()->GetCreature(GauntletProtectors[0]);
            if (!(first && first->IsInCombat()) && !(protector && protector->IsInCombat())
                && !GauntletSpawnDead(bot, GauntletWalkers[0])) guid = GauntletWalkers[0];
        }
        if (stage >= 4)
        {
            if (!collector || GauntletPullTank(bot) == bot)
            {
                if (GauntletFourthDelivered(bot)) guid = GauntletTempest;
                else
                {
                    Creature* fourth = bot->GetMap()->GetCreature(GauntletWalkers[3]);
                    Creature* protector = bot->GetMap()->GetCreature(GauntletProtectors[3]);
                    bool const pulled = (fourth && fourth->IsAlive() && fourth->IsInCombat())
                        || (protector && protector->IsAlive() && protector->IsInCombat());
                    // The collector stays in place. The second tank brings the
                    // fourth pair back and waits for the actual threat handoff.
                    guid = pulled ? GauntletWalkers[2] : GauntletSpawnDead(bot, GauntletWalkers[3])
                        ? GauntletProtectors[3] : GauntletWalkers[3];
                }
            }
        }
        CreatureData const* spawn = sObjectMgr.GetCreatureData(guid);
        if (!spawn || spawn->mapid != 568) return false;
        out.guid = bot->GetGUIDLow();
        out.role = partypos::RoleOf(bot, bot);
        out.x = spawn->posX; out.y = spawn->posY; out.z = spawn->posZ;
        static thread_local std::map<uint32, std::array<uint32, 5>> last;
        auto& previous = last[bot->GetGUIDLow()];
        std::array<uint32, 9> actors = {{GauntletWalkers[0], GauntletProtectors[0],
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
        std::array<uint32, 5> const snapshot = {{stage, guid, known, alive, combat}};
        if (previous != snapshot)
        {
            previous = snapshot;
            sLog.outError("[GAUNTLET-STAGE] inst=%u bot=%u stage=%u collector=%u puller=%u goalDbGuid=%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), stage, GauntletTank(bot)->GetGUIDLow(),
                GauntletPullTank(bot)->GetGUIDLow(), guid);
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

    inline bool GauntletPositionActive(Player* bot)
    {
        if (GauntletTankAdvance(bot)) return true;
        if (!GauntletActive(bot)) return false;
        Player* tank = GauntletTank(bot);
        if (!tank) return false;
        auto const enemies = GauntletEnemies(bot);
        bool loose = false;
        bool const tankRole = PlayerbotAI::IsTank(bot);
        uint32 const stage = GauntletStage(bot);
        if (!tankRole && stage && (bot->getClass() == CLASS_MAGE || bot->getClass() == CLASS_WARLOCK)) return true;
        for (Unit* enemy : enemies)
        {
            Unit* victim = enemy->GetVictim();
            if (victim == bot && bot != tank) return true;
            loose |= victim && (!victim->IsPlayer() || !PlayerbotAI::IsTank(static_cast<Player*>(victim)));
            if (!tankRole && bot->GetPlayerbotAI() && !bot->GetPlayerbotAI()->IsMelee(bot)
                && enemy->GetEntry() == NPC_TEMPEST) return true;
        }
        if (!tankRole && stage && bot->GetDistance(tank) > 18.0f) return true;
        if (bot == tank) return GauntletConsecration(bot) && (enemies.size() > 2 || loose);
        return !tankRole && bot->getClass() == CLASS_WARLOCK
            && (bot->HasAura(1022) || bot->HasAura(5599) || bot->HasAura(10278));
    }

    inline bool GauntletRouteAllowed(Player* bot, partypos::Slot const& slot)
    {
        // Ordinary returns share the normal movement safety gate. Warning-floor
        // escapes retain their dedicated, higher-priority movement owner.
        std::vector<pullback::Point> path;
        if (!pullback::MoveAllowed(bot, slot.x, slot.y, slot.z, &path) || path.empty()) return false;
        auto const& end = path.back();
        float const dx = end.x - slot.x, dy = end.y - slot.y, dz = end.z - slot.z;
        return dx * dx + dy * dy + dz * dz <= 0.25f;
    }

    inline bool GauntletCasterSlot(Player* bot, Player* tank, partypos::Slot& out)
    {
        uint32 const stage = GauntletStage(bot);
        if (!stage || (bot->getClass() != CLASS_MAGE && bot->getClass() != CLASS_WARLOCK)) return false;
        if (stage >= 4)
        {
            bool trash = false;
            for (Unit* enemy : GauntletEnemies(bot))
                trash |= enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior
                    || enemy->GetEntry() == NPC_PROTECTOR || enemy->GetEntry() == NPC_WIND_WALKER;
            if (!trash) return false; // Resume the Tempest's ranged position.
        }
        CreatureData const* center = sObjectMgr.GetCreatureData(GauntletWalkers[stage == 1 ? 1 : 2]);
        CreatureData const* previous = sObjectMgr.GetCreatureData(GauntletWalkers[stage == 1 ? 0 : 1]);
        CreatureData const* next = sObjectMgr.GetCreatureData(GauntletWalkers[stage == 1 ? 2 : 3]);
        if (!center || !previous || !next) return false;
        auto roadDistanceSq = [](float x, float y, CreatureData const* a, CreatureData const* b)
        {
            float const dx = b->posX - a->posX, dy = b->posY - a->posY;
            float const length = dx * dx + dy * dy;
            float const t = length > 0.01f ? std::max(0.0f, std::min(1.0f,
                ((x - a->posX) * dx + (y - a->posY) * dy) / length)) : 0.0f;
            float const ex = x - a->posX - dx * t, ey = y - a->posY - dy * t;
            return ex * ex + ey * ey;
        };
        float const range = std::min(27.0f, partypos::UsableCombatCenterRange(bot, tank, partypos::ROLE_RANGED) - 2.0f);
        auto accept = [&](float x, float y, float z)
        {
            float const dx = x - center->posX, dy = y - center->posY;
            if (dx * dx + dy * dy < 18.0f * 18.0f || dx * dx + dy * dy > range * range
                || std::abs(z - center->posZ) > 4.0f
                || roadDistanceSq(x, y, previous, center) < 10.0f * 10.0f
                || roadDistanceSq(x, y, center, next) < 10.0f * 10.0f
                || !partypos::SlotHasLosTo(tank, bot->GetMap(), x, y, z)) return false;
            out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, tank);
            out.x = x; out.y = y; out.z = z;
            return GauntletRouteAllowed(bot, out);
        };
        // Retain a valid side position so ordinary target changes do not make
        // the casters orbit the pack. Every endpoint and route remains checked.
        if (accept(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ())) return true;
        float const incoming = std::atan2(center->posY - previous->posY, center->posX - previous->posX);
        float const side = bot->getClass() == CLASS_MAGE ? 1.0f : -1.0f;
        for (float distance : {21.0f, 18.0f, 24.0f})
            for (float offset : {1.5707963f, -1.5707963f, 2.0943951f, -2.0943951f, 1.0471976f, -1.0471976f})
            {
                if (distance > range) continue;
                float const x = center->posX + distance * std::cos(incoming + side * offset);
                float const y = center->posY + distance * std::sin(incoming + side * offset);
                float z = center->posZ;
                if (partypos::TerrainOK(bot->GetMap(), center->posZ, x, y, z, false) && accept(x, y, z)) return true;
            }
        return false;
    }

    inline bool GauntletAoeTargetAllowed(Player* bot, Unit* enemy)
    {
        if (!GauntletStage(bot) || (bot->getClass() != CLASS_MAGE && bot->getClass() != CLASS_WARLOCK)) return true;
        Player* tank = GauntletTank(bot);
        DynamicObject* ground = GauntletConsecration(bot, tank);
        return enemy && InsideConsecration(enemy, ground);
    }

    // Feed the existing mechanic slot executor: OT returns into the ground
    // effect instead of starting an independent radial flee controller.
    inline bool GauntletSlot(Player* bot, partypos::Slot& out)
    {
        if (GauntletAdvanceSlot(bot, out)) return GauntletRouteAllowed(bot, out);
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
        if (!tankRole && !pursued && GauntletCasterSlot(bot, tank, out)) return true;
        // Ranged damage stays beyond Thunderclap while the tanks hold Tempest.
        // A pursued player must first bring the loose enemy back to the tank.
        if (!tankRole && !pursued && !protectedCaster && bot->GetPlayerbotAI() && !bot->GetPlayerbotAI()->IsMelee(bot))
            for (Unit* enemy : enemies)
                if (enemy->GetEntry() == NPC_TEMPEST)
                {
                    out.guid = bot->GetGUIDLow();
                    out.role = partypos::RoleOf(bot, enemy);
                    float const dx = bot->GetPositionX() - enemy->GetPositionX();
                    float const dy = bot->GetPositionY() - enemy->GetPositionY();
                    float const dz = bot->GetPositionZ() - enemy->GetPositionZ();
                    float const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (distance >= 31.0f && distance <= 35.0f && bot->IsWithinLOSInMap(enemy, true))
                    {
                        out.x = bot->GetPositionX(); out.y = bot->GetPositionY(); out.z = bot->GetPositionZ();
                        return GauntletRouteAllowed(bot, out);
                    }
                    float const angle = distance > 0.1f ? std::atan2(dy, dx) : enemy->GetAngle(tank);
                    for (float offset : {0.0f, 0.2f, -0.2f, 0.4f, -0.4f})
                    {
                        float x = enemy->GetPositionX() + 32.0f * std::cos(angle + offset);
                        float y = enemy->GetPositionY() + 32.0f * std::sin(angle + offset);
                        float z = 0.0f;
                        if (!partypos::TerrainOK(bot->GetMap(), enemy->GetPositionZ(), x, y, z, false)
                            || !partypos::SlotHasLosTo(enemy, bot->GetMap(), x, y, z)) continue;
                        float const height = z - enemy->GetPositionZ();
                        if (std::abs(height) >= 32.0f) continue;
                        float const radius = std::sqrt(32.0f * 32.0f - height * height);
                        x = enemy->GetPositionX() + radius * std::cos(angle + offset);
                        y = enemy->GetPositionY() + radius * std::sin(angle + offset);
                        if (!partypos::TerrainOK(bot->GetMap(), z, x, y, z, false)
                            || !partypos::SlotHasLosTo(enemy, bot->GetMap(), x, y, z)) continue;
                        float const ex = x - enemy->GetPositionX(), ey = y - enemy->GetPositionY();
                        float const ez = z - enemy->GetPositionZ();
                        float const distanceSq = ex * ex + ey * ey + ez * ez;
                        if (distanceSq < 31.0f * 31.0f || distanceSq > 35.0f * 35.0f) continue;
                        out.x = x; out.y = y; out.z = z;
                        if (GauntletRouteAllowed(bot, out)) return true;
                    }
                }
        DynamicObject* ground = GauntletConsecration(bot, tank);
        if (!tankRole && !pursued && !protectedCaster && GauntletStage(bot) && bot->GetDistance(tank) > 18.0f)
        {
            out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, tank);
            out.x = tank->GetPositionX(); out.y = tank->GetPositionY(); out.z = tank->GetPositionZ();
            return GauntletRouteAllowed(bot, out);
        }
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
