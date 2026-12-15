#include "chess.h"
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/BotMovementPrimitives.h"
#include "playerbot/EncounterStateStore.h"
#include "AI/ScriptDevAI/include/sc_common.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/karazhan/karazhan.h"
#include "Entities/GossipDef.h"

namespace ai::chess
{
namespace
{
    constexpr uint32 Control = 30019, RecentlyPlayed = 30529, Facing = 30284;
    constexpr uint32 Occupied = 39400, MoveCooldown = 30543;
    enum Role { Bishop, Queen, Rook, Knight, Pawn };
    struct Piece
    {
        uint32 entry;
        Role role;
        uint32 move, primary, secondary;
    };

    // Player action-bar spells, including direct heals rather than NPC target selectors.
    constexpr Piece pieces[] = {
        {NPC_HUMAN_CLERIC, Bishop, 37152, 37455, 37459},
        {NPC_ORC_NECROLYTE, Bishop, 37152, 37456, 37461},
        {NPC_HUMAN_CONJURER, Queen, 37148, 37462, 37465},
        {NPC_ORC_WARLOCK, Queen, 37148, 37463, 37469},
        {NPC_CONJURED_WATER_ELEMENTAL, Rook, 37151, 37427, 37432},
        {NPC_SUMMONED_DAEMON, Rook, 37151, 37428, 37434},
        {NPC_HUMAN_CHARGER, Knight, 37144, 37453, 37498},
        {NPC_ORC_WOLF, Knight, 37144, 37454, 37502},
        {NPC_HUMAN_FOOTMAN, Pawn, 37146, 37406, 37414},
        {NPC_ORC_GRUNT, Pawn, 37146, 37413, 37416}
    };

    Piece const* Profile(Creature* unit)
    {
        for (auto const& piece : pieces)
            if (piece.entry == unit->GetEntry())
                return &piece;
        return nullptr; // both kings belong to players
    }

    using Army = std::vector<Creature*>;
    Creature* Leader(Army const& army, uint32 entry)
    {
        for (Creature* c : army)
            if (c->GetEntry() == entry)
                return c;
        return nullptr;
    }

    Army Living(instance_karazhan* instance, Map* map, uint32 faction)
    {
        GuidList guids;
        instance->GetChessPiecesByFaction(guids, faction);
        Army result;
        for (ObjectGuid guid : guids)
            if (Creature* c = map->GetCreature(guid))
                if (c->IsAlive() && c->IsInWorld())
                    result.push_back(c);
        return result;
    }

    bool Available(Player* p)
    {
        return p->IsAlive() && !p->IsBeingTeleported() && !p->HasCharm() && !p->HasCharmer()
            && !p->HasAura(RecentlyPlayed) && !p->IsInCombat() && !p->isRealPlayer();
    }

    struct Turn
    {
        uint32 last = 0;
        ObjectGuid approaching;
    };

    void Join(Player* bot, Army const& friends, Creature* king, Turn& turn)
    {
        if (!Available(bot))
            return;

        // Rank only waiting bots against unclaimed pieces. After each successful
        // possession both lists shrink, so walking bots retain their assignment.
        size_t rank = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* p = ref->getSource())
                if (p->GetGUIDLow() < bot->GetGUIDLow() && p->IsInWorld() && p->GetMap() == bot->GetMap()
                    && p->GetTeam() == bot->GetTeam() && p->GetPlayerbotAI() && Available(p)
                    && p->IsWithinDistInMap(king, 80.0f))
                    ++rank;

