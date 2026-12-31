#pragma once
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/EncounterGroupRuntime.h"

// Console-only SIM fixture for native encounter tests and explicit staging.
// Public-map probes isolate recognition/priority; they are not dungeon acceptance.
#include "playerbot/strategy/values/HazardsValue.h"
#include "playerbot/strategy/values/FreeMoveValues.h"
#include "playerbot/strategy/values/PossibleTargetsValue.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/AuraHazardRules.h"
#include "playerbot/CastAvoidance.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include <algorithm>
#include <list>
#include <set>
#include <vector>
#include <sstream>
#include <limits>
#include "Groups/Group.h"
#include "Maps/MapPersistentStateMgr.h"
#include "Entities/Totem.h"
#include "Entities/Pet.h"
#include "Entities/GameObject.h"
#include "Entities/CreatureLinkingMgr.h"
#include "Server/WorldSession.h"
#include "Server/Opcodes.h"
#include "Movement/MoveSpline.h"
#include "AI/BaseAI/CreatureAI.h"
#include "Chat/Chat.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"

namespace simmechanic
{
    struct Probe
    {
        ObjectGuid boss;
        bool nativeSpawn = false;
        uint32 started = 0;
        float x = 0, y = 0, z = 0;
        uint64 taken = 0, dealt = 0, casts = 0;
    };

    inline std::map<uint32, Probe>& Probes()
    {
        static std::map<uint32, Probe> probes;
        return probes;
    }

    inline void JanalaiSnapshot(Player* bot, Creature* boss, bool nativeSpawn)
    {
        if (bot->GetMapId() != 568 || !nativeSpawn || !boss || boss->GetEntry() != NPC_JANALAI
            || !boss->IsInWorld() || !boss->IsInMap(bot) || !bot->GetGroup()
            || bot->GetGroup()->GetLeaderGuid() != bot->GetObjectGuid()) return;
        CreatureData const* data = sObjectMgr.GetCreatureData(boss->GetDbGuid());
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetInstanceData());
        if (!data || data->id != NPC_JANALAI || data->mapid != 568 || !instance) return;

