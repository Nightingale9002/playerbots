#pragma once

// Console-only SIM fixture: inject native encounter spells, never bot movement.
// Public-map probes isolate recognition/priority; they are not dungeon acceptance.
#include "playerbot/strategy/values/HazardsValue.h"
#include "playerbot/BotSpecialization.h"
#include "Groups/Group.h"
#include "Entities/Totem.h"
#include "Movement/MoveSpline.h"
#include "AI/BaseAI/CreatureAI.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"

namespace simmechanic
{
    struct Probe
    {
        ObjectGuid boss;
        uint32 started = 0;
        float x = 0, y = 0, z = 0;
        uint64 taken = 0, dealt = 0, casts = 0;
    };

    inline std::map<uint32, Probe>& Probes()
    {
        static std::map<uint32, Probe> probes;
        return probes;
    }

    inline void Snapshot(Player* bot)
    {
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        Probe p;
        auto const it = Probes().find(bot->GetGUIDLow());
        if (it != Probes().end()) p = it->second;
        else { p.started = WorldTimer::getMSTime(); p.x = bot->GetPositionX(); p.y = bot->GetPositionY(); p.taken = bot->botDamageTaken; }
        Creature* boss = bot->GetMap()->GetCreature(p.boss);
        auto hazards = ai->GetAiObjectContext()->GetValue<std::list<ai::HazardPosition>>("hazards")->Get();
        bool unsafe = false;
        for (auto const& h : hazards)
        {
            float dx = bot->GetPositionX() - h.first.getX();
            float dy = bot->GetPositionY() - h.first.getY();
            if (dx * dx + dy * dy < h.second * h.second) unsafe = true;
        }
        uint64 casts = 0;
        for (auto const& count : bot->botSpellCounts) casts += count.second;
        Unit* target = bot->GetVictim();
        sLog.outError("[MECHCHECK-OUTPUT] ms=%u guid=%u dealt=%llu casts=%llu target=%u moving=%u",
            WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), static_cast<unsigned long long>(bot->botDamageDealt - p.dealt),
            static_cast<unsigned long long>(casts - p.casts), target ? target->GetEntry() : 0, uint32(bot->IsMoving()));
        Spell* cast = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        Spell* enemyCast = boss ? boss->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
        if (boss)
        {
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
            sLog.outError("[BOSS-SCENE-STATE] ms=%u observer=%u entry=%u alive=%u hp=%.2f combat=%u bossCast=%u",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), boss->GetEntry(), uint32(boss->IsAlive()),
                boss->GetHealthPercent(), uint32(boss->IsInCombat()), enemyCast ? enemyCast->m_spellInfo->Id : 0);
            float const dx = bot->GetPositionX() - boss->GetPositionX(), dy = bot->GetPositionY() - boss->GetPositionY(), dz = bot->GetPositionZ() - boss->GetPositionZ();
            sLog.outError("[MECHCHECK-CAST] ms=%u guid=%u distance=%.2f los=%u members=%u bossCast=%u",
                WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), std::sqrt(dx * dx + dy * dy + dz * dz),
                uint32(boss->IsWithinLOSInMap(bot)), bot->GetGroup() ? bot->GetGroup()->GetMembersCount() : 1,
                enemyCast ? enemyCast->m_spellInfo->Id : 0);
        }
        sLog.outError("[MECHCHECK] ms=%u guid=%u map=%u inst=%u alive=%u hp=%.1f xy=%.2f,%.2f moved=%.2f damage=%llu combat=%u cast=%u motion=%u hazards=%u unsafe=%u boss=%u bossCast=%u",
            WorldTimer::getMSTime() - p.started, bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(), uint32(bot->IsAlive()), bot->GetHealthPercent(),
            bot->GetPositionX(), bot->GetPositionY(), std::hypot(bot->GetPositionX() - p.x, bot->GetPositionY() - p.y),
            static_cast<unsigned long long>(bot->botDamageTaken - p.taken), uint32(bot->IsInCombat()), cast ? cast->m_spellInfo->Id : 0,
            uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()), uint32(hazards.size()), uint32(unsafe), boss ? boss->GetEntry() : 0,
            enemyCast ? enemyCast->m_spellInfo->Id : 0);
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
            if (boss) boss->ForcedDespawn();
            Probes().erase(it);
        }
        bot->CombatStop(true);
        bot->RemoveAurasDueToSpell(33666); // cleanup only: do not leak this probe's slow into the next case
        bot->RemoveAurasDueToSpell(38795);
        bot->InterruptNonMeleeSpells(false);
        bot->GetMotionMaster()->Clear(false, true);
        bot->GetMotionMaster()->MoveIdle();
    }

    inline std::string Stage(std::vector<Player*> const& members, uint32 map, Difficulty difficulty, float x, float y, float z)
    {
        if (members.size() != 5 || (map != 555 && map != 556) || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            return "mechanic stage requires exactly five members and map555/556";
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
        for (Player* member : members) { Cleanup(member); member->RemoveFromGroup(); }
        Player* leader = members.front();
        Group* group = new Group();
        bool ok = group->AddLeaderInvite(leader);
        if (ok) { group->RemoveInvite(leader); ok = group->Create(leader->GetObjectGuid(), leader->GetName()); }
        if (!ok) { delete group; return "mechanic five-member group creation failed"; }
        sObjectMgr.AddGroup(group);
        for (size_t i = 1; i < members.size(); ++i)
            if (!group->AddMember(members[i]->GetObjectGuid(), members[i]->GetName())) return "mechanic group AddMember failed; no teleport";
        group->SetDifficulty(difficulty);
        for (Player* member : members)
        {
            member->SetDifficulty(difficulty);
            member->GetPlayerbotAI()->Unmount();
            member->SetHealth(member->GetMaxHealth());
            member->SetPower(POWER_MANA, member->GetMaxPower(POWER_MANA));
            if (!member->TeleportTo(map, x, y, z, 0)) return "mechanic stage teleport refused by core; no entry bypass";
        }
        sLog.outError("[MECHCHECK-PARTY] map=%u difficulty=%u members=5 xyz=%.2f,%.2f,%.2f", map, uint32(difficulty), x, y, z);
        return "mechanic five-member stage pending real teleport acknowledgments";
    }

    inline std::string Handle(Player* bot, std::vector<std::string> const& args)
    {
        std::string const mode = args[2];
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
            bot->GetPlayerbotAI()->ChangeStrategy("+stay,+passive,-follow,-dungeon,-dungeon route", BotState::BOT_STATE_NON_COMBAT);
            bot->GetPlayerbotAI()->ChangeStrategy("+stay,+passive,-follow,-dungeon,-dungeon route", BotState::BOT_STATE_COMBAT);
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
            auto root = Probes().find(bot->GetGUIDLow());
            if (root == Probes().end() || !bot->GetGroup() || bot->GetGroup()->GetMembersCount() != 5)
                return "boss scene stop/reset requires its tracked five-member party";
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
                    return "boss scene reset requires five alive members here; no silent fixture resurrection";
                members.push_back({member, p->second});
            }
            if (members.size() != 5) return "boss scene stop/reset needs five actual members";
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
            sLog.outError("[BOSS-SCENE-RESET] leader=%u members=5 reset=%u resurrected=0", bot->GetGUIDLow(), uint32(mode == "resetgroup"));
            return mode == "resetgroup" ? "boss scene reset ready after teleport acknowledgments" : "boss scene party stopped";
        }
        if (mode == "room" || mode == "gather")
        {
            if ((bot->GetMapId() != 555 && bot->GetMapId() != 556) || !bot->GetGroup() || bot->GetGroup()->GetMembersCount() != 5)
                return "mechanic room requires a real five-member group in555/556";
            std::vector<Player*> members;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(bot) || member->IsBeingTeleported()
                    || !member->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(member) || member->GetPlayerbotAI()->HasRealPlayerMaster())
                    return "mechanic room rejects incomplete/non-public/dead/transitioning roster";
                members.push_back(member);
            }
            if (members.size() != 5) return "mechanic room needs all five actual members in the instance";
            for (auto const& ref : bot->GetMap()->GetPlayers())
                if (ref.getSource() && !ref.getSource()->GetPlayerbotAI()) return "mechanic room refuses instance with a human";
            if (mode == "room")
            {
                // Controlled single-mechanic geometry scene, NOT the full encounter:
                // remove unrelated DB spawns temporarily, never award kill credit.
                std::list<Unit*> units;
                MaNGOS::AnyUnitInObjectRangeCheck check(bot, 100.0f);
                MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
                Cell::VisitAllObjects(bot, searcher, 100.0f);
                uint32 count = 0;
                for (Unit* unit : units)
                    if (unit && unit->IsCreature() && static_cast<Creature*>(unit)->GetDbGuid())
                    { static_cast<Creature*>(unit)->ForcedDespawn(); ++count; }
                sLog.outError("[MECHCHECK-ROOM] map=%u inst=%u members=5 isolatedDbSpawns=%u", bot->GetMapId(), bot->GetInstanceId(), count);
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
            TEMPSPAWN_TIMED_DESPAWN, fullBoss ? 180000 : 45000);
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
