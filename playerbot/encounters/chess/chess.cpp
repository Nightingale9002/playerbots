#include "chess.h"
#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/BotMovement.h"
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
    enum Role { OpeningPawn, Bishop, Queen, Rook, Knight, Pawn };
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
    };

    // Our unattended pawns never move. Open both files shared by the
    // bishops and rooks. Spawn positions keep the order stable after a move.
    float SpawnDistance(Creature* a, Creature* b)
    {
        float x, y, z, bx, by, bz;
        a->GetRespawnCoord(x, y, z);
        b->GetRespawnCoord(bx, by, bz);
        return std::hypot(x - bx, y - by);
    }

    Army OpeningPawns(Army const& friends)
    {
        Army pawns, result;
        for (Creature* c : friends)
            if (Profile(c) && Profile(c)->role == Pawn)
                pawns.push_back(c);
        if (pawns.empty()) return result;
        for (Creature* c : friends)
            if (Profile(c) && Profile(c)->role == Knight)
                result.push_back(*std::min_element(pawns.begin(), pawns.end(), [c](Creature* a, Creature* b) {
                    return SpawnDistance(c, a) < SpawnDistance(c, b);
                }));
        return result;
    }

    void Join(Player* bot, Army const& friends, Creature* king)
    {
        if (!Available(bot))
            return;

        // Rank only waiting bots against unclaimed pieces. After each successful
        // possession both lists shrink, so walking bots retain their assignment.
        size_t rank = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* p = ref->getSource())
                if (p->GetGUIDLow() < bot->GetGUIDLow() && p->IsInWorld() && p->GetMap() == bot->GetMap()
                    && p->GetPlayerbotAI() && Available(p)
                    && p->IsWithinDistInMap(king, 80.0f))
                    ++rank;

        Army free;
        for (Creature* c : friends)
            if (Profile(c) && !c->HasCharmer() && !c->HasAura(Control) && c->HasFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_GOSSIP))
                free.push_back(c);
        if (rank >= free.size())
            return;
        auto const opening = OpeningPawns(friends);
        auto order = [&](Creature* c) {
            Role role = std::find(opening.begin(), opening.end(), c) != opening.end() ? OpeningPawn : Profile(c)->role;
            return std::make_pair(role, c->GetGUIDLow());
        };
        std::sort(free.begin(), free.end(), [&](Creature* a, Creature* b) {
            return order(a) < order(b);
        });
        Creature* piece = free[rank];
        if (!bot->IsWithinDistInMap(piece, INTERACTION_DISTANCE))
        {
            // Reuse a valid route, replan when the piece moves or the path ends.
            if (bot->GetPlayerbotAI()->CanMove())
                encounterposition::MoveToPoint(bot, {piece->GetPositionX(), piece->GetPositionY(), piece->GetPositionZ()},
                    {}, piece, INTERACTION_DISTANCE - 1.0f, false, nullptr, spread::RouteEnd::Advance, piece);
            return;
        }
        if (!botmove::Stop(bot)) return;
        if (bot->IsShapeShifted() && !bot->CanInteractNow(piece))
            bot->GetPlayerbotAI()->RemoveShapeshift();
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
        auto const* move = sSpellTemplate.LookupEntry<SpellEntry>(profile.move);
        auto const* range = move ? sSpellRangeStore.LookupEntry(move->rangeIndex) : nullptr;
        if (!range) return;
        float const radius = GetSpellMaxRange(range);
        GetCreatureListWithEntryInGrid(squares, piece, {NPC_SQUARE_BLACK, NPC_SQUARE_WHITE}, radius);
        float const distance = piece->GetDistance(goal);
        squares.remove_if([&](Creature* square) {
            return square->HasAura(Occupied) || square->GetDistance(goal) >= distance
                || !piece->IsWithinDistInMap(square, radius);
        });
        squares.sort([goal](Creature* a, Creature* b) { return a->GetDistance(goal) < b->GetDistance(goal); });
        for (Creature* square : squares)
            if (Cast(piece, profile.move, square))
                return;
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
    if (!instance || instance->GetData(TYPE_CHESS) != IN_PROGRESS)
        return false;

    // All members of a mixed raid share the same side against Medivh.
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
        Join(bot, friends, king);
    return true;
}
}
