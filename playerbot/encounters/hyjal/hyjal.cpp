#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/playerbot.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/BotMovement.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/AttackAction.h"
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
        constexpr Post Road{4985.50f, -1715.35f, 1336.68f};
        constexpr Post Inside{4987.83f, -1717.23f, 1335.89f};
        constexpr Post Rear{4999.50f, -1726.65f, 1331.30f};
        // Both points see the road and each other, behind the same gate post.
        constexpr Post Corner{4999.89f, -1710.26f, 1334.57f};
        constexpr Post Cover{5011.51f, -1709.66f, 1334.84f};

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
            return partypos::ReachedPoint2d(bot, point.x, point.y, 1.5f);
        }

        bool Move(PlayerbotAI* ai, Post const& point)
        {
            Player* bot = ai->GetBot();
            if (ai->IsJumping() || !ai->CanMove() || bot->IsNonMeleeSpellCasted(false)) return false;
            MotionMaster::MovementScope scope(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
            botmove::Reserve(bot, MovementOwner::BossMechanic);
            return botmove::MoveTo(bot, point.x, point.y, point.z);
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

    bool ReadyToClear(Player* bot, Unit* enemy)
    {
        if (!enemy->IsInCombat() || !bot->GetPlayerbotAI() || PlayerbotAI::IsTank(bot)) return false;
        // Share only the roster estimate. Recheck each victim on every admission,
        // including a new arrival or a mob that has been healed since the last cast.
        struct Budget { Map* map; uint32 group, tick; unsigned health; };
        static thread_local Budget budget{};
        Map* map = bot->GetMap();
        uint32 const group = bot->GetGroup()->GetId(), tick = map->GetCurrentMSTime();
        if (budget.map != map || budget.group != group || budget.tick != tick)
            budget = {map, group, tick, encountercombat::waves::ClearHealth(bot)};
        // A full wave budget took several seconds even with all casters alive.
        // Start with half. Credit one HP per spare threat point up to the
        // original roster cap, never a future tank swing or another mob's lead.
        unsigned const hp = enemy->GetHealth();
        if (!hp || hp >= enemy->GetMaxHealth() || hp > budget.health) return false;
        unsigned const base = budget.health / 2;
        return AttackAction::HasTankThreatRoom(bot, enemy, hp > base ? hp - base : 0);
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
        if (!wave || wave > 8) { post = {}; return false; }
        bool const second = map->GetInstanceData()->GetData(TYPE_WINTERCHILL) == DONE;
        unsigned const serial = wave + (second ? 9 : 0);
        if (post.instance != bot->GetInstanceId() || post.wave != serial)
            post = {bot->GetInstanceId(), serial, false, false};

        // SpawnWave lists necromancers/banshees in these waves only.
        bool const caster = second ? wave >= 3 : wave == 4 || wave == 5 || wave >= 7;
        bool const tank = PlayerbotAI::IsTank(bot);
        bool const collector = tank && bot->getClass() == CLASS_PALADIN;
        if (collector && !post.field)
        {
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
        Post const& dest = caster ? (tank ? Corner : Cover) : (tank ? Inside : Rear);
        if (!partypos::ReachedPoint2d(bot, dest.x, dest.y, post.arrived ? 3.f : 1.5f))
            return Move(ai, dest);
        post.arrived = true;
        botmove::Hold(bot, MovementOwner::BossMechanic);
        if (bot->getClass() == CLASS_MAGE && !bot->IsNonMeleeSpellCasted(false) && SlowMage(bot) == bot)
        {
            auto adds = Approaching(bot);
            if (!adds.empty() && encountercombat::TryBlizzardSlow(ai, adds, Road.x, Road.y, Road.z, true))
                return true;
        }
        return false;
    }
}