        uint32 const tick = WorldTimer::getMSTime();
        auto const tanks = ai::janalai::AssignTanks(bot);
        Player* const paladin = tanks.adds && tanks.adds->getClass() == CLASS_PALADIN ? tanks.adds : nullptr;
        uint32 hatchlings = 0, right = 0, left = 0, bombs = 0, marked = 0;
        auto& objects = bot->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
        {
            Creature* actor = it->second;
            if (!actor || !actor->IsInWorld() || !actor->IsAlive() || !actor->IsInMap(bot)) continue;
            switch (actor->GetEntry())
            {
                case NPC_HATCHLING:
                {
                    ++hatchlings;
                    Unit* const victim = actor->GetVictim();
                    sLog.outError("[JANALAI-HATCHLING] tick=%u leader=%u inst=%u guid=%u hp=%u combat=%u x=%.3f y=%.3f z=%.3f victim=%u victimEntry=%u mainTank=%u mainThreat=%.3f paladin=%u paladinThreat=%.3f victimThreat=%.3f slow=%d speed=%.3f victimPhysicalImmune=%u victimForbearance=%u",
                        tick, bot->GetGUIDLow(), bot->GetInstanceId(), actor->GetGUIDLow(), actor->GetHealth(), uint32(actor->IsInCombat()),
                        actor->GetPositionX(), actor->GetPositionY(), actor->GetPositionZ(), victim ? victim->GetGUIDLow() : 0,
                        victim ? victim->GetEntry() : 0, tanks.main ? tanks.main->GetGUIDLow() : 0,
                        tanks.main ? actor->getThreatManager().getThreat(tanks.main) : 0.0f, paladin ? paladin->GetGUIDLow() : 0,
                        paladin ? actor->getThreatManager().getThreat(paladin) : 0.0f,
                        victim ? actor->getThreatManager().getThreat(victim) : 0.0f,
                        actor->GetMaxNegativeAuraModifier(SPELL_AURA_MOD_DECREASE_SPEED), actor->GetSpeed(MOVE_RUN),
                        uint32(victim && victim->IsImmuneToDamage(SPELL_SCHOOL_MASK_NORMAL)), uint32(victim && victim->HasAura(25771)));
                    break;
                }
                case ai::janalai::HatcherRight:
                case ai::janalai::HatcherLeft:
                {
                    if (actor->GetEntry() == ai::janalai::HatcherRight) ++right; else ++left;
                    for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* member = ref->getSource();
                        if (!member || !member->IsInWorld() || !member->IsInMap(bot)) continue;
                        PlayerbotAI* ai = member->GetPlayerbotAI();
                        if (!ai) continue;
                        Spell* cast = member->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                        if (!cast) cast = member->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                        ObjectGuid const current = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get();
                        sLog.outError("[JANALAI-HATCHER] tick=%u guid=%u inst=%u hatcher=%u entry=%u hp=%u keep=%u xyz=%.3f,%.3f,%.3f botxyz=%.3f,%.3f,%.3f centerDistance=%.3f los=%u meleeReach=%u canAttack=%u victim=%u current=%u cast=%u castTarget=%u",
                            tick, member->GetGUIDLow(), member->GetInstanceId(), actor->GetGUIDLow(), actor->GetEntry(),
                            actor->GetHealth(), uint32(instance->GetJanalaiHatcherToKeep() == actor->GetObjectGuid()),
                            actor->GetPositionX(), actor->GetPositionY(), actor->GetPositionZ(),
                            member->GetPositionX(), member->GetPositionY(), member->GetPositionZ(),
                            std::sqrt(member->GetDistance(actor, true, DIST_CALC_NONE)), uint32(member->IsWithinLOSInMap(actor, true)),
                            uint32(member->CanReachWithMeleeAttack(actor)), uint32(member->CanAttack(actor)),
                            member->GetVictim() ? member->GetVictim()->GetGUIDLow() : 0, current.GetCounter(),
                            cast ? cast->m_spellInfo->Id : 0, cast ? cast->m_targets.getUnitTargetGuid().GetCounter() : 0);
                    }
                    break;
                }
                case 23920:
                    ++bombs;
                    if (actor->HasAura(42629)) ++marked;
                    break;
            }
        }
        Spell* cast = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cast) cast = boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        sLog.outError("[JANALAI-SCENE] tick=%u leader=%u map=568 inst=%u encounter=%u boss=%u dbguid=%u alive=%u hp=%u maxhp=%u combat=%u x=%.3f y=%.3f z=%.3f bossCast=%u bombChannel=%u enraged=%u berserk=%u hatchedLeft=%u hatchedRight=%u keepHatcher=%u hatchlings=%u hatchersRight=%u hatchersLeft=%u bombs=%u markedBombs=%u mainTank=%u paladin=%u orientation=%.6f castTarget=%u",
            tick, bot->GetGUIDLow(), bot->GetInstanceId(), instance->GetData(TYPE_JANALAI), boss->GetGUIDLow(), boss->GetDbGuid(),
            uint32(boss->IsAlive()), boss->GetHealth(), boss->GetMaxHealth(), uint32(boss->IsInCombat()),
            boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ(), cast ? cast->m_spellInfo->Id : 0,
            uint32(boss->HasAura(42621)), uint32(boss->HasAura(44779)), uint32(boss->HasAura(47008)),
            uint32(instance->GetJanalaiHatchedEggs(true)), uint32(instance->GetJanalaiHatchedEggs(false)),
            instance->GetJanalaiHatcherToKeep().GetCounter(), hatchlings, right, left, bombs, marked,
            tanks.main ? tanks.main->GetGUIDLow() : 0, paladin ? paladin->GetGUIDLow() : 0,
            boss->GetOrientation(), cast ? cast->m_targets.getUnitTargetGuid().GetCounter() : 0);
    }

    inline void Snapshot(Player* bot)
    {
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        Probe p;
        auto const it = Probes().find(bot->GetGUIDLow());
        if (it != Probes().end()) p = it->second;
        else { p.started = WorldTimer::getMSTime(); p.x = bot->GetPositionX(); p.y = bot->GetPositionY(); p.taken = bot->botDamageTaken; }
        Creature* boss = bot->GetMap()->GetCreature(p.boss);
        JanalaiSnapshot(bot, boss, p.nativeSpawn);
        if (boss && boss->GetEntry() == 23863 && bot->GetGroup()
            && bot->GetGroup()->GetLeaderGuid() == bot->GetObjectGuid())
            sLog.outError("[ZULJIN-SCENE] tick=%u leader=%u inst=%u dbguid=%u alive=%u combat=%u hp=%.2f bear=%u eagle=%u lynx=%u dragonhawk=%u victim=%u",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->GetInstanceId(), boss->GetDbGuid(),
                uint32(boss->IsAlive()), uint32(boss->IsInCombat()), boss->GetHealthPercent(),
                uint32(boss->HasAura(42594)), uint32(boss->HasAura(42606)), uint32(boss->HasAura(42607)),
                uint32(boss->HasAura(42608)), boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0);
        auto hazards = ai->GetAiObjectContext()->GetValue<std::list<ai::HazardPosition>>("hazards")->Get();
        // The audit's "unsafe" is the same judgment the strategy uses:
        // SafeFromStoredHazards() over the stored hazard snapshot.  rawUnsafe is
        // kept only to expose the old centre-radius-only reading.
        bool unsafe = !hazard::SafeFromStoredHazards(bot, bot->GetPositionX(), bot->GetPositionY());
        bool rawUnsafe = false;
        for (auto const& h : hazards)
        {
            float dx = bot->GetPositionX() - h.first.getX();
            float dy = bot->GetPositionY() - h.first.getY();
            if (dx * dx + dy * dy < h.second * h.second) rawUnsafe = true;
        }
        uint64 casts = 0;
        for (auto const& count : bot->botSpellCounts) casts += count.second;
        Unit* target = bot->GetVictim();
        if (bot->GetMapId() == 585 && bot->GetGroup() && bot->GetGroup()->GetLeaderGuid() == bot->GetObjectGuid())
        {
            auto auraIds = [](Creature* actor)
            {
                std::string ids;
                for (auto const& aura : actor->GetSpellAuraHolderMap())
                {
                    if (!ids.empty()) ids += ',';
                    ids += std::to_string(aura.first);
                }
                return ids.empty() ? std::string("-") : ids;
            };
            auto& objects = bot->GetMap()->GetObjectsStore();
            Creature* delrissa = nullptr;
            for (auto object = objects.begin<Creature>(); object != objects.end<Creature>(); ++object)
            {
                Creature* actor = object->second;
                CreatureData const* data = actor ? sObjectMgr.GetCreatureData(actor->GetDbGuid()) : nullptr;
                if (actor && actor->IsInWorld() && actor->GetEntry() == 24560 && data && data->id == 24560 && data->mapid == 585)
                { delrissa = actor; break; }
            }
            uint32 helpers = 0, aliveHelpers = 0;
            if (delrissa)
                for (auto object = objects.begin<Creature>(); object != objects.end<Creature>(); ++object)
                {
                    Creature* actor = object->second;
                    if (!actor || !actor->IsInWorld() || actor->GetSpawnerGuid() != delrissa->GetObjectGuid()
                        || !((actor->GetEntry() >= 24553 && actor->GetEntry() <= 24559) || actor->GetEntry() == 24561)) continue;
                    ++helpers;
                    if (actor->IsAlive()) ++aliveHelpers;
                    sLog.outError("[DELRISSA-ACTOR] tick=%u leader=%u inst=%u entry=%u guid=%u spawner=%u alive=%u hp=%u maxhp=%u combat=%u cc=%u frozen=%u auras=%s",
                        WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->GetInstanceId(), actor->GetEntry(), actor->GetGUIDLow(),
                        actor->GetSpawnerGuid().GetCounter(), uint32(actor->IsAlive()), actor->GetHealth(), actor->GetMaxHealth(),
                        uint32(actor->IsInCombat()), uint32(actor->IsCrowdControlled()), uint32(actor->isFrozen()), auraIds(actor).c_str());
                }
            // TYPE_DELRISSA is 2 in magisters_terrace.h; read the original instance state only.
            sLog.outError("[DELRISSA-SCENE] tick=%u leader=%u map=585 inst=%u encounter=%u bossPresent=%u dbguid=%u guid=%u alive=%u hp=%u maxhp=%u combat=%u fakeDeath=%u helpers=%u aliveHelpers=%u auras=%s",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->GetInstanceId(), bot->GetInstanceData() ? bot->GetInstanceData()->GetData(2) : 0,
                uint32(delrissa != nullptr), delrissa ? delrissa->GetDbGuid() : 0, delrissa ? delrissa->GetGUIDLow() : 0,
                uint32(delrissa && delrissa->IsAlive()), delrissa ? delrissa->GetHealth() : 0, delrissa ? delrissa->GetMaxHealth() : 0,
                uint32(delrissa && delrissa->IsInCombat()), uint32(delrissa && delrissa->HasAura(29266)), helpers, aliveHelpers,
                delrissa ? auraIds(delrissa).c_str() : "-");
            Creature* vexallus = nullptr;
            for (auto object = objects.begin<Creature>(); object != objects.end<Creature>(); ++object)
            {
                Creature* actor = object->second;
                CreatureData const* data = actor ? sObjectMgr.GetCreatureData(actor->GetDbGuid()) : nullptr;
                if (actor && actor->IsInWorld() && actor->GetEntry() == 24744 && data && data->id == 24744 && data->mapid == 585)
                { vexallus = actor; break; }
            }
            uint32 energies = 0, channeling = 0;
            if (vexallus)
                for (auto object = objects.begin<Creature>(); object != objects.end<Creature>(); ++object)
                {
                    Creature* actor = object->second;
                    if (!actor || !actor->IsInWorld() || actor->GetEntry() != 24745
                        || actor->GetSpawnerGuid() != vexallus->GetObjectGuid()) continue;
                    ++energies;
                    Spell* channel = actor->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
                    if (channel) ++channeling;
                    sLog.outError("[VEXALLUS-ENERGY] tick=%u leader=%u inst=%u entry=%u guid=%u spawner=%u alive=%u hp=%u maxhp=%u combat=%u uninteractible=%u channel=%u channelTarget=%u victim=%u auras=%s",
                        WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->GetInstanceId(), actor->GetEntry(), actor->GetGUIDLow(),
                        actor->GetSpawnerGuid().GetCounter(), uint32(actor->IsAlive()), actor->GetHealth(), actor->GetMaxHealth(),
                        uint32(actor->IsInCombat()), uint32(actor->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE)), channel ? channel->m_spellInfo->Id : 0,
                        channel ? channel->m_targets.getUnitTargetGuid().GetCounter() : 0,
                        actor->GetVictim() ? actor->GetVictim()->GetGUIDLow() : 0, auraIds(actor).c_str());
                }
            // TYPE_VEXALLUS is 1 in magisters_terrace.h; observe native summons and encounter state only.
            sLog.outError("[VEXALLUS-SCENE] tick=%u leader=%u map=585 inst=%u encounter=%u bossPresent=%u dbguid=%u guid=%u alive=%u hp=%u maxhp=%u combat=%u overload=%u energies=%u channeling=%u auras=%s",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->GetInstanceId(), bot->GetInstanceData() ? bot->GetInstanceData()->GetData(1) : 0,
                uint32(vexallus != nullptr), vexallus ? vexallus->GetDbGuid() : 0, vexallus ? vexallus->GetGUIDLow() : 0,
                uint32(vexallus && vexallus->IsAlive()), vexallus ? vexallus->GetHealth() : 0, vexallus ? vexallus->GetMaxHealth() : 0,
                uint32(vexallus && vexallus->IsInCombat()), uint32(vexallus && vexallus->HasAura(44352)), energies, channeling,
                vexallus ? auraIds(vexallus).c_str() : "-");

            // Read only the original normal Kael'thas and his native summon chain.
            // A sampled current cast does not prove that 44224 completed.
            Creature* kaelthas = nullptr;
            for (auto object = objects.begin<Creature>(); object != objects.end<Creature>(); ++object)
            {
                Creature* actor = object->second;
                CreatureData const* data = actor ? sObjectMgr.GetCreatureData(actor->GetDbGuid()) : nullptr;
                if (actor && actor->IsInWorld() && actor->GetEntry() == 24664 && data && data->id == 24664 && data->mapid == 585)
                { kaelthas = actor; break; }
            }
            uint32 const kaelTick = WorldTimer::getMSTime();
            uint32 phoenixes = 0, eggs = 0, spheres = 0, flames = 0;
            if (kaelthas)
            {
                std::vector<Creature*> actors;
                for (auto object = objects.begin<Creature>(); object != objects.end<Creature>(); ++object)
                    actors.push_back(object->second);
                kaelthas->CallForAllControlledUnits([&](Unit* controlled)
                {
                    if (controlled->GetEntry() == 24708)
                        actors.push_back(static_cast<Creature*>(controlled));
                }, CONTROLLED_GUARDIANS);
                for (Creature* actor : actors)
                {
                    if (!actor || !actor->IsInWorld() || (actor->GetEntry() != 24666 && actor->GetEntry() != 24674
                        && actor->GetEntry() != 24675 && actor->GetEntry() != 24708)) continue;
                    Creature* parent = actor->GetMap()->GetCreature(actor->GetSpawnerGuid());
                    bool const direct = actor->GetSpawnerGuid() == kaelthas->GetObjectGuid();
                    bool const phoenixEgg = actor->GetEntry() == 24675 && parent && parent->GetEntry() == 24674
                        && parent->GetSpawnerGuid() == kaelthas->GetObjectGuid();
                    if (!direct && !phoenixEgg) continue;
                    if (actor->IsAlive())
                    {
                        if (actor->GetEntry() == 24666) ++flames;
                        else if (actor->GetEntry() == 24674) ++phoenixes;
                        else if (actor->GetEntry() == 24675) ++eggs;
                        else if (actor->GetEntry() == 24708) ++spheres;
                    }
                    SpellAuraHolder const* flame = actor->GetSpellAuraHolder(44191);
                    sLog.outError("[KAELTHAS-ACTOR] tick=%u leader=%u inst=%u entry=%u guid=%u spawner=%u createdBy=%u creator=%u boss=%u alive=%u hp=%u maxhp=%u combat=%u victim=%u x=%.3f y=%.3f z=%.3f flameDummy=%u flameRemainingMs=%d auras=%s",
                        kaelTick, bot->GetGUIDLow(), bot->GetInstanceId(), actor->GetEntry(), actor->GetGUIDLow(),
                        actor->GetSpawnerGuid().GetCounter(), actor->GetUInt32Value(UNIT_CREATED_BY_SPELL), actor->GetGuidValue(UNIT_FIELD_CREATEDBY).GetCounter(),
                        kaelthas->GetGUIDLow(), uint32(actor->IsAlive()), actor->GetHealth(), actor->GetMaxHealth(), uint32(actor->IsInCombat()),
                        actor->GetVictim() ? actor->GetVictim()->GetGUIDLow() : 0, actor->GetPositionX(), actor->GetPositionY(), actor->GetPositionZ(),
                        uint32(flame != nullptr), flame ? flame->GetAuraDuration() : 0, auraIds(actor).c_str());
                }
            }
            Spell* kaelCast = kaelthas ? kaelthas->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
            if (!kaelCast && kaelthas) kaelCast = kaelthas->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            uint32 const kaelSpell = kaelCast ? kaelCast->m_spellInfo->Id : 0;
            // TYPE_KAELTHAS is 3 in magisters_terrace.h. No event or resource writes.
            sLog.outError("[KAELTHAS-SCENE] tick=%u leader=%u map=585 inst=%u encounter=%u bossPresent=%u dbguid=%u guid=%u alive=%u hp=%u maxhp=%u combat=%u immune=%u uninteractible=%u flags=%u bossCast=%u currentCast=%u victim=%u x=%.3f y=%.3f z=%.3f phoenixes=%u eggs=%u spheres=%u flames=%u auras=%s",
                kaelTick, bot->GetGUIDLow(), bot->GetInstanceId(), bot->GetInstanceData() ? bot->GetInstanceData()->GetData(3) : 0,
                uint32(kaelthas != nullptr), kaelthas ? kaelthas->GetDbGuid() : 0, kaelthas ? kaelthas->GetGUIDLow() : 0,
                uint32(kaelthas && kaelthas->IsAlive()), kaelthas ? kaelthas->GetHealth() : 0, kaelthas ? kaelthas->GetMaxHealth() : 0,
                uint32(kaelthas && kaelthas->IsInCombat()), uint32(kaelthas && kaelthas->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER)),
                uint32(kaelthas && kaelthas->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE)), kaelthas ? kaelthas->GetUInt32Value(UNIT_FIELD_FLAGS) : 0,
                kaelSpell, kaelSpell, kaelthas && kaelthas->GetVictim() ? kaelthas->GetVictim()->GetGUIDLow() : 0,
                kaelthas ? kaelthas->GetPositionX() : 0.0f, kaelthas ? kaelthas->GetPositionY() : 0.0f, kaelthas ? kaelthas->GetPositionZ() : 0.0f,
                phoenixes, eggs, spheres, flames, kaelthas ? auraIds(kaelthas).c_str() : "-");
        }
        if (bot->GetMapId() == 585)
        {
            SpellAuraHolder const* feedback = bot->GetSpellAuraHolder(44335);
            sLog.outError("[VEXALLUS-FEEDBACK] tick=%u guid=%u inst=%u alive=%u hp=%u maxhp=%u combat=%u stacks=%u remainingMs=%d caster=%u target=%u targetGuid=%u",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->GetInstanceId(), uint32(bot->IsAlive()), bot->GetHealth(), bot->GetMaxHealth(),
                uint32(bot->IsInCombat()), feedback ? feedback->GetStackAmount() : 0, feedback ? feedback->GetAuraDuration() : 0,
                feedback ? feedback->GetCasterGuid().GetCounter() : 0, target ? target->GetEntry() : 0, target ? target->GetGUIDLow() : 0);
            SpellAuraHolder const* gravityFly = bot->GetSpellAuraHolder(44227);
            SpellAuraHolder const* gravityDot = bot->GetSpellAuraHolder(49887);
            float const groundZ = bot->GetMap()->GetHeight(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
            ObjectGuid const currentGuid = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get();
            Unit* currentTarget = currentGuid ? bot->GetMap()->GetUnit(currentGuid) : nullptr;
            sLog.outError("[KAELTHAS-PLAYER] tick=%u guid=%u inst=%u alive=%u hp=%u maxhp=%u combat=%u x=%.3f y=%.3f z=%.3f groundZ=%.3f groundValid=%u gravityFly=%u gravityFlyMs=%d gravityDot=%u gravityDotMs=%d moving=%u flying=%u canFly=%u moveFlags=%u target=%u targetGuid=%u currentTarget=%u currentTargetGuid=%u heal=%llu rawHeal=%llu dealt=%llu taken=%llu casts=%llu",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), bot->GetInstanceId(), uint32(bot->IsAlive()), bot->GetHealth(), bot->GetMaxHealth(),
                uint32(bot->IsInCombat()), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), groundZ, uint32(groundZ > INVALID_HEIGHT),
                uint32(gravityFly != nullptr), gravityFly ? gravityFly->GetAuraDuration() : 0, uint32(gravityDot != nullptr), gravityDot ? gravityDot->GetAuraDuration() : 0,
                uint32(bot->IsMoving()), uint32(bot->IsFlying()), uint32(bot->m_movementInfo.HasMovementFlag(MOVEFLAG_CAN_FLY)),
                uint32(bot->m_movementInfo.GetMovementFlags()), target ? target->GetEntry() : 0, target ? target->GetGUIDLow() : 0,
                currentTarget ? currentTarget->GetEntry() : 0, currentGuid.GetCounter(), static_cast<unsigned long long>(bot->botHealingDone),
                static_cast<unsigned long long>(bot->botHealingRaw), static_cast<unsigned long long>(bot->botDamageDealt),
                static_cast<unsigned long long>(bot->botDamageTaken), static_cast<unsigned long long>(casts));
        }
        if (bot->GetMapId() == 532)
        {
            sLog.outError("[KARA-STATE] tick=%u ms=%u guid=%u role=%u class=%u hp=%u mana=%u heal=%llu rawHeal=%llu taken=%llu dealt=%llu repentance=%u threat=%.3f target=%u targetGuid=%u moving=%u x=%.3f y=%.3f z=%.3f",
                WorldTimer::getMSTime(), WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), uint32(partypos::RoleOf(bot, boss)), uint32(bot->getClass()), bot->GetHealth(), bot->GetPower(POWER_MANA),
                static_cast<unsigned long long>(bot->botHealingDone), static_cast<unsigned long long>(bot->botHealingRaw),
                static_cast<unsigned long long>(bot->botDamageTaken), static_cast<unsigned long long>(bot->botDamageDealt), uint32(bot->HasAura(29511)),
                boss ? boss->getThreatManager().getThreat(bot) : 0.0f, target ? target->GetEntry() : 0, target ? target->GetGUIDLow() : 0,
                uint32(bot->IsMoving()), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
            auto& objects = bot->GetMap()->GetObjectsStore();
            if (bot->GetGroup() && bot->GetGroup()->GetLeaderGuid() == bot->GetObjectGuid())
                for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
                {
                    Creature* add = it->second;
                    if (add && add->IsInWorld() && add->GetEntry() == 17167)
                        sLog.outError("[KARA-ADD] tick=%u inst=%u observer=%u entry=%u guid=%u alive=%u hp=%u maxhp=%u banished=%u victim=%u x=%.3f y=%.3f z=%.3f",
                            WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), add->GetEntry(), add->GetGUIDLow(),
                            uint32(add->IsAlive()), add->GetHealth(), add->GetMaxHealth(),
                            uint32(ai::PossibleAttackTargetsValue::IsImmuneToDamage(add, bot)),
                            add->GetVictim() ? add->GetVictim()->GetGUIDLow() : 0,
                            add->GetPositionX(), add->GetPositionY(), add->GetPositionZ());
                }
            for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
            {
                Creature* flare = it->second;
                if (!flare || !flare->IsAlive() || !flare->IsInWorld()
                    || (flare->GetEntry() != 17096 && flare->GetEntry() != 19781 && flare->GetEntry() != 19782 && flare->GetEntry() != 19783)) continue;
                sLog.outError("[KARA-FLARE] tick=%u guid=%u entry=%u flare=%u dist=%.3f melee=%u los=%u attackable=%u hp=%u",
                    WorldTimer::getMSTime(), bot->GetGUIDLow(), flare->GetEntry(), flare->GetGUIDLow(),
                    std::sqrt(bot->GetDistance(flare, true, DIST_CALC_NONE)), uint32(bot->CanReachWithMeleeAttack(flare)),
                    uint32(bot->IsWithinLOSInMap(flare, true)), uint32(bot->CanAttack(flare)), flare->GetHealth());
            }
        }
        sLog.outError("[MECHCHECK-OUTPUT] ms=%u guid=%u dealt=%llu casts=%llu target=%u moving=%u",
            WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), static_cast<unsigned long long>(bot->botDamageDealt - p.dealt),
            static_cast<unsigned long long>(casts - p.casts), target ? target->GetEntry() : 0, uint32(bot->IsMoving()));
        Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        Spell* enemyCast = boss ? boss->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
        if (!enemyCast && boss) enemyCast = boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        if (boss)
        {
            ObjectGuid const current = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get();
            sLog.outError("[MECHCHECK-CONTROL] ms=%u guid=%u charmed=%u faction=%u victim=%u current=%u bossVictim=%u canAttackBoss=%u bossFlags=%u myThreat=%.1f",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), uint32(bot->HasCharmer()),
                bot->GetFaction(), target ? target->GetGUIDLow() : 0, current.GetCounter(),
                boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0, uint32(bot->CanAttack(boss)),
                boss->GetUInt32Value(UNIT_FIELD_FLAGS), boss->getThreatManager().getThreat(bot));
            GuidPosition const center = ai->GetAiObjectContext()->GetValue<GuidPosition>("free move center")->Get();
            auto const possible = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible targets")->Get();
            bool listed = false;
            for (ObjectGuid const& candidate : possible) if (candidate == boss->GetObjectGuid()) listed = true;
            sLog.outError("[MECHCHECK-TARGET] ms=%u guid=%u bossListed=%u possible=%u validBoss=%u freeAttack=%u attackRange=%.2f centerDistance=%.2f",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), uint32(listed), uint32(possible.size()),
                uint32(ai::PossibleTargetsValue::IsValid(boss, bot, false)),
                uint32(ai::CanFreeMoveValue::CanFreeAttack(ai, WorldPosition(boss))), ai->GetRange("attack"), center.distance(WorldPosition(boss)));
            if (PlayerbotAI::IsTank(bot))
            {
                float dx = bot->GetPositionX() - boss->GetPositionX(), dy = bot->GetPositionY() - boss->GetPositionY();
                float const length = std::hypot(dx, dy);
                bool const backed = length > 0.01f && partypos::WallAt(bot->GetMap(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), dx / length, dy / length);
                partypos::Slot wall;
                bool const assigned = partypos::TankWallAssigned(bot) && partypos::SlotFor(bot, wall);
                sLog.outError("[MECHCHECK-TANK-WALL] ms=%u guid=%u backed=%u assigned=%u bossDistance=%.2f slotDistance=%.2f",
                    WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), uint32(backed), uint32(assigned), length,
                    assigned ? std::hypot(bot->GetPositionX() - wall.x, bot->GetPositionY() - wall.y) : -1.0f);
            }
            Totem* air = bot->GetTotem(TOTEM_SLOT_AIR);
            sLog.outError("[MECHCHECK-PROTECTION] ms=%u guid=%u airEntry=%u airSpell=%u airAlive=%u airDistance=%.2f grounding=%u polymorph=%u canMove=%u targetGuid=%u",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), air ? air->GetEntry() : 0,
                air ? air->GetUInt32Value(UNIT_CREATED_BY_SPELL) : 0, uint32(air && air->IsAlive()),
                air ? bot->GetDistance(air) : -1.0f, uint32(bot->HasAura(8178)), uint32(bot->IsPolymorphed()),
                uint32(ai->CanMove()), enemyCast ? enemyCast->m_targets.getUnitTargetGuid().GetCounter() : 0);
            sLog.outError("[MECHCHECK-GROUNDING] ms=%u guid=%u learned=%u ready=%u gcd=%u skillIssued=%u casting=%u mana=%u moving=%u spline=%u",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), uint32(bot->HasSpell(8177)),
                uint32(bot->IsSpellReady(8177)), uint32(bot->HasGCD(nullptr)), uint32(ai->SkillIssuedThisTick()),
                cast ? cast->m_spellInfo->Id : 0, bot->GetPower(POWER_MANA), uint32(bot->IsMoving()), bot->movespline->GetId());
            sLog.outError("[BOSS-SCENE-STATE] ms=%u observer=%u entry=%u alive=%u hp=%.2f combat=%u bossCast=%u x=%.3f y=%.3f z=%.3f victim=%u",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), boss->GetEntry(), uint32(boss->IsAlive()),
                boss->GetHealthPercent(), uint32(boss->IsInCombat()), enemyCast ? enemyCast->m_spellInfo->Id : 0,
                boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ(), boss->GetVictim() ? boss->GetVictim()->GetGUIDLow() : 0);
            float const dx = bot->GetPositionX() - boss->GetPositionX(), dy = bot->GetPositionY() - boss->GetPositionY(), dz = bot->GetPositionZ() - boss->GetPositionZ();
            sLog.outError("[MECHCHECK-CAST] ms=%u guid=%u distance=%.2f los=%u members=%u bossCast=%u",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), std::sqrt(dx * dx + dy * dy + dz * dz),
                uint32(boss->IsWithinLOSInMap(bot)), bot->GetGroup() ? bot->GetGroup()->GetMembersCount() : 1,
                enemyCast ? enemyCast->m_spellInfo->Id : 0);
        }
        sLog.outError("[MECHCHECK] ms=%u guid=%u map=%u inst=%u alive=%u hp=%.1f xy=%.2f,%.2f z=%.2f moved=%.2f damage=%llu combat=%u cast=%u motion=%u hazards=%u unsafe=%u rawUnsafe=%u boss=%u bossCast=%u mounted=%u",
            WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), uint32(bot->IsAlive()), bot->GetHealthPercent(),
            bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), std::hypot(bot->GetPositionX() - p.x, bot->GetPositionY() - p.y),
            static_cast<unsigned long long>(bot->botDamageTaken - p.taken), uint32(bot->IsInCombat()), cast ? cast->m_spellInfo->Id : 0,
            uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()), uint32(hazards.size()), uint32(unsafe), uint32(rawUnsafe),
            boss ? boss->GetEntry() : 0, enemyCast ? enemyCast->m_spellInfo->Id : 0, uint32(bot->IsMounted()));
        {
            std::ostringstream detail;
            for (auto const& h : hazards)
            {
                float const reach = hazard::Reach(h.info);
                bool const blocks = hazard::HazardBlocks(bot, h.info, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                bool const dodges = hazard::Dodges(bot, h.info);
                detail << '[' << unsigned(h.info.kind) << ':' << h.info.spell << ':' << h.info.x << ',' << h.info.y
                       << ":c=" << h.second << ":r=" << reach << ":b=" << (blocks ? 1 : 0) << ":d=" << (dodges ? 1 : 0)
                       << ":w=" << unsigned(h.info.warning.clock) << ']';
            }
            sLog.outError("[MECHCHECK-HAZARD] ms=%u guid=%u unsafe=%u raw=%u n=%u %s",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), uint32(unsafe), uint32(rawUnsafe),
                unsigned(hazards.size()), detail.str().c_str());
        }
        if (bot->GetMapId() == 568)
        {
            partypos::Slot slot;
            char const* reason = nullptr;
            if (partypos::SlotFor(bot, slot, &reason))
                sLog.outError("[MECHCHECK-SLOT] ms=%u guid=%u reason=%s xyz=%.3f,%.3f,%.3f distance=%.3f",
                    WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), reason ? reason : "unknown",
                    slot.x, slot.y, slot.z, std::sqrt(bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE)));
        }
        for (auto const& rule : aurahazard::Rules(bot->GetMapId()))
            if (SpellAuraHolder const* holder = bot->GetSpellAuraHolder(rule.aura))
            {
                if (holder->GetCasterGuid().GetEntry() != rule.boss) continue;
                float nearest = 9999.0f;
                uint32 nearby = 0;
                if (Group* group = bot->GetGroup())
                    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    {
                        Player* member = ref->getSource();
                        if (!member || member == bot || !member->IsAlive() || !member->IsInMap(bot)) continue;
                        float const distance = std::sqrt(bot->GetDistance(member, true, DIST_CALC_NONE));
                        nearest = std::min(nearest, distance);
                        if (distance <= rule.radius + member->GetCombatReach()) ++nearby;
                    }
                sLog.outError("[MECHCHECK-AURA] ms=%u guid=%u aura=%u remainingMs=%d radius=%.2f nearestAlly=%.2f exposedAllies=%u",
                    WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), rule.aura,
                    holder->GetAuraDuration(), rule.radius, nearest, nearby);
            }

        if (boss && boss->GetEntry()==18732 && bot->GetGroup() && bot->GetGroup()->IsLeader(bot->GetObjectGuid()))
        {
            auto& store=bot->GetMap()->GetObjectsStore();
            for (auto i=store.begin<Creature>();i!=store.end<Creature>();++i)
            {
                Creature* traveler=i->second;
                if (!traveler || !traveler->IsAlive() || traveler->GetEntry()!=19226) continue;
                auto const end=traveler->movespline->FinalDestination();
                sLog.outError("[MECHCHECK-TRAVELER] observer=%u ms=%u map=%u inst=%u guid=%u xyz=%.2f,%.2f,%.2f bossxyz=%.2f,%.2f,%.2f distance=%.2f endpoint=%.2f,%.2f,%.2f motion=%u moving=%u victim=%u",
                    bot->GetGUIDLow(),WorldTimer::getMSTime()-p.started,bot->GetMapId(),bot->GetInstanceId(),traveler->GetGUIDLow(),
                    traveler->GetPositionX(),traveler->GetPositionY(),traveler->GetPositionZ(),boss->GetPositionX(),boss->GetPositionY(),boss->GetPositionZ(),
                    std::sqrt(traveler->GetDistance(boss,true,DIST_CALC_NONE)),end.x,end.y,end.z,
                    uint32(traveler->GetMotionMaster()->GetCurrentMovementGeneratorType()),uint32(traveler->IsMoving()),traveler->GetVictim()?traveler->GetVictim()->GetGUIDLow():0);
            }
        }
        for (uint32 entry : {17662u, 20481u})
        {
            std::list<Unit*> units;
            MaNGOS::AllCreaturesOfEntryInRangeCheck check(bot, entry, 100.0f);
            MaNGOS::UnitListSearcher<MaNGOS::AllCreaturesOfEntryInRangeCheck> searcher(units, check);
            Cell::VisitAllObjects(bot, searcher, 100.0f);
            for (Unit* unit : units)
                if (unit && unit->IsAlive())
                    sLog.outError("[MECHCHECK-OBJECT] entry=%u guid=%u dist=%.2f victim=%u poisonN=%u poisonH=%u trail=%u",
                        entry, unit->GetGUIDLow(), std::hypot(unit->GetPositionX() - bot->GetPositionX(), unit->GetPositionY() - bot->GetPositionY()),
                        unit->GetVictim() ? unit->GetVictim()->GetGUIDLow() : 0, uint32(unit->HasAura(30914)), uint32(unit->HasAura(38462)), uint32(unit->HasAura(35281)));
        }
    }

    inline void Cleanup(Player* bot)
    {
        bot->GetPlayerbotAI()->SetScenarioPreparationHold(false);
        auto it = Probes().find(bot->GetGUIDLow());
        if (it != Probes().end())
        {
            Creature* boss = bot->GetMap()->GetCreature(it->second.boss);
            for (uint32 entry : {17662u, 20481u})
            {
                std::list<Unit*> units;
                MaNGOS::AllCreaturesOfEntryInRangeCheck check(bot, entry, 100.0f);
                MaNGOS::UnitListSearcher<MaNGOS::AllCreaturesOfEntryInRangeCheck> searcher(units, check);
                Cell::VisitAllObjects(bot, searcher, 100.0f);
                for (Unit* unit : units)
                    if (unit && unit->IsCreature() && static_cast<Creature*>(unit)->GetSpawnerGuid() == it->second.boss)
                        static_cast<Creature*>(unit)->ForcedDespawn();
            }
            if (boss)
            {
                if (!it->second.nativeSpawn) boss->ForcedDespawn();
                else if (boss->IsAlive() && boss->IsInCombat()) boss->AI()->EnterEvadeMode();
            }
            Probes().erase(it);
        }
        bot->CombatStop(true);
        bot->RemoveAurasDueToSpell(33666); // cleanup only: do not leak this probe's slow into the next case
        bot->RemoveAurasDueToSpell(38795);
        bot->InterruptNonMeleeSpells(false);
        bot->GetMotionMaster()->Clear(false, true);
        bot->GetMotionMaster()->MoveIdle();
    }

    inline bool NativeEncounterHelper(Creature* creature, uint32 boss)
    {
        if (!creature) return false;
        // Nazan starts only after the two original sentries die. Preserve them
        // while clearing unrelated trash, then pull through native combat.
        if (creature->GetMapId() == 543 && boss == 17307)
        {
            uint32 const guid = creature->GetDbGuid();
            return creature->GetEntry() == 17517 && (guid == 5430099 || guid == 5430100);
        }
        if (creature->GetMapId() == 568 && boss == 24549)
        {
            uint32 const guid = creature->GetDbGuid(), entry = creature->GetEntry();
            // Keep the complete native road, lookout, aggro triggers and both
            // summon spell targets (Akil'zon is the eagle source).
            for (uint32 road : {5680398u,5680400u,5680399u,5680401u,5680404u,5680403u,5680402u,5680405u})
                if (guid == road) return true;
            return entry == 24175 || entry == 24223 || entry == 24325 || entry == 23574;
        }
        if (creature->GetMapId() == 568 && boss == 23863)
        {
            CreatureData const* data = sObjectMgr.GetCreatureData(creature->GetDbGuid());
            if (!data || data->id != creature->GetEntry() || data->mapid != 568) return false;
            if (data->id >= 23877 && data->id <= 23880) return true;
            // Only the opening pack is linked to Zul'jin. The approach has the same entry.
            if (data->id != 23889) return false;
            auto const* link = sCreatureLinkingMgr.GetLinkedTriggerInformation(creature);
            auto const* master = link && link->masterDBGuid ? sObjectMgr.GetCreatureData(link->masterDBGuid) : nullptr;
            return master && master->mapid == 568 && master->id == boss && (link->linkingFlag & FLAG_AGGRO_ON_AGGRO);
        }
        if (creature->GetMapId() == 568 && boss == 24239)
        {
            Creature* owner = creature->GetMap()->GetCreature(creature->GetSpawnerGuid());
            CreatureData const* data = owner ? sObjectMgr.GetCreatureData(owner->GetDbGuid()) : nullptr;
            return creature->GetEntry() >= 24240 && creature->GetEntry() <= 24247
                && owner && owner->GetEntry() == boss && data && data->id == boss && data->mapid == 568;
        }
        if (creature->GetMapId() == 585 && boss == 24560)
        {
            auto isCompanion = [](Creature* actor)
            {
                return actor && ((actor->GetEntry() >= 24553 && actor->GetEntry() <= 24559) || actor->GetEntry() == 24561);
            };
            // Keep only Delrissa's original companions and their pets, totems and explosives.
            Creature* companion = isCompanion(creature) ? creature : creature->GetMap()->GetCreature(creature->GetSpawnerGuid());
            if (!isCompanion(companion)) return false;
            Creature* delrissa = creature->GetMap()->GetCreature(companion->GetSpawnerGuid());
            CreatureData const* data = delrissa ? sObjectMgr.GetCreatureData(delrissa->GetDbGuid()) : nullptr;
            return delrissa && delrissa->GetEntry() == boss && data && data->id == boss && data->mapid == 585;
        }
        if (creature->GetMapId() != 532) return false;
        CreatureData const* data = sObjectMgr.GetCreatureData(creature->GetDbGuid());
        uint32 const entry = data ? data->id : creature->GetEntry();
        // Aran's original blizzard target and eight teleport/berserk actors.
        return (boss == 16524 && (entry == 17161 || (entry >= 17168 && entry <= 17175)))
            || (boss == 15690 && entry == 17645)
            || (boss == 15688 && entry == 17229)
            || (boss == 17225 && entry == 17260);
    }

    inline std::string Stage(std::vector<Player*> const& members, uint32 map, Difficulty difficulty, float x, float y, float z, uint32 onlyBoss = 0, uint32 savedInstance = 0)
    {
        MapEntry const* mapEntry = sMapStore.LookupEntry(map);
        bool const karazhan = map == 532 && (onlyBoss == 16457 || onlyBoss == 15691 || onlyBoss == 16524 || onlyBoss == 15690 || onlyBoss == 15688 || onlyBoss == 17225);
        // The Zul'Aman gauntlets depend on their original spawns and instance callbacks.
        bool const zulAman = map == 568 && !onlyBoss;
        bool const gauntlet = map == 568 && onlyBoss == 24549;
        bool const raid = (karazhan || zulAman || gauntlet) && members.size() == 10 && difficulty == DUNGEON_DIFFICULTY_NORMAL;
        if (!mapEntry || (!raid && (members.size() != 5 || !mapEntry->IsNonRaidDungeon()))
            || (savedInstance && !zulAman)
            || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            return "mechanic stage requires five dungeon members or ten members for a supported raid";
        std::set<uint32> unique;
        for (Player* member : members)
        {
            if (!member || !member->IsInWorld() || !member->IsAlive() || member->IsInCombat() || member->IsBeingTeleported()
                || !member->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(member) || member->GetPlayerbotAI()->HasRealPlayerMaster()
                || !unique.insert(member->GetGUIDLow()).second) return "mechanic stage rejected non-public/idle/live/unique roster";
            if (member->GetGroup())
                for (GroupReference* r = member->GetGroup()->GetFirstMember(); r; r = r->next())
                    if (r->getSource() && !r->getSource()->GetPlayerbotAI()) return "mechanic stage refuses a group containing a human";
        }
        time_t savedReset = 0;
        uint32 savedEncounters = 0;
        if (savedInstance)
        {
            // Load an existing native save; never fabricate encounter progress.
            auto saved = CharacterDatabase.PQuery("SELECT map,difficulty,resettime,encountersMask FROM instance WHERE id=%u", savedInstance);
            if (!saved || saved->Fetch()[0].GetUInt32() != map || saved->Fetch()[1].GetUInt32() != uint32(difficulty))
                return "raid stage requires an existing save for this map and difficulty";
            Map* live = sMapMgr.FindMap(map, savedInstance);
            if (live && live->HavePlayers()) return "raid stage refuses an occupied saved instance";
            for (Player* member : members)
                if (auto bind = member->GetBoundInstance(map, difficulty))
                    if (bind->perm && bind->state->GetInstanceId() != savedInstance)
                        return "raid stage refuses a conflicting permanent player save";
            Field* fields = saved->Fetch();
            savedReset = time_t(fields[2].GetUInt64());
            savedEncounters = fields[3].GetUInt32();
        }
        Player* leader = members.front();
        Group* group=leader->GetGroup();
        bool reuse=(onlyBoss || zulAman) && group && group->GetMembersCount()==members.size() && group->IsRaidGroup()==raid && group->GetLeaderGuid()==leader->GetObjectGuid()
            && group->GetDifficulty()==difficulty;
        for (Player* member : members) if (member->GetGroup()!=group) reuse=false;
        if (!reuse)
        {
            for (Player* member : members) { Cleanup(member); member->RemoveFromGroup(); }
            group = new Group();
            bool ok = group->AddLeaderInvite(leader);
            if (ok) { group->RemoveInvite(leader); ok = group->Create(leader->GetObjectGuid(), leader->GetName()); }
            if (!ok) { delete group; return "mechanic group creation failed"; }
            sObjectMgr.AddGroup(group);
            if (raid) group->ConvertToRaid();
            for (size_t i = 1; i < members.size(); ++i)
                if (!group->AddMember(members[i]->GetObjectGuid(), members[i]->GetName())) return "mechanic group AddMember failed; no teleport";
            group->SetDifficulty(difficulty);
        }
        if (onlyBoss == 15690 || onlyBoss == 17225 || zulAman || gauntlet)
            for (size_t i = 0; i < members.size(); ++i)
                group->ChangeMembersGroup(members[i], uint8(i / 5), true);
        if (zulAman)
        {
            if (savedInstance)
            {
                auto savedState = static_cast<DungeonPersistentState*>(sMapPersistentStateMgr.AddPersistentState(
                    mapEntry, savedInstance, difficulty, savedReset, false, true, savedEncounters));
                if (!group->BindToInstance(savedState, false)) return "raid stage saved instance binding failed";
            }
            Map* instance = sMapMgr.CreateMap(map, leader);
            // Re-summon this same idle roster inside its own current instance.
            // Leaving/disbanding an unstarted raid first resets its native save.
            bool ownInstance = reuse && instance && leader->GetMap() == instance;
            if (ownInstance)
            {
                for (Player* member : members)
                    if (!member->IsInMap(leader)) ownInstance = false;
                for (auto const& ref : instance->GetPlayers())
                    if (ref.getSource() && !unique.count(ref.getSource()->GetGUIDLow())) ownInstance = false;
            }
            if (!instance || !instance->IsDungeon() || (instance->HavePlayers() && !ownInstance) || instance->GetDifficulty() != difficulty
                || (savedInstance && instance->GetInstanceId() != savedInstance))
                return "raid stage refuses missing/shared/mismatched instance";
            if (!group->BindToInstance(static_cast<DungeonMap*>(instance)->GetPersistanceState(), false))
                return "raid stage instance binding failed";
            sLog.outError("[BOSS-STAGE-INSTANCE] leader=%u map=%u inst=%u saved=%u nativeProgress=1",
                leader->GetGUIDLow(), map, instance->GetInstanceId(), savedInstance);
        }
        if (onlyBoss)
        {
            static std::map<uint32,std::pair<uint32,uint32>> prepared;
            Map* instance=nullptr;
            auto prior=prepared.find(leader->GetGUIDLow());
            if (prior!=prepared.end() && prior->second.first==map)
                instance=sMapMgr.FindMap(map,prior->second.second);
            if (!instance) instance=sMapMgr.CreateMap(map,leader);
            if (!instance || instance->HavePlayers() || !instance->IsDungeon() || instance->GetDifficulty()!=difficulty)
                return "pre-entry clean refuses missing/shared instance";
            prepared[leader->GetGUIDLow()]={map,instance->GetInstanceId()};
            if (!group->BindToInstance(static_cast<DungeonMap*>(instance)->GetPersistanceState(),false))
                return "pre-entry clean instance binding failed";
            auto spawns = gauntlet
                ? WorldDatabase.PQuery("SELECT guid,id,position_x,position_y FROM creature WHERE map=568 AND position_x BETWEEN 100 AND 480 AND position_y BETWEEN 1270 AND 1580")
                : WorldDatabase.PQuery("SELECT guid,id,position_x,position_y FROM creature WHERE map=%u",map);
            if (!spawns) return "pre-entry clean has no native spawn inventory";
            // The in-memory CreatureData may already contain the selected random entry.
            std::set<uint32> randomSpawns;
            do
            {
                Field* f=spawns->Fetch();
                if (!f[1].GetUInt32()) randomSpawns.insert(f[0].GetUInt32());
                instance->ForceLoadGrid(f[2].GetFloat(),f[3].GetFloat());
            } while (spawns->NextRow());
            std::vector<Creature*> creatures;
            Creature* preserved=nullptr;
            uint32 kept=0,removed=0,helpers=0;
            auto inventory = [&]()
            {
                std::vector<Creature*> found;
                if (gauntlet)
                {
                    struct RoadCheck
                    {
                        Player* focus;
                        WorldObject const& GetFocusObject() const { return *focus; }
                        bool operator()(Unit* unit) const
                        { return unit && unit->IsCreature() && unit->IsWithinDist3d(285.0f,1410.0f,45.0f,180.0f); }
                    } check{leader};
                    std::list<Unit*> units;
                    MaNGOS::UnitListSearcher<RoadCheck> searcher(units, check);
                    Cell::VisitAllObjects(285.0f,1410.0f,instance,searcher,180.0f);
                    for (Unit* unit : units) found.push_back(static_cast<Creature*>(unit));
                }
                else
                {
                    auto& store=instance->GetObjectsStore();
                    for (auto it=store.begin<Creature>();it!=store.end<Creature>();++it)
                        if (it->second) found.push_back(it->second);
                }
                return found;
            };
            creatures = inventory();
            for (Creature* creature : creatures)
            {
                CreatureData const* data=sObjectMgr.GetCreatureData(creature->GetDbGuid());
                if (creature->IsAlive() && randomSpawns.count(creature->GetDbGuid()))
                    sLog.outError("[BOSS-PREENTRY-RANDOM] leader=%u map=%u inst=%u dbguid=%u entry=%u",
                        leader->GetGUIDLow(), map, instance->GetInstanceId(), creature->GetDbGuid(), creature->GetEntry());
                if (creature->GetEntry()==onlyBoss && creature->IsAlive() && data && data->mapid==map)
                { preserved=creature; ++kept; }
                else if (creature->IsAlive() && NativeEncounterHelper(creature, onlyBoss)) ++helpers;
            }
            if (gauntlet)
                for (uint32 guid : {5680395u,5680398u,5680400u,5680399u,5680401u,5680404u,5680403u,5680402u,5680405u,5680325u,5680042u,5680364u})
                {
                    Creature* actor = instance->GetCreature(guid);
                    if (!actor || !actor->IsAlive()) return "pre-entry eagle road pending original actor; no teleport";
                }
            if (!kept) return "pre-entry clean pending original spawn update; no teleport";
            if (kept!=1) return "pre-entry clean requires exactly one original living boss";
            if (onlyBoss == 15690 && helpers != 2)
                return "pre-entry clean pending original spawn update; no teleport";
            for (Creature* creature : creatures)
                if (creature!=preserved && creature->IsAlive() && !NativeEncounterHelper(creature, onlyBoss))
                { creature->ForcedDespawn(); ++removed; }
            uint32 residual=0;
            for (Creature* creature : inventory())
                if (creature!=preserved && creature->IsAlive() && !NativeEncounterHelper(creature, onlyBoss)) ++residual;
            if (residual || !preserved->IsAlive()) return "pre-entry clean refuses residual creatures or missing living boss; no teleport";
            if (removed) return "pre-entry clean pending original spawn update; no teleport";
            if (!group->BindToInstance(static_cast<DungeonMap*>(instance)->GetPersistanceState(),false))
                return "pre-entry clean instance binding failed";
            prepared.erase(leader->GetGUIDLow());
            sLog.outError("[BOSS-PREENTRY-CLEAN] leader=%u map=%u inst=%u players=0 boss=%u kept=%u removed=%u helpers=%u beforeTeleport=1",
                leader->GetGUIDLow(),map,instance->GetInstanceId(),onlyBoss,kept,removed,helpers);
        }
        for (Player* member : members)
        {
            member->SetDifficulty(difficulty);
            member->GetPlayerbotAI()->Unmount();
            member->SetHealth(member->GetMaxHealth());
            member->SetPower(POWER_MANA, member->GetMaxPower(POWER_MANA));
            if (onlyBoss || zulAman)
            {
                member->GetPlayerbotAI()->SetScenarioPreparationHold(true);
                sLog.outError("[BOSS-STAGE-HOLD] guid=%u map=%u boss=%u untilPull=1", member->GetGUIDLow(), map, onlyBoss);
            }
            if (!member->TeleportTo(map, x, y, z, 0)) return "mechanic stage teleport refused by core; no entry bypass";
        }
        sLog.outError("[MECHCHECK-PARTY] map=%u difficulty=%u members=%u raid=%u xyz=%.2f,%.2f,%.2f", map, uint32(difficulty), uint32(members.size()), uint32(raid), x, y, z);
        return "mechanic party stage pending real teleport acknowledgments";
    }

    // Resolve the live native object, preserving DB spawn groups / instance GUIDs.
    // Dynamic event children are found by their actual normal/heroic identity.
    inline Creature* NativeCreature(Player* observer, uint32 entry)
    {
        if (auto* instance=dynamic_cast<ScriptedInstance*>(observer->GetInstanceData()))
            if (Creature* stored=instance->GetSingleCreatureFromStorage(entry,true);
                stored && stored->IsInWorld() && stored->IsAlive()) return stored;
        uint32 heroic = 0;
        if (auto t = WorldDatabase.PQuery("SELECT HeroicEntry FROM creature_template WHERE Entry=%u", entry))
            heroic = t->Fetch()[0].GetUInt32();
        std::list<Unit*> units;
        MaNGOS::AnyUnitInObjectRangeCheck check(observer, 180.0f);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
        Cell::VisitAllObjects(observer, searcher, 180.0f);
        Creature* nearest = nullptr;
        for (Unit* unit : units)
            if (unit && unit->IsCreature() && unit->IsAlive()
                && (unit->GetEntry() == entry || (heroic && unit->GetEntry() == heroic)))
                if (!nearest || observer->GetDistance(unit) < observer->GetDistance(nearest))
                    nearest = static_cast<Creature*>(unit);
        return nearest;
    }

    inline std::vector<Player*> NativeRoster(Player* observer)
    {
        std::vector<Player*> members;
        bool const raid = observer->GetMapId() == 532 || observer->GetMapId() == 568;
        uint32 const expected = raid ? 10 : 5;
        if (!observer->GetMap()->IsDungeon() || (observer->GetMap()->IsRaid() && !raid)
            || !observer->GetGroup() || observer->GetGroup()->GetMembersCount() != expected
            || observer->GetGroup()->IsRaidGroup() != raid) return members;
        uint32 mapPlayers = 0;
        for (auto const& ref : observer->GetMap()->GetPlayers())
            if (ref.getSource())
            {
                if (!ref.getSource()->GetPlayerbotAI()) return {};
                ++mapPlayers;
            }
        if (mapPlayers != expected) return {};
        for (GroupReference* ref = observer->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(observer)
                || member->IsBeingTeleported() || !member->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(member)
                || member->GetPlayerbotAI()->HasRealPlayerMaster()) return {};
            members.push_back(member);
        }
        return members;
    }

    // Local single-boss setup uses the original instance command. The native
    // spawn group and boss AI retain ownership of the boss and its four adds.
    inline std::string MalacrassScene(Player* bot, bool setup)
    {
        if (!sPlayerbotAIConfig.simMode || !bot->IsInWorld() || bot->GetMapId() != 568
            || !bot->GetInstanceId() || !bot->GetMap()->IsRaid()
            || bot->GetMap()->GetDifficulty() != DUNGEON_DIFFICULTY_NORMAL
            || !bot->GetGroup() || !bot->GetGroup()->IsRaidGroup() || bot->GetGroup()->GetLeaderGuid() != bot->GetObjectGuid())
            return "malacrass scene requires a local normal map568 raid leader";
        // This census never indexes raid slots. Validate everyone present, including
        // spectators outside the group, without requiring the pull roster here.
        uint32 members = 0;
        bool leaderPresent = false;
        for (auto const& ref : bot->GetMap()->GetPlayers())
        {
            Player* member = ref.getSource();
            if (!member) continue;
            auto* session = member->GetSession();
            if (!session) return "malacrass scene requires connected participants";
            auto* ai = member->GetPlayerbotAI();
            if (!ai || ai->IsRealPlayer())
            {
                if (member != bot && session->GetSecurity() >= SEC_GAMEMASTER
                    && member->IsGameMaster() && !member->IsInCombat()) continue;
                return "malacrass scene refuses players without active GM observation";
            }
            if (!member->IsInMap(bot) || member->IsBeingTeleported()
                || member->GetGroup() != bot->GetGroup() || !playerbot::UsesFixedBotGear(member)
                || ai->HasRealPlayerMaster() || member->IsInCombat() || !ai->IsScenarioPreparationHeld()
                || Probes().count(member->GetGUIDLow()))
                return "malacrass scene requires an idle preparation-held roster without active probes";
            if (member == bot) leaderPresent = true;
            ++members;
        }
        if (!leaderPresent) return "malacrass scene requires its public bot leader in this instance";
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetInstanceData());
        if (!instance) return "malacrass scene requires the original Zul'Aman instance script";
        uint32 const encounterTypes[] = {TYPE_AKILZON, TYPE_NALORAKK, TYPE_JANALAI, TYPE_HALAZZI, TYPE_MALACRASS};
        uint32 before[5];
        for (uint32 i = 0; i < 5; ++i) before[i] = instance->GetData(encounterTypes[i]);
        if (before[4] == IN_PROGRESS || before[4] == DONE)
            return "malacrass scene refuses an active or completed boss";
        // OnCreatureCreate stores the boss and all eight possible companion entries.
        auto living = [&](uint32 entry) -> Creature*
        {
            Creature* c = instance->GetSingleCreatureFromStorage(entry, true);
            return c && c->IsInWorld() && c->IsAlive() ? c : nullptr;
        };
        for (uint32 entry = NPC_MALACRASS; entry <= NPC_KORAGG; ++entry)
            if (Creature* c = living(entry))
                if (c->IsInCombat())
                    return "malacrass scene refuses a boss or helper already in combat";
        if (setup)
        {
            static std::set<uint32> requested;
            if (!requested.insert(bot->GetInstanceId()).second)
                return "malacrass setup was already requested for this instance; use malacrasspeek";
            ChatHandler handler(bot->GetSession());
            char command[] = "spawnmalacrass";
            instance->ExecuteChatCommand(&handler, command);
        }
        for (uint32 i = 0; i < 5; ++i)
            if (before[i] != instance->GetData(encounterTypes[i]))
                return "malacrass scene refused unexpected encounter state change";

        Creature* boss = living(NPC_MALACRASS);
        if (boss && !boss->IsInMap(bot)) boss = nullptr;
        auto logCreature = [&](Creature* creature, char const* kind)
        {
            CreatureData const* data = sObjectMgr.GetCreatureData(creature->GetDbGuid());
            bool const nativeDb = data && data->id == NPC_MALACRASS && data->mapid == 568;
            bool const nativeHelper = boss && creature->GetSpawnerGuid() == boss->GetObjectGuid()
                && std::find(instance->GetMalacrassAddsEntryList().begin(), instance->GetMalacrassAddsEntryList().end(), creature->GetEntry())
                    != instance->GetMalacrassAddsEntryList().end();
            sLog.outError("[MALACRASS-CENSUS] kind=%s inst=%u guid=%u entry=%u dbguid=%u hp=%u maxhp=%u combat=%u nativeDb=%u summonByBoss=%u",
                kind, bot->GetInstanceId(), creature->GetGUIDLow(), creature->GetEntry(), creature->GetDbGuid(),
                creature->GetHealth(), creature->GetMaxHealth(), uint32(creature->IsInCombat()), uint32(nativeDb), uint32(nativeHelper));
        };
        if (boss) logCreature(boss, "boss");
        uint32 helpers = 0;
        for (uint32 entry = NPC_ALYSON; entry <= NPC_KORAGG; ++entry)
            if (Creature* helper = living(entry))
                if (helper->IsInMap(bot))
                {
                    logCreature(helper, "helper");
                    ++helpers;
                }
        sLog.outError("[MALACRASS-SCENE] mode=%s leader=%u map=568 inst=%u members=%u bosses=%u helpers=%u nativeScript=1 setupRequested=%u encounterStatesUnchanged=1 preparationHeld=1 probeCreated=0",
            setup ? "setup" : "peek", bot->GetGUIDLow(), bot->GetInstanceId(), members,
            uint32(boss != nullptr), helpers, uint32(setup));
        return setup ? "malacrass native instance setup requested; await original boss and four helpers" : "malacrass native instance census complete";
    }

    inline bool NativeEngage(Player* leader, Creature* target, std::vector<Player*> const& members)
    {
        if (!target || target->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER | UNIT_FLAG_UNTARGETABLE | UNIT_FLAG_UNINTERACTIBLE))
            return false; // The original event/intro owns activation; never remove flags here.
        target->SetInCombatWith(leader); leader->SetInCombatWith(target); target->AddThreat(leader, 1.0f);
        target->AI()->AttackStart(leader);
        for (Player* member : members)
        {
            target->SetInCombatWith(member); member->SetInCombatWith(target);
            if (member != leader) target->AddThreat(member, 0.01f);
            member->GetPlayerbotAI()->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
            member->SetSelectionGuid(target->GetObjectGuid());
            member->Attack(target, member->GetPlayerbotAI()->IsMelee(member));
        }
        sLog.outError("[BOSS-SCENE-ENGAGE] leader=%u entry=%u dbguid=%u map=%u inst=%u members=%u nativeAI=1 forcedCast=0 forcedCooldown=0",
            leader->GetGUIDLow(), target->GetEntry(), target->GetDbGuid(), leader->GetMapId(), leader->GetInstanceId(), uint32(members.size()));
        return true;
    }

    inline std::string NativeScene(Player* bot, std::vector<std::string> const& args)
    {
        auto members = NativeRoster(bot);
        if (members.empty()) return "native scene requires the complete living public dungeon or supported raid roster";
        std::string const& mode = args[2];
        if (args.size() < 4) return "native scene requires a positive creature or gameobject entry";
        uint32 const entry = uint32(atoi(args[3].c_str()));
        if (!entry) return "native scene entry must be positive";
        if (mode == "nativetrigger")
        {
            AreaTriggerEntry const* trigger = sAreaTriggerStore.LookupEntry(entry);
            if (!trigger || !IsPointInAreaTriggerZone(trigger, bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), 5.0f))
                return "native scene actor is not inside the original area trigger";
            WorldPacket packet(CMSG_AREATRIGGER, 4); packet << entry;
            bot->GetSession()->HandleAreaTriggerOpcode(packet);
            sLog.outError("[BOSS-SCENE-TRIGGER] leader=%u trigger=%u map=%u inst=%u coreDistanceChecked=1", bot->GetGUIDLow(), entry, bot->GetMapId(), bot->GetInstanceId());
            return "native scene original area trigger request processed";
        }
        if (mode == "nativeprepare")
        {
            if (bot->IsInCombat() || bot->GetGroup()->GetLeaderGuid()!=bot->GetObjectGuid())
                return "native preparation requires the idle native raid leader";
            Creature* boss=NativeCreature(bot,entry);
            if (!boss) return "native preparation requires the original boss";
            bot->SetSelectionGuid(boss->GetObjectGuid());
            ai::encountergroup::OnReadyCheck(bot,true);
            for (Player* member:members) member->GetPlayerbotAI()->SetScenarioPreparationHold(false);
            return "native preparation requested through ordinary ready-check planner";
        }
        if (mode == "nativeuse")
        {
            // Use the real object at normal interaction distance. No SetData DONE,
            // fabricated wave deaths or ability injections are allowed here.
            GameObject* object = nullptr;
            MaNGOS::NearestGameObjectEntryInObjectRangeCheck check(*bot, entry, INTERACTION_DISTANCE);
            MaNGOS::GameObjectLastSearcher<MaNGOS::NearestGameObjectEntryInObjectRangeCheck> searcher(object, check);
            Cell::VisitGridObjects(bot, searcher, INTERACTION_DISTANCE);
            if (!object) return "native scene gameobject not in normal interaction range";
            object->Use(bot);
            sLog.outError("[BOSS-SCENE-USE] leader=%u entry=%u map=%u inst=%u", bot->GetGUIDLow(), entry, bot->GetMapId(), bot->GetInstanceId());
            return "native scene used original gameobject";
        }
        Creature* creature = NativeCreature(bot, entry);
        if (!creature) return "native scene creature is not actually present alive in this room";
        if (mode == "nativeengage")
        {
            auto root = Probes().find(bot->GetGUIDLow());
            if (root == Probes().end() || !root->second.nativeSpawn) return "native engage requires a tracked native scene";
            return NativeEngage(bot, creature, members) ? "native scene engagement requested" : "native scene activation is still owned by the original event";
        }
        if (mode == "nativewatch" && args.size() > 4)
        {
            auto const& step = args[4];
            bool const advance = step == "advance" && args.size() == 8;
            if (!advance && !(args.size() == 5 && (step == "open" || step == "release")))
                return "native watch requires advance x y z, open or release";
            if (!PlayerbotAI::IsTank(bot))
                return "native watch pickup requires a tank observer";
            for (Player* member : members)
            {
                auto const probe = Probes().find(member->GetGUIDLow());
                if (probe == Probes().end() || !probe->second.nativeSpawn || probe->second.boss != creature->GetObjectGuid())
                    return "native watch pickup requires a complete tracked roster";
            }

            if (advance)
            {
                if (creature->IsInCombat() || std::any_of(members.begin(), members.end(),
                    [](Player const* member) { return member->IsInCombat(); }))
                    return "native watch advance requires an idle boss and roster";

                float x, y, z;
                char trailing;
                std::string const coordinates = args[5] + " " + args[6] + " " + args[7];
                if (std::sscanf(coordinates.c_str(), "%f %f %f %c", &x, &y, &z, &trailing) != 3
                    || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
                    return "native watch advance needs finite coordinates";

                MotionMaster& motion = *bot->GetMotionMaster();
                MotionMaster::MovementScope owner(motion, MovementOwner::Opening);
                if (!motion.ReserveBotMovement(MovementOwner::Opening))
                    return "native watch advance could not reserve opening movement";
                motion.MovePoint(0, x, y, z, FORCED_MOVEMENT_RUN);
                sLog.outError("[BOSS-SCENE-PICKUP-ADVANCE] tank=%u inst=%u from=%.3f,%.3f,%.3f to=%.3f,%.3f,%.3f",
                    bot->GetGUIDLow(), bot->GetInstanceId(), bot->GetPositionX(), bot->GetPositionY(),
                    bot->GetPositionZ(), x, y, z);
                return "native watch tank advance requested";
            }

            float const threat = creature->getThreatManager().getThreat(bot);
            if (step == "release" && (!creature->IsInCombat() || creature->GetVictim() != bot || threat <= 0.0f))
                return "native watch is waiting for the tank to establish threat";
            if (step == "open")
            {
                for (Player* member : members)
                    sLog.outError("[BOSS-SCENE-PICKUP-READY] guid=%u hp=%u/%u mana=%u/%u moving=%u combat=%u",
                        member->GetGUIDLow(), member->GetHealth(), member->GetMaxHealth(),
                        member->GetPower(POWER_MANA), member->GetMaxPower(POWER_MANA),
                        uint32(member->IsMoving()), uint32(member->IsInCombat()));
                bot->GetMotionMaster()->StopOwnedBotMovement(MovementOwner::Opening);
                bot->GetPlayerbotAI()->SetScenarioPreparationHold(false);
                ai::Event pullEvent("attack anything", creature->GetObjectGuid());
                if (!bot->GetPlayerbotAI()->DoSpecificAction("pull my target", pullEvent, true))
                    return "native watch production pull request was not admitted";
            }
            else
            {
                for (Player* member : members)
                    member->GetPlayerbotAI()->SetScenarioPreparationHold(false);
            }

            sLog.outError("[BOSS-SCENE-PICKUP] step=%s tank=%u boss=%u inst=%u victim=%u threat=%.1f dist=%.2f",
                step.c_str(), bot->GetGUIDLow(), creature->GetEntry(), bot->GetInstanceId(),
                creature->GetVictim() ? creature->GetVictim()->GetGUIDLow() : 0, threat, bot->GetDistance(creature));
            for (Player* member : members) Snapshot(member);
            return "native watch pickup step recorded";
        }
        if (mode != "nativeboss" && mode != "nativewatch" && mode != "nativepull") return "unknown native scene operation";
        if (mode == "nativeboss" || mode == "nativepull")
            for (Player* member : members)
                if (member->IsInCombat() || Probes().count(member->GetGUIDLow())) return "native scene start requires idle untracked members";
        for (Player* member : members)
        {
            Probe p; p.boss = creature->GetObjectGuid(); p.nativeSpawn = true;
            p.started = WorldTimer::getMSTime(); p.x = member->GetPositionX(); p.y = member->GetPositionY(); p.z = member->GetPositionZ();
            p.taken = member->botDamageTaken; p.dealt = member->botDamageDealt;
            for (auto const& count : member->botSpellCounts) p.casts += count.second;
            Probes()[member->GetGUIDLow()] = p;
        }
        sLog.outError("[BOSS-SCENE-START] leader=%u entry=%u map=%u inst=%u regular=%u members=%u nativeAI=1 nativeDbGuid=%u forcedCast=0 forcedCooldown=0 hp=%.1f xyz=%.2f,%.2f,%.2f",
            bot->GetGUIDLow(), creature->GetEntry(), bot->GetMapId(), bot->GetInstanceId(), uint32(bot->GetMap()->IsRegularDifficulty()), uint32(members.size()),
            creature->GetDbGuid(), creature->GetHealthPercent(), creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ());
        if (mode == "nativepull")
        {
            // Same request/admission/stance/reach/native cast chain as live pull.
            // No SetInCombatWith, AddThreat, AttackStart or forced attack here.
            for (Player* member : members) member->GetPlayerbotAI()->SetScenarioPreparationHold(false);
            ai::Event pullEvent("attack anything", creature->GetObjectGuid());
            bool const requested = bot->GetPlayerbotAI()->DoSpecificAction("pull my target", pullEvent, true);
            sLog.outError("[BOSS-SCENE-PULL] leader=%u entry=%u map=%u inst=%u requested=%u members=%u productionPull=1 forcedThreat=0 forcedAttack=0",
                bot->GetGUIDLow(), creature->GetEntry(), bot->GetMapId(), bot->GetInstanceId(), uint32(requested), uint32(members.size()));
            for (Player* member : members) Snapshot(member);
            return requested ? "native scene production pull requested; wait native spell and real combat" : "native scene production pull not admitted; inspect preparation";
        }
        if (mode == "nativeboss")
        {
            for (Player* member : members) member->GetPlayerbotAI()->SetScenarioPreparationHold(false);
            uint32 const firstTarget = args.size() > 4 ? uint32(atoi(args[4].c_str())) : entry;
            if (firstTarget) NativeEngage(bot, NativeCreature(bot, firstTarget), members);
        }
        for (Player* member : members) Snapshot(member);
        return "native scene tracked without replacing original actors or changing resources";
    }