        Army free;
        for (Creature* c : friends)
            if (Profile(c) && !c->HasCharmer() && !c->HasAura(Control) && c->HasFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP))
                free.push_back(c);
        if (rank >= free.size())
            return;
        std::sort(free.begin(), free.end(), [](Creature* a, Creature* b) {
            return std::make_pair(Profile(a)->role, a->GetGUIDLow()) < std::make_pair(Profile(b)->role, b->GetGUIDLow());
        });
        Creature* piece = free[rank];
        if (!bot->IsWithinDistInMap(piece, INTERACTION_DISTANCE))
        {
            if ((turn.approaching != piece->GetObjectGuid() || bot->IsStopped()) && bot->GetPlayerbotAI()->CanMove())
            {
                botmove::Stop(bot);
                botmove::MovePointTo(bot, piece->GetPositionX(), piece->GetPositionY(), piece->GetPositionZ());
                turn.approaching = piece->GetObjectGuid();
            }
            return;
        }
        turn.approaching.Clear();
        botmove::Stop(bot);
        if (!bot->GetNPCIfCanInteractWith(piece->GetObjectGuid(), UNIT_NPC_FLAG_GOSSIP))
            return;
        PlayerMenu* menu = bot->GetPlayerMenu();
        menu->ClearMenus();
        if (sScriptDevAIMgr.OnGossipHello(bot, piece) && menu->GetGossipMenu().MenuItemCount()
            && menu->GossipOptionSender(0) == GOSSIP_SENDER_MAIN && menu->GossipOptionAction(0) == GOSSIP_ACTION_INFO_DEF + 1)
            sScriptDevAIMgr.OnGossipSelect(bot, piece, menu->GossipOptionSender(0), menu->GossipOptionAction(0), nullptr);
    }

    bool Cast(Creature* piece, uint32 spell, Creature* target = nullptr)
    {
        return piece->HasSpell(spell) && piece->IsSpellReady(spell)
            && piece->CastSpell(target, spell, TRIGGERED_NONE) == SPELL_CAST_OK;
    }

    void Advance(Creature* piece, Piece const& profile, Creature* goal)
    {
        if (piece->HasAura(MoveCooldown) || !piece->IsSpellReady(profile.move))
            return;
        CreatureList squares;
        float radius = profile.role == Queen || profile.role == Knight ? 15.0f : 10.0f;
        GetCreatureListWithEntryInGrid(squares, piece, {NPC_SQUARE_BLACK, NPC_SQUARE_WHITE}, radius);
        Creature* best = nullptr;
        float distance = piece->GetDistance(goal);
        for (Creature* square : squares)
        {
            if (square->HasAura(Occupied))
                continue;
            float d = square->GetDistance(goal);
            if (d < distance)
            {
                distance = d;
                best = square;
            }
        }
        if (best)
            Cast(piece, profile.move, best);
    }

    void Play(Creature* piece, Piece const& profile, Army const& friends, Creature* king, Creature* target)
    {
        if (piece->IsNonMeleeSpellCasted(false) || !piece->IsStopped())
            return;
        if (profile.role == Bishop)
        {
            Creature* patient = nullptr;
            for (Creature* ally : friends)
                if (ally->GetHealthPercent() < 100 && piece->IsWithinDistInMap(ally, 25.0f)
                    && (!patient || ally == king || (patient != king && ally->GetHealthPercent() < patient->GetHealthPercent())))
                    patient = ally;
            if (patient && Cast(piece, profile.primary, patient))
                return;
        }

        float range = profile.role == Queen ? 25.0f : profile.role == Bishop ? 18.0f : profile.role == Rook ? 9.0f : 8.0f;
        // Keep advancing on the opposing leader even when another piece is in range.
        if (!piece->IsWithinDistInMap(target, range))
        {
            Advance(piece, profile, target);
            return;
        }
        if (profile.role != Rook && !piece->HasInArc(target, M_PI_F / 12))
        {
            Cast(piece, Facing, target);
            return;
        }
        if (profile.role == Queen)
        {
            if (!piece->IsWithinDistInMap(target, 20.0f) || !Cast(piece, profile.primary, target))
                Cast(piece, profile.secondary, target);
        }
        else if (profile.role == Bishop || !Cast(piece, profile.primary))
            Cast(piece, profile.secondary);
    }
}

bool Tick(PlayerbotAI* ai)
{
    Player* bot = ai->GetBot();
    if (bot->isRealPlayer() || !bot->GetGroup() || !bot->IsAlive() || bot->IsBeingTeleported() || bot->HasCharmer())
        return false;
    auto* instance = dynamic_cast<instance_karazhan*>(bot->GetMap()->GetInstanceData());
    if (!instance || instance->GetData(TYPE_CHESS) != IN_PROGRESS || instance->GetPlayerTeam() != bot->GetTeam())
        return false;

    // The instance owns the board side. Gossip also requires the player's team to match.
    bool const alliance = instance->GetPlayerTeam() == ALLIANCE;
    if (!alliance && instance->GetPlayerTeam() != HORDE)
        return false;
    Army friends = Living(instance, bot->GetMap(), alliance ? FACTION_ID_CHESS_ALLIANCE : FACTION_ID_CHESS_HORDE);
    Creature* king = Leader(friends, alliance ? NPC_KING_LLANE : NPC_WARCHIEF_BLACKHAND);
    if (!king || !bot->IsWithinDistInMap(king, 80.0f))
        return false;
    Creature* piece = nullptr;
    if (bot->HasCharm())
    {
        for (Creature* c : friends)
            if (c->HasCharmer(bot->GetObjectGuid()) && bot->HasCharm(c->GetObjectGuid()))
                piece = c;
        if (!piece || !Profile(piece))
            return false;
    }
    else if (bot->IsInCombat())
        return false;

    static encounterstate::Store<Turn> turns;
    uint32 now = WorldTimer::getMSTime();
    auto turn = turns.Get({reinterpret_cast<std::uintptr_t>(bot->GetMap()), bot->GetInstanceId(), bot->GetGUIDLow()}, now);
    if (turn->last && now - turn->last < 1000)
        return true;
    turn->last = now;
    Army enemies = Living(instance, bot->GetMap(), alliance ? FACTION_ID_CHESS_HORDE : FACTION_ID_CHESS_ALLIANCE);
    Creature* target = Leader(enemies, alliance ? NPC_WARCHIEF_BLACKHAND : NPC_KING_LLANE);
    if (!target)
        return true;
    if (piece)
        Play(piece, *Profile(piece), friends, king, target);
    else
        Join(bot, friends, king, *turn);
    return true;
}
}
