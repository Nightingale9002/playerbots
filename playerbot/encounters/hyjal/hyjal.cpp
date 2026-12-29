#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/playerbot.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/BotMovement.h"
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
        constexpr Post Road{4985.50f, -1715.35f, 1336.68f};
        constexpr Post Inside{4987.83f, -1717.23f, 1335.89f};
        constexpr Post Rear{4995.61f, -1723.51f, 1332.86f};
        // Both points see the road and each other, behind the same gate post.
        constexpr Post Corner{4999.89f, -1710.26f, 1334.57f};
        constexpr Post Cover{5005.51f, -1709.66f, 1333.31f};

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

        bool SlowMage(Player* bot)
        {
            if (bot->getClass() != CLASS_MAGE || !encountercombat::HasImprovedBlizzard(bot)) return false;
            for (GroupReference* it = bot->GetGroup()->GetFirstMember(); it; it = it->next())
            {
                Player* p = it->getSource();
                if (p && p->GetGUIDLow() < bot->GetGUIDLow() && p->getClass() == CLASS_MAGE
                    && p->IsAlive() && p->IsInWorld() && p->IsInMap(bot) && p->GetPlayerbotAI()
                    && p->IsWithinDist3d(Road.x, Road.y, Road.z, 35.f)
                    && encountercombat::HasImprovedBlizzard(p)) return false;
            }
            return true;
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

        bool const front = tank || (ai->IsMelee(bot) && !PlayerbotAI::IsHeal(bot));
        Post const& dest = caster ? (front ? Corner : Cover) : (front ? Inside : Rear);
        if (!post.arrived)
        {
            if (!At(bot, dest)) return Move(ai, dest);
            post.arrived = true;
        }
        // Once gathered, leave melee, rescue and triage free to follow actual targets.
        if (!bot->IsInCombat())
        {
            if (!At(bot, dest)) return Move(ai, dest);
            botmove::Hold(bot, MovementOwner::BossMechanic);
        }
        if (SlowMage(bot) && !bot->IsNonMeleeSpellCasted(false))
        {
            auto adds = Approaching(bot);
            if (!adds.empty() && encountercombat::TryBlizzardSlow(ai, adds, Road.x, Road.y, Road.z, true))
                return true;
        }
        return false;
    }
}