// Insert INSIDE namespace simmechanic. Host includes CastAvoidance.h,
// PullbackSafety.h, <sstream> at file scope. Explicit SIM command ONLY.
inline std::string AvoidanceProbe(Player* bot, Creature* source, uint32 spell)
{
    std::ostringstream out;
    out.setf(std::ios::fixed); out.precision(3);
    if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->GetMap()
        || !bot->GetPlayerbotAI() || !source || !source->IsInWorld()
        || !source->IsAlive() || !source->IsInMap(bot)) return "[AVOIDPROBE] invalid bot/source";
    PlayerbotAI* const botAI = bot->GetPlayerbotAI();
    float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
    float const infinity = std::numeric_limits<float>::max();
    Spell* cast = source->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!cast) cast = source->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    bool const actualCast = cast && cast->m_spellInfo->Id == spell;
    out << "[AVOIDPROBE] ms=" << WorldTimer::getMSTime() << " bot=" << bot->GetGUIDLow()
        << " map=" << bot->GetMapId() << " inst=" << bot->GetInstanceId()
        << " sourceRaw=" << source->GetObjectGuid().GetRawValue()
        << " sourceDbGuid=" << source->GetDbGuid() << " entry=" << source->GetEntry()
        << " requestedSpell=" << spell << " currentSpell=" << (cast ? cast->m_spellInfo->Id : 0)
        << " matchingRealCast=" << actualCast << " xyz=" << bx << ',' << by << ',' << bz
        ;
    out << '\n';
    std::vector<castavoid::Threat> threats;
    for (auto const& rule : castavoid::Rules(bot->GetMapId()))
        if (rule.spell == spell)
        {
            threats.push_back({source, rule});
            out << "[AVOIDPROBE-RULE] radius=" << rule.radius << " break_los=" << rule.cover
                << " losProofEligible=" << (rule.cover && actualCast) << '\n';
        }
    // Resolve raw GUID to the real object: counter is NOT DBguid.

    if (threats.empty()) { out << "[AVOIDPROBE] result=no-configured-rule\n"; return out.str(); }
    // Same real-unit scan and distance policy as production. Single requested
    // source/spell, not Tick's multi-caster discovery/remembered-caster state.
    std::list<Unit*> const idle = partypos::ScanHostiles(bot, 80.0f);
    auto realIdleSafe = [&](float x, float y)
    {
        for (Unit* unit : idle)
        {
            if (!unit || !unit->IsInWorld() || !unit->IsAlive() || unit->IsInCombat()) continue;
            if (partypos::Dist2d(x, y, unit->GetPositionX(), unit->GetPositionY())
                < unit->GetCombatReach() + partypos::IDLE_MOB_MARGIN) return false;
        }
        return true;
    };
    auto emitPath = [&](char const* mode, Movement::PointsArray const& path)
    {
        for (size_t j = 0; j < path.size(); ++j)
            out << "[AVOIDPROBE-PATH] mode=" << mode << " i=" << j
                << " xyz=" << path[j].x << ',' << path[j].y << ',' << path[j].z << '\n';
    };
    Movement::PointsArray normal;
    float normalLength;
    bool const normalFound = castavoid::FindPath(bot, threats, normal, normalLength, &idle);
    out << "[AVOIDPROBE-NORMAL] found=" << normalFound << " points=" << normal.size()
        << " length=" << (normalFound ? normalLength : -1.0f)
        << " currentSafeAt=" << castavoid::SafeAt(bot, threats, bx, by, bz)
        << " currentRealIdleSafe=" << realIdleSafe(bx, by)
        << " scope=requested-source-spell\n";
    if (normalFound) emitPath("normal", normal);
    // Same ring order until first winner; production bestLength is infinity
    // before that winner. This intentionally returns first feasible evidence.
    float maxRadius = 0;
    for (auto const& t : threats) maxRadius = std::max(maxRadius, t.rule.radius + 2.0f);
    maxRadius = std::min(60.0f, maxRadius);
    float const away = std::atan2(by - source->GetPositionY(), bx - source->GetPositionX());
    std::map<std::string, uint32> rejected;
    uint32 tested = 0;
    Movement::PointsArray shadow;
    for (float r = 0.75f; r <= maxRadius && shadow.empty(); r += 0.75f)
        for (uint32 i = 0; i < 32 && shadow.empty(); ++i)
        {
            ++tested;
            float const angle = away + float(i) * float(2.0 * M_PI / 32.0);
            float const x = bx + r * std::cos(angle), y = by + r * std::sin(angle);
            float z;
            if (!partypos::TerrainOK(bot->GetMap(), bz, x, y, z)) { ++rejected["candidate-terrain"]; continue; }
            if (!castavoid::SafeAt(bot, threats, x, y, z)) { ++rejected["candidate-spell"]; continue; }
            if (!partypos::SafeFromHazards(bot, x, y)) { ++rejected["candidate-hazard"]; continue; }
            if (!realIdleSafe(x, y)) { ++rejected["candidate-idle-distance"]; continue; }
            PathFinder pf(bot);
            if (!pf.calculate(x, y, z)) { ++rejected["calculate"]; continue; }
            if (pf.getPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)) { ++rejected["path-type"]; continue; }
            auto const& path = pf.getPath();
            if (path.size() < 2) { ++rejected["path-size"]; continue; }
            if ((path.back() - G3D::Vector3(x, y, z)).squaredLength() > 1.0f)
            { ++rejected["path-endpoint-tolerance"]; continue; }
            char const* reason = "unknown";
            if (!castavoid::RemainingPathSafe(bot, path, &reason, &idle))
            { ++rejected[std::string("remaining-") + reason]; continue; }
            auto const& end = path.back();
            if (!castavoid::SafeAt(bot, threats, end.x, end.y, end.z)) { ++rejected["end-spell"]; continue; }
            if (!partypos::SafeFromHazards(bot, end.x, end.y)) { ++rejected["end-hazard"]; continue; }
            if (!realIdleSafe(end.x, end.y)) { ++rejected["end-idle-distance"]; continue; }
            shadow = path;
            float length = 0;
            for (size_t j = 1; j < path.size(); ++j) length += (path[j] - path[j - 1]).length();
            out << "[AVOIDPROBE-SHADOW-FIRST] ring=" << r << " direction=" << i << " tested=" << tested
                << " candidate=" << x << ',' << y << ',' << z << " points=" << path.size()
                << " length=" << length << " pathType=" << uint32(pf.getPathType())
                << " candidateTerrain=1 candidateSafeAt=1 candidateHazard=1 candidateRealIdle=1"
                << " calculate=1 pathComplete=1 pathSize=1 endpointTolerance=1 remainingPathSafe=1"
                << " endSafeAt=1 endHazard=1 endRealIdle=1"
                << " normalCandidateIdleGate=" << partypos::SafeFromIdleHostiles(bot, x, y, idle)
                << " normalEndIdleGate=" << partypos::SafeFromIdleHostiles(bot, end.x, end.y, idle) << '\n';
            for (auto const& t : threats)
            {
                float const dx = end.x - source->GetPositionX(), dy = end.y - source->GetPositionY();
                float const dz = end.z - source->GetPositionZ();
                bool const eligible = t.rule.cover && actualCast;
                out << "[AVOIDPROBE-COVER] radius=" << t.rule.radius << " break_los=" << t.rule.cover
                    << " realCast=" << actualCast << " tested=" << eligible
                    << " covered=" << (eligible && castavoid::SpellCovered(bot, t, end.x, end.y, end.z))
                    << " endpointCenter3d=" << std::sqrt(dx * dx + dy * dy + dz * dz)
                    << " radiusPlusOne=" << t.rule.radius + 1.0f << '\n';
            }
            emitPath("shadow-first", shadow);
        }
    out << "[AVOIDPROBE-RESULT] normalFound=" << normalFound << " shadowFound=" << !shadow.empty()
        << " tested=" << tested << " maxRadius=" << maxRadius
        << " castScope=" << (actualCast ? "live-matching-cast" : "configured-radius-only-no-LOS-proof")
        << " selectedPathExecuted=0\n";
    for (auto const& gate : rejected)
        out << "[AVOIDPROBE-REJECT] firstFailGate=" << gate.first << " count=" << gate.second << '\n';
    return out.str();
}

    // SIM combat slices only: source-owned script coordinates, never arbitrary
    // user coordinates or fabricated event completion. Native spawn lifecycle owns
    // AI, immunities, helpers, cooldowns and scripted activation.
    inline std::string ScriptSlice(Player* bot, uint32 entry)
    {
        struct Anchor { uint32 map, entry; float x,y,z,o; bool heroicOnly; };
        static Anchor const anchors[] = {
            {269,17879,-2030.832f,7024.944f,23.07182f,3.141593f,false},
            {269,17880,-2030.832f,7024.944f,23.07182f,3.141593f,false},
            {269,17881,-2030.832f,7024.944f,23.07182f,3.141593f,false},
            {554,19220,139.5425f,149.3192f,25.65904f,4.63f,false},
            {556,23035,-89.20406f,287.9736f,26.5665f,3.001966f,true}
        };
        Anchor const* anchor = nullptr;
        for (auto const& candidate : anchors)
            if (candidate.entry == entry && candidate.map == bot->GetMapId()) anchor=&candidate;
        if (!anchor || (anchor->heroicOnly && bot->GetMap()->IsRegularDifficulty()))
            return "script slice refuses unsupported map/entry/difficulty";
        auto members=NativeRoster(bot);
        if (members.size()!=5) return "script slice requires five actual public living members";
        for (Player* member : members)
            if (member->IsInCombat()) return "script slice refuses an active encounter";
        if (std::hypot(bot->GetPositionX()-anchor->x,bot->GetPositionY()-anchor->y)>65
            || std::fabs(bot->GetPositionZ()-anchor->z)>5) return "script slice requires actual original boss room staging";
        if (NativeCreature(bot,entry)) return "script slice refuses duplicate original actor";
        Creature* boss=bot->SummonCreature(entry,anchor->x,anchor->y,anchor->z,anchor->o,TEMPSPAWN_TIMED_DESPAWN,900000);
        if (!boss) return "script slice native summon failed";
        sLog.outError("[BOSS-SCENE-SLICE] leader=%u entry=%u map=%u inst=%u regular=%u nativeAI=1 forcedCast=0 forcedCooldown=0 originalPreEventCovered=0 xyz=%.5f,%.5f,%.5f",
            bot->GetGUIDLow(),entry,bot->GetMapId(),bot->GetInstanceId(),uint32(bot->GetMap()->IsRegularDifficulty()),anchor->x,anchor->y,anchor->z);
        return "script-defined native combat slice spawned; wait original activation then nativewatch";
    }

    inline std::string Handle(Player* bot, std::vector<std::string> const& args)
    {
        std::string const mode = args[2];
        if (mode == "roadstate")
        {
            if (bot->GetMapId() != 568 || !bot->GetMap()->IsDungeon()) return "roadstate requires native map568";
            for (uint32 guid : {5680395u,5680398u,5680400u,5680399u,5680401u,5680404u,5680403u,5680402u,5680405u})
                if (Creature* actor = bot->GetMap()->GetCreature(guid))
                    sLog.outError("[ROAD-ACTOR] tick=%u inst=%u dbguid=%u guid=%u entry=%u alive=%u hp=%u combat=%u victim=%u xyz=%.3f,%.3f,%.3f",
                        WorldTimer::getMSTime(), bot->GetInstanceId(), guid, actor->GetGUIDLow(), actor->GetEntry(), uint32(actor->IsAlive()),
                        actor->GetHealth(), uint32(actor->IsInCombat()), actor->GetVictim() ? actor->GetVictim()->GetGUIDLow() : 0,
                        actor->GetPositionX(), actor->GetPositionY(), actor->GetPositionZ());
            uint32 eagles = 0, warriors = 0;
            std::list<Unit*> units;
            MaNGOS::AnyUnitInObjectRangeCheck check(bot,180.0f);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units,check);
            Cell::VisitAllObjects(bot,searcher,180.0f);
            for (Unit* actor : units)
            {
                if (!actor || !actor->IsCreature() || !actor->IsAlive()) continue;
                if (actor->GetEntry()==24159) ++eagles;
                else if (actor->GetEntry()==24225) ++warriors;
                else continue;
                sLog.outError("[ROAD-ADD] tick=%u inst=%u guid=%u entry=%u combat=%u victim=%u xyz=%.3f,%.3f,%.3f",
                    WorldTimer::getMSTime(),bot->GetInstanceId(),actor->GetGUIDLow(),actor->GetEntry(),uint32(actor->IsInCombat()),
                    actor->GetVictim()?actor->GetVictim()->GetGUIDLow():0,actor->GetPositionX(),actor->GetPositionY(),actor->GetPositionZ());
            }
            sLog.outError("[ROAD-STATE] tick=%u inst=%u state=%u eagles=%u warriors=%u radius=180",
                WorldTimer::getMSTime(),bot->GetInstanceId(),bot->GetInstanceData()->GetData(TYPE_AKILZON_GAUNTLET),eagles,warriors);
            return "bounded native road snapshot complete";
        }
        if (mode == "terrainprobe")
        {
            if(args.size()!=8 || (bot->GetMapId()!=532 && bot->GetMapId()!=585) || bot->IsInCombat())return "terrainprobe requires idle map532/map585 actor x y z radius step";
            float const cx=float(atof(args[3].c_str())),cy=float(atof(args[4].c_str())),cz=float(atof(args[5].c_str()));
            float const radius=float(atof(args[6].c_str())),step=float(atof(args[7].c_str()));
            if(!std::isfinite(cx)||!std::isfinite(cy)||!std::isfinite(cz)||!std::isfinite(radius)||!std::isfinite(step)
                || radius<=0 || radius>60 || step<2 || step>10)return "terrainprobe invalid sample bounds";
            int const n=int(radius/step);
            for(int ix=-n;ix<=n;++ix)for(int iy=-n;iy<=n;++iy)
            {
                float const x=cx+ix*step,y=cy+iy*step;
                float z=cz;
                bool const terrain=partypos::TerrainOK(bot->GetMap(),cz,x,y,z);
                bool clear=terrain;
                if(clear)for(int i=0;i<8;++i)
                {
                    float const angle=float(i)*float(M_PI)/4;
                    if(!bot->GetMap()->IsInLineOfSight(x,y,z+1,x+cosf(angle)*0.7f,y+sinf(angle)*0.7f,z+1,false)){clear=false;break;}
                }
                sLog.outError("[TERRAIN-SAMPLE] map=%u inst=%u x=%.3f y=%.3f z=%.3f ground=%.3f terrain=%u clear=%u los=%u",
                    bot->GetMapId(),bot->GetInstanceId(),x,y,z,bot->GetMap()->GetHeight(x,y,cz,true),uint32(terrain),uint32(clear),
                    uint32(terrain && bot->GetMap()->IsInLineOfSight(x,y,z+1.5f,cx,cy,cz+1.5f,false)));
            }
            return "terrainprobe read-only sampling complete";
        }
        if (mode == "roomclear")
        {
            // Teleporting players loads grids, which re-creates creature spawns that
            // were removed before the teleport. Purge everything except the boss and
            // report the residual so the caller can repeat until the room is clean.
            if (args.size() != 4 || !bot->GetMap()->IsDungeon())
                return "roomclear requires an instanced actor and the boss entry to keep";
            uint32 const keep = uint32(atoi(args[3].c_str()));
            if (!keep) return "roomclear requires a positive boss entry";
            bool const malacrass = bot->GetMapId() == 568 && keep == 24239;
            bool const zuljin = bot->GetMapId() == 568 && keep == 23863;
            bool const bear = bot->GetMapId() == 568 && keep == NPC_NALORAKK;
            bool const dragonhawk = bot->GetMapId() == 568 && keep == NPC_JANALAI;
            bool const platform = bear || dragonhawk;
            if (bot->GetMapId() != 532 && !malacrass && !zuljin && !platform)
                return "roomclear requires map532 or a supported native Zul'Aman test scene";
            if (bot->IsInCombat()) return "roomclear refuses an active fight";
            for (auto const& ref : bot->GetMap()->GetPlayers())
                if (ref.getSource() && !ref.getSource()->GetPlayerbotAI())
                    return "roomclear refuses an instance with a human";
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->getSource())
                        if (member->IsInMap(bot) && member->IsInCombat()) return "roomclear refuses an active party fight";
            Map* map = bot->GetMap();
            if (bot->GetMapId() == 532)
            {
                uint32 removed = 0, residual = 0, kept = 0, helpers = 0;
                auto& store = map->GetObjectsStore();
                std::vector<Creature*> unrelated;
                for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
                {
                    Creature* c = it->second;
                    if (!c || !c->IsAlive()) continue;
                    if (c->GetEntry() == keep) { ++kept; continue; }
                    if (NativeEncounterHelper(c, keep)) { ++helpers; continue; }
                    unrelated.push_back(c);
                }
                // Despawn callbacks may change the creature store. Finish collecting
                // before removing anything, as in the pre-entry cleanup above.
                for (Creature* c : unrelated)
                {
                    c->ForcedDespawn();
                    ++removed;
                }
                for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
                {
                    Creature* c = it->second;
                    if (c && c->IsAlive() && c->GetEntry() != keep && !NativeEncounterHelper(c, keep)) ++residual;
                }
                sLog.outError("[ROOMCLEAR] inst=%u keep=%u kept=%u removed=%u residual=%u helpers=%u",
                    bot->GetInstanceId(), keep, kept, removed, residual, helpers);
                return residual ? "roomclear residual creatures remain" : "roomclear instance holds only the boss and native helpers";
            }
            auto* za = dynamic_cast<instance_zulaman*>(bot->GetInstanceData());
            if (!za) return "roomclear requires the native Zul'Aman instance";
            // Malacrass includes the six entrance guards. Zul'jin includes the
            // forty approach savages. The two circles meet at y=895.
            auto const& checkpoint = aBearEventInfo[MAX_BEAR_WAVES - 1];
            float const x = bear ? checkpoint.x : dragonhawk ? -34.316f : 120.f;
            float const y = bear ? checkpoint.y : dragonhawk ? 1149.64f : malacrass ? 950.f : 770.f;
            float const radius = bear ? checkpoint.aggroDist : dragonhawk ? 100.f : malacrass ? 55.f : 125.f;
            for (float dx : {-radius, 0.f, radius})
                for (float dy : {-radius, 0.f, radius})
                    map->ForceLoadGrid(x + dx, y + dy);
            std::vector<uint32> randomSpawns;
            if (bear) randomSpawns = {5680052u, 5680053u};
            if (malacrass) randomSpawns = {5680437u};
            for (uint32 guid : randomSpawns)
            {
                Creature* c = map->GetCreature(guid);
                sLog.outError("[ROOMCLEAR-RANDOM] inst=%u keep=%u dbguid=%u id=0 entry=%u guid=%u alive=%u",
                    bot->GetInstanceId(), keep, guid, c ? c->GetEntry() : 0, c ? c->GetGUIDLow() : 0, uint32(c && c->IsAlive()));
            }
            auto logActor = [&](char const* action, Creature* c)
            {
                auto const* data = sObjectMgr.GetCreatureData(c->GetDbGuid());
                sLog.outError("[ROOMCLEAR-%s] inst=%u keep=%u guid=%u dbguid=%u id=%u entry=%u",
                    action, bot->GetInstanceId(), keep, c->GetGUIDLow(), c->GetDbGuid(), data ? data->id : 0, c->GetEntry());
            };
            uint32 removed = 0, kept = 0, helpers = 0, savages = 0, eggs = 0, walls = 0;
            std::set<uint32> spirits, assistants;
            std::vector<Creature*> retained, unrelated;
            auto inspect = [&]()
            {
                kept = helpers = savages = eggs = walls = 0;
                spirits.clear();
                assistants.clear();
                retained.clear();
                unrelated.clear();
                auto classify = [&](Creature* c)
                {
                    if (!c || !c->IsAlive()) return;
                    uint32 const entry = c->GetEntry();
                    if (entry == keep) ++kept;
                    else if (dragonhawk && (entry == NPC_DRAGONHAWK_EGG || entry == NPC_WORLD_TRIGGER_NOT_IMMUNE_PC
                        || entry == 22515 || entry == NPC_EXTERIOR_INVISMAN || entry == 23813 || entry == NPC_KRAZ))
                    {
                        auto const* data = sObjectMgr.GetCreatureData(c->GetDbGuid());
                        if (!data || data->mapid != 568 || data->id != entry) { unrelated.push_back(c); return; }
                        if (entry == NPC_DRAGONHAWK_EGG) ++eggs;
                        if (entry == NPC_WORLD_TRIGGER_NOT_IMMUNE_PC) ++walls;
                        ++helpers;
                    }
                    else if (!platform && entry == NPC_EXTERIOR_INVISMAN)
                        return; // Noncombat event markers are neither trash nor combat helpers.
                    else if (!platform && NativeEncounterHelper(c, keep))
                    {
                        if (zuljin && entry == 23889) ++savages;
                        else if (zuljin) spirits.insert(entry);
                        if (malacrass) assistants.insert(entry);
                        ++helpers;
                    }
                    else
                    {
                        unrelated.push_back(c);
                        return;
                    }
                    retained.push_back(c);
                };
                struct RoomCheck
                {
                    Player* focus;
                    float x, y, radius;
                    WorldObject const& GetFocusObject() const { return *focus; }
                    bool operator()(Unit* u) const
                    {
                        return u && u->GetObjectGuid().IsCreature()
                            && u->GetDistance2d(x, y, DIST_CALC_NONE) <= radius * radius;
                    }
                } check{bot, x, y, radius};
                std::list<Unit*> units;
                MaNGOS::UnitListSearcher<RoomCheck> searcher(units, check);
                Cell::VisitAllObjects(x, y, map, searcher, radius);
                for (Unit* unit : units) classify(static_cast<Creature*>(unit));
            };
            auto ready = [&]()
            {
                Creature* boss = za->GetSingleCreatureFromStorage(keep, true);
                if (kept != 1 || !boss || std::find(retained.begin(), retained.end(), boss) == retained.end()
                    || boss->IsInCombat() || !boss->IsAlive()) return false;
                auto const* data = sObjectMgr.GetCreatureData(boss->GetDbGuid());
                if (!data || data->mapid != 568 || data->id != keep) return false;
                if (bear)
                    return boss->GetDbGuid() == 5680043 && boss->IsWithinDist3d(x, y, checkpoint.z, 5.f)
                        && !boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER) && boss->GetHealth() == boss->GetMaxHealth();
                if (dragonhawk) return boss->GetDbGuid() == 5680045 && eggs == 40 && walls == 4 && helpers == 53;
                if (zuljin) return helpers == 12 && spirits.size() == 4 && savages == 8;
                auto const& actual = za->GetMalacrassAddsEntryList();
                return helpers == 4 && assistants.size() == 4 && assistants == std::set<uint32>(actual.begin(), actual.end());
            };
            inspect();
            if (!ready()) return "roomclear waiting for native boss, prerequisites or helpers; nothing removed";
            // Only remove audited trash spawns. In particular, a missing link
            // must never turn one of the eight opening savages into trash.
            for (Creature* c : unrelated)
            {
                uint32 const guid = c->GetDbGuid();
                bool const trash = (bear && (guid == 5680048 || guid == 5680049 || guid == 5680052 || guid == 5680053))
                    || (malacrass && (guid == 5680370 || guid == 5680371 || guid == 5680406
                        || guid == 5680054 || guid == 5680409 || guid == 5680437))
                    || (zuljin && c->GetEntry() == 23889 && guid >= 5680439 && guid <= 5680478);
                if (c->IsInCombat() || !trash)
                {
                    logActor("BLOCK", c);
                    return "roomclear unexpected room actor; nothing removed";
                }
            }
            // Despawn callbacks may change the store. Resolve each remaining GUID anew.
            std::vector<ObjectGuid> pending;
            for (Creature* c : unrelated) pending.push_back(c->GetObjectGuid());
            for (ObjectGuid guid : pending)
                if (Creature* c = map->GetCreature(guid); c && c->IsAlive())
                {
                    logActor("REMOVE", c);
                    c->ForcedDespawn();
                    ++removed;
                }
            inspect();
            uint32 const residual = uint32(unrelated.size());
            for (Creature* c : retained) logActor("KEEP", c);
            for (Creature* c : unrelated) logActor("RESIDUAL", c);
            sLog.outError("[ROOMCLEAR-ZA] inst=%u keep=%u spirits=%u savages=%u assistants=%u eggs=%u walls=%u residual=%u",
                bot->GetInstanceId(), keep, uint32(spirits.size()), savages, uint32(assistants.size()), eggs, walls, residual);
            if (!ready()) return "roomclear lost native boss or helpers during cleanup";
            sLog.outError("[ROOMCLEAR] inst=%u keep=%u kept=%u removed=%u residual=%u helpers=%u",
                bot->GetInstanceId(), keep, kept, removed, residual, helpers);
            return residual ? "roomclear residual creatures remain" : "roomclear instance holds only the boss and native helpers";
        }
        if (mode == "scriptspawn")
            return args.size() == 4 ? ScriptSlice(bot, uint32(atoi(args[3].c_str()))) : "scriptspawn requires a supported original script entry";
        if (mode == "avoidprobe")
        {
            if (args.size() != 4) return "avoidprobe requires the configured spell ID";
            auto root = Probes().find(bot->GetGUIDLow());
            Creature* source = root == Probes().end() ? nullptr : bot->GetMap()->GetCreature(root->second.boss);
            return AvoidanceProbe(bot, source, uint32(atoi(args[3].c_str())));
        }
        if (mode == "pretrialsetup")
        {
            if (bot->IsInCombat() || bot->IsBeingTeleported()) return "pretrial setup refuses active combat or teleport";
            if (Group* group = bot->GetGroup())
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                    if (ref->getSource() && !ref->getSource()->GetPlayerbotAI()) return "pretrial setup refuses human party";
            bool const resurrected = !bot->IsAlive();
            Cleanup(bot);
            bot->RemoveFromGroup();
            if (resurrected)
            {
                bot->ResurrectPlayer(1.0f, false);
                bot->SpawnCorpseBones();
            }
            bot->GetPlayerbotAI()->Unmount();
            bot->SetHealth(bot->GetMaxHealth());
            bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));
            bool const teleported = bot->TeleportTo(1, 16222.3f, 16266.8f, 12.6f, 0);
            sLog.outError("[BOSS-SCENE-PRETRIAL] guid=%u resurrected=%u teleportAccepted=%u inCombat=0 countsAsKill=0", bot->GetGUIDLow(), uint32(resurrected), uint32(teleported));
            return teleported ? "pretrial scene initialization pending outside teleport" : "pretrial scene outside teleport refused";
        }
        if (mode == "fresh")
        {
            if (bot->GetMap()->IsDungeon() || bot->GetGroup() || !bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported())
                return "fresh scene requires an ungrouped live idle public actor outside instances";
            uint32 count = 0;
            for (uint8 difficulty = 0; difficulty < MAX_DIFFICULTY; ++difficulty)
            {
                auto& binds = bot->GetBoundInstances(Difficulty(difficulty));
                for (auto it = binds.begin(); it != binds.end();)
                {
                    bot->UnbindInstance(it, Difficulty(difficulty));
                    ++count;
                }
            }
            sLog.outError("[BOSS-SCENE-FRESH] guid=%u unbound=%u inCombat=0 outside=1", bot->GetGUIDLow(), count);
            return "fresh scene core instance bindings released";
        }
        if (mode == "nativeboss" || mode == "nativepull" || mode == "nativewatch" || mode == "nativeengage" || mode == "nativeuse" || mode == "nativetrigger" || mode == "nativeprepare")
            return NativeScene(bot, args);
        if (mode == "motionstage" && args.size() == 7)
        {
            uint32 const map = uint32(std::stoul(args[3]));
            if ((map != 532 && map != 547) || bot->IsInCombat() || !bot->IsAlive())
                return "motionstage requires idle actor and map532/547";
            float const x = std::stof(args[4]), y = std::stof(args[5]), z = std::stof(args[6]);
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return "invalid motionstage coordinates";
            Cleanup(bot);
            bot->RemoveFromGroup();
            bot->GetPlayerbotAI()->Unmount();
            bot->GetPlayerbotAI()->ChangeStrategy("+stay,+passive,-follow,-dungeon", BotState::BOT_STATE_NON_COMBAT);
            bot->GetPlayerbotAI()->ChangeStrategy("+stay,+passive,-follow,-dungeon", BotState::BOT_STATE_COMBAT);
            return bot->TeleportTo(map, x, y, z, 0) ? "motionstage pending native teleport" : "motionstage refused";
        }
        if (mode == "motionobserve")
        {
            std::list<Unit*> units;
            MaNGOS::AnyUnitInObjectRangeCheck check(bot, 180.0f);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
            Cell::VisitAllObjects(bot, searcher, 180.0f);
            for (Unit* unit : units)
                if (unit && unit->IsCreature() && (unit->GetEntry() == 17521 || unit->GetEntry() == 17942))
                {
                    Creature* boss = static_cast<Creature*>(unit);
                    sLog.outString("[MOTIONCHECK] entry=%u guid=%u dbguid=%u map=%u inst=%u alive=%u combat=%u motion=%u moving=%u xyz=%.5f,%.5f,%.5f actor=%.5f,%.5f,%.5f ignoreMmap=%u",
                        boss->GetEntry(), boss->GetGUIDLow(), boss->GetDbGuid(), boss->GetMapId(), boss->GetInstanceId(),
                        uint32(boss->IsAlive()), uint32(boss->IsInCombat()), uint32(boss->GetMotionMaster()->GetCurrentMovementGeneratorType()),
                        uint32(boss->IsMoving()), boss->GetPositionX(), boss->GetPositionY(), boss->GetPositionZ(),
                        bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), uint32(boss->IsIgnoringMMAP() == Unit::MmapForcingStatus::IGNORED));
                }
            return "motion observations recorded; no boss movement injected";
        }
        if (mode == "motionwolf")
        {
            if (bot->GetMapId() != 532 || bot->IsInCombat() || !bot->IsAlive()) return "motionwolf requires idle actor in532";
            Cleanup(bot);
            Creature* boss = bot->SummonCreature(17521, -10890.22070312f, -1763.26367188f, 90.62062836f, 0, TEMPSPAWN_TIMED_DESPAWN, 60000);
            if (!boss) return "motionwolf summon failed";
            Probe p; p.boss = boss->GetObjectGuid(); p.started = WorldTimer::getMSTime();
            p.x = bot->GetPositionX(); p.y = bot->GetPositionY(); p.z = bot->GetPositionZ(); p.taken = bot->botDamageTaken;
            Probes()[bot->GetGUIDLow()] = p;
            boss->AI()->AttackStart(bot);
            return "motionwolf native AI chase started; no forced movement";
        }
        if (mode == "motioncleanup")
        {
            Cleanup(bot);
            bot->GetPlayerbotAI()->ResetStrategies();
            return "motion fixture cleaned and strategies restored";
        }
        if (mode == "state") { Snapshot(bot); return "mechanic snapshot recorded (observer does not register hazards)"; }
        if (mode == "states")
        {
            if (!bot->GetGroup()) return "mechanic states requires a group";
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                if (ref->getSource() && ref->getSource()->IsInWorld() && !ref->getSource()->IsBeingTeleported()) Snapshot(ref->getSource());
            return "mechanic group snapshots recorded";
        }
        if (mode == "stop") { Cleanup(bot); return "mechanic fixture cleaned"; }
        if (mode == "stopgroup" || mode == "resetgroup")
        {
            uint32 const expected = (bot->GetMapId() == 532 || bot->GetMapId() == 568) ? 10u : 5u;
            auto root = Probes().find(bot->GetGUIDLow());
            if (root == Probes().end() || !bot->GetGroup() || bot->GetGroup()->GetMembersCount() != expected)
                return "boss scene stop/reset requires its complete tracked party";
            ObjectGuid const bossGuid = root->second.boss;
            std::vector<std::pair<Player*, Probe>> members;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || member->IsBeingTeleported() || !member->GetPlayerbotAI()
                    || !playerbot::UsesFixedBotGear(member) || member->GetPlayerbotAI()->HasRealPlayerMaster())
                    return "boss scene stop/reset refuses incomplete/non-public roster";
                auto p = Probes().find(member->GetGUIDLow());
                if (p == Probes().end() || p->second.boss != bossGuid) return "boss scene stop/reset refuses mixed or untracked party";
                if (mode == "resetgroup" && (!member->IsAlive() || !member->IsInMap(bot)))
                    return "boss scene reset requires all tracked members alive in this instance";
                members.push_back({member, p->second});
            }
            if (members.size() != expected) return "boss scene stop/reset needs all actual members";
            for (auto const& member : members)
            {
                Cleanup(member.first);
                if (mode == "resetgroup")
                {
                    member.first->SetHealth(member.first->GetMaxHealth());
                    member.first->SetPower(POWER_MANA, member.first->GetMaxPower(POWER_MANA));
                    if (!member.first->TeleportTo(member.first->GetMapId(), member.second.x, member.second.y, member.second.z, 0))
                        return "boss scene reset core teleport refused";
                }
            }
            sLog.outError("[BOSS-SCENE-RESET] leader=%u members=%u reset=%u resurrected=0",
                bot->GetGUIDLow(), expected, uint32(mode == "resetgroup"));
            return mode == "resetgroup" ? "boss scene reset ready after teleport acknowledgments" : "boss scene party stopped";
        }
        if (mode == "room" || mode == "gather" || mode == "roomkeep" || mode == "roomkeepwide" || mode == "roomauditwide" || mode == "refill")
        {
            if (!bot->GetMap()->IsDungeon() || bot->GetMap()->IsRaid() || !bot->GetGroup() || bot->GetGroup()->GetMembersCount() != 5)
                return "mechanic room requires a real five-member non-raid dungeon group";
            std::vector<Player*> members;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(bot) || member->IsBeingTeleported()
                    || !member->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(member) || member->GetPlayerbotAI()->HasRealPlayerMaster())
                    return "mechanic room rejects incomplete/non-public/dead/transitioning roster";
                if ((mode == "roomkeepwide" || mode == "refill") && (member->IsInCombat() || Probes().count(member->GetGUIDLow())))
                    return "room isolation refuses active combat or an already tracked encounter";
                members.push_back(member);
            }
            if (members.size() != 5) return "mechanic room needs all five actual members in the instance";
            for (auto const& ref : bot->GetMap()->GetPlayers())
                if (ref.getSource() && !ref.getSource()->GetPlayerbotAI()) return "mechanic room refuses instance with a human";
            // Keep the stageclean hold until nativepull. Cleanup releases it.
            if (mode == "refill")
            {
                for (Player* member : members)
                {
                    member->SetStandState(UNIT_STAND_STATE_STAND);
                    member->SetHealth(member->GetMaxHealth());
                    member->SetPower(POWER_MANA, member->GetMaxPower(POWER_MANA));
                }
                return "mechanic idle group resources seeded";
            }
            if (mode != "gather")
            {
                std::set<uint32> keep;
                if (mode == "roomkeep" || mode == "roomkeepwide" || mode == "roomauditwide")
                {
                    if (args.size() < 4) return "roomkeep requires native creature entries to preserve";
                    std::string entries;
                    for (size_t i = 3; i < args.size(); ++i)
                    {
                        uint32 const entry = uint32(atoi(args[i].c_str()));
                        if (!entry) return "roomkeep requires positive native entries";
                        if (!entries.empty()) entries += ',';
                        entries += std::to_string(entry);
                    }
                    auto result = WorldDatabase.PQuery("SELECT guid FROM creature WHERE map=%u AND id IN (%s)", bot->GetMapId(), entries.c_str());
                    if (!result) return "roomkeep found no native DB spawns; no objects were removed";
                    do { keep.insert(result->Fetch()[0].GetUInt32()); } while (result->NextRow());
                    std::string guids;
                    for (uint32 guid : keep) { if (!guids.empty()) guids += ','; guids += std::to_string(guid); }
                    auto pack = WorldDatabase.PQuery(
                        "SELECT DISTINCT member.Guid FROM spawn_group_spawn member JOIN spawn_group_spawn seed ON member.Id=seed.Id "
                        "JOIN spawn_group g ON g.Id=seed.Id WHERE g.Type=0 AND seed.Guid IN (%s)", guids.c_str());
                    if (pack) do { keep.insert(pack->Fetch()[0].GetUInt32()); } while (pack->NextRow());
                }
                // Isolate only unrelated DB populations. Preserved native objects
                // retain instance GUIDs, spawn groups and their original AI state.
                float const radius = mode == "roomkeepwide" ? 300.0f : mode == "roomauditwide" ? 250.0f : 100.0f;
                bool const audit = mode == "roomauditwide";
                std::list<Unit*> units;
                MaNGOS::AnyUnitInObjectRangeCheck check(bot, radius);
                MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
                Cell::VisitAllObjects(bot, searcher, radius, mode != "roomkeepwide");
                uint32 count = 0;
                for (Unit* unit : units)
                    if (unit && unit->IsCreature() && unit->IsAlive() && static_cast<Creature*>(unit)->GetDbGuid()
                        && !keep.count(static_cast<Creature*>(unit)->GetDbGuid()))
                    {
                        CreatureData const* spawn = sObjectMgr.GetCreatureData(static_cast<Creature*>(unit)->GetDbGuid());
                        if (!spawn || spawn->mapid != bot->GetMapId()) continue;
                        if (audit)
                            sLog.outError("[MECHCHECK-ROOM-RESIDUAL] leader=%u map=%u inst=%u guid=%u dbguid=%u entry=%u distance=%.2f",
                                bot->GetGUIDLow(),bot->GetMapId(),bot->GetInstanceId(),unit->GetGUIDLow(),
                                static_cast<Creature*>(unit)->GetDbGuid(),unit->GetEntry(),bot->GetDistance(unit));
                        else static_cast<Creature*>(unit)->ForcedDespawn();
                        ++count;
                    }
                sLog.outError("[MECHCHECK-ROOM] leader=%u map=%u inst=%u members=5 radius=%.1f audit=%u unrelatedDbSpawns=%u",
                    bot->GetGUIDLow(),bot->GetMapId(),bot->GetInstanceId(),radius,uint32(audit),count);
                if (audit) return count ? "room audit refuses residual unrelated spawns" : "room audit clear; no resources changed";
            }
            if (mode == "gather" && args.size() < 6) return "mechanic gather requires x y z";
            float const x = mode == "gather" ? std::stof(args[3]) : bot->GetPositionX();
            float const y = mode == "gather" ? std::stof(args[4]) : bot->GetPositionY();
            float const z = mode == "gather" ? std::stof(args[5]) : bot->GetPositionZ();
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return "mechanic gather invalid coordinates";
            for (Player* member : members)
            {
                Cleanup(member);
                member->SetHealth(member->GetMaxHealth());
                member->SetPower(POWER_MANA, member->GetMaxPower(POWER_MANA));
                if (mode == "gather" && !member->TeleportTo(member->GetMapId(), x, y, z, 0)) return "mechanic gather core teleport refused";
            }
            return mode == "gather" ? "mechanic group gather pending acknowledgment" : "mechanic room isolated and initial group resources seeded";
        }
        if (!bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported()) return "mechanic setup requires alive idle actor";
        if (mode == "setup")
        {
            Cleanup(bot);
            bot->RemoveFromGroup();
            bot->GetPlayerbotAI()->Unmount();
            bot->SetHealth(bot->GetMaxHealth());
            bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));
            bot->TeleportTo(1, 16222.3f, 16266.8f, 12.6f, 0);
            return "mechanic public-map setup pending teleport acknowledgment";
        }
        bool const fullBoss = mode == "boss";
        uint32 entry = 0, spell = 0;
        float sx = 0, sy = 0, sz = 0, so = 0;
        if (fullBoss)
        {
            if (args.size() != 4 || !bot->GetMap()->IsDungeon() || !bot->GetGroup() || bot->GetGroup()->GetMembersCount() != 5)
                return "boss scene requires a real five-member dungeon party and native entry";
            uint32 present = 0;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(bot) || member->IsInCombat() || member->IsBeingTeleported()
                    || !member->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(member) || member->GetPlayerbotAI()->HasRealPlayerMaster())
                    return "boss scene requires all five public live idle members in the same instance";
                ++present;
            }
            uint32 mapPlayers = 0;
            for (auto const& ref : bot->GetMap()->GetPlayers())
                if (ref.getSource()) ++mapPlayers;
            if (present != 5 || mapPlayers != 5) return "boss scene refuses an incomplete/shared instance";
            entry = uint32(atoi(args[3].c_str()));
            std::unique_ptr<QueryResult> spawn = WorldDatabase.PQuery(
                "SELECT `position_x`,`position_y`,`position_z`,`orientation` FROM `creature` WHERE `map`=%u AND `id`=%u ORDER BY `guid` LIMIT 1", bot->GetMapId(), entry);
            if (!spawn) return "boss scene entry has no native spawn on this map";
            Field* f = spawn->Fetch(); sx = f[0].GetFloat(); sy = f[1].GetFloat(); sz = f[2].GetFloat(); so = f[3].GetFloat();
            if (std::hypot(bot->GetPositionX() - sx, bot->GetPositionY() - sy) > 60 || std::fabs(bot->GetPositionZ() - sz) > 4)
                return "boss scene requires party staged in the actual native boss room";
        }
        else if (mode == "poison") { entry = 17380; spell = 30916; }
        else if (mode == "boom") { entry = 18708; spell = bot->GetMap()->IsRegularDifficulty() ? 33923 : 38796; }
        else if (mode == "flames") { entry = 19221; spell = bot->GetMap()->IsRegularDifficulty() ? 35275 : 39084; }
        else if (mode == "explosion" && bot->GetMapId() == 556)
        { entry = 18473; spell = bot->GetMap()->IsRegularDifficulty() ? 38197 : 40425; }
        if (!entry || Probes().count(bot->GetGUIDLow())) return "choose poison/boom/flames, or explosion in map556; stop previous probe first";
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        ai->Unmount();
        float const offset = mode == "boom" || mode == "explosion" ? 10.0f : 1.0f;
        Creature* boss = bot->SummonCreature(entry, fullBoss ? sx : bot->GetPositionX() + offset,
            fullBoss ? sy : bot->GetPositionY(), fullBoss ? sz : bot->GetPositionZ(), fullBoss ? so : 0,
            TEMPSPAWN_TIMED_DESPAWN, fullBoss ? 900000 : 45000);
        if (!boss) return "native boss summon failed";
        Probe p; p.boss = boss->GetObjectGuid(); p.started = WorldTimer::getMSTime(); p.x = bot->GetPositionX(); p.y = bot->GetPositionY(); p.z = bot->GetPositionZ(); p.taken = bot->botDamageTaken;
        p.dealt = bot->botDamageDealt;
        for (auto const& count : bot->botSpellCounts) p.casts += count.second;
        Probes()[bot->GetGUIDLow()] = p;
        if (!fullBoss)
        {
            boss->GetCombatManager().SetLeashingDisable(true);
            boss->SetCanCallForAssistance(false);
            boss->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER | UNIT_FLAG_IMMUNE_TO_NPC | UNIT_FLAG_UNTARGETABLE | UNIT_FLAG_UNINTERACTIBLE);
            boss->AI()->SetReactState(REACT_PASSIVE);
            boss->AI()->SetCombatMovement(false);
            boss->AI()->SetMeleeEnabled(false);
            boss->AI()->SetCombatScriptStatus(true); // SINGLE-SPELL probe only
        }
        boss->SetInCombatWith(bot); bot->SetInCombatWith(boss); boss->AddThreat(bot, 1.0f);
        if (fullBoss) boss->AI()->AttackStart(bot); // native immobilization/chase/melee policy
        else boss->Attack(bot, true);
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(boss->GetObjectGuid());
        bot->SetSelectionGuid(boss->GetObjectGuid());
        bot->Attack(boss, ai->IsMelee(bot));
        if (bot->GetGroup() && bot->GetGroup()->GetMembersCount() == 5)
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || member == bot || !member->IsAlive() || !member->IsInMap(bot) || !member->GetPlayerbotAI()) continue;
                Probe support = p; support.x = member->GetPositionX(); support.y = member->GetPositionY(); support.z = member->GetPositionZ();
                support.taken = member->botDamageTaken; support.dealt = member->botDamageDealt; support.casts = 0;
                for (auto const& count : member->botSpellCounts) support.casts += count.second;
                Probes()[member->GetGUIDLow()] = support;
                boss->SetInCombatWith(member); member->SetInCombatWith(boss); boss->AddThreat(member, 0.01f);
                member->GetPlayerbotAI()->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(boss->GetObjectGuid());
                member->SetSelectionGuid(boss->GetObjectGuid());
                member->Attack(boss, member->GetPlayerbotAI()->IsMelee(member));
            }
        if (args.size() > 3 && args[3] == "cast")
        {
            char const* name = bot->getClass() == CLASS_SHAMAN ? "healing wave" : bot->getClass() == CLASS_PRIEST ? "greater heal" :
                bot->getClass() == CLASS_MAGE ? "fireball" : bot->getClass() == CLASS_WARLOCK ? "shadow bolt" : nullptr;
            if (name)
                sLog.outError("[MECHCHECK-PRECAST] guid=%u spell=%s accepted=%u", bot->GetGUIDLow(), name,
                    uint32(ai->CastSpell(name, bot->getClass() == CLASS_PRIEST || bot->getClass() == CLASS_SHAMAN ? static_cast<Unit*>(bot) : boss)));
        }
        // Fresh NPCs carry their initial spell-list cooldowns. Only the fixture's
        // requested cast is advanced; normal player/bot cooldowns are untouched.
        if (!fullBoss) boss->RemoveAllCooldowns();
        // Full Boss scene advances no cooldown and injects no ability; the native
        // combat AI, health phases, Blink and its own cast schedule own everything.
        CanCastResult const result = fullBoss || mode == "flames" ? CAST_OK :
            boss->AI()->DoCastSpellIfCan(nullptr, spell, mode == "boom" || mode == "explosion" ? 0 : CAST_TRIGGERED);
        if (fullBoss)
            sLog.outError("[BOSS-SCENE-START] leader=%u entry=%u map=%u inst=%u regular=%u members=5 nativeAI=1 forcedCast=0 forcedCooldown=0 hp=%.1f xyz=%.2f,%.2f,%.2f",
                bot->GetGUIDLow(), entry, bot->GetMapId(), bot->GetInstanceId(), uint32(bot->GetMap()->IsRegularDifficulty()),
                boss->GetHealthPercent(), sx, sy, sz);
        sLog.outError("[MECHCHECK-START] guid=%u case=%s spell=%u result=%u map=%u inst=%u regular=%u", bot->GetGUIDLow(), mode.c_str(), spell,
            uint32(result), bot->GetMapId(), bot->GetInstanceId(), uint32(bot->GetMap()->IsRegularDifficulty()));
        Snapshot(bot);
        return "native spell probe started; state observes normal bot decisions, stop cleans fixture";
    }
}
