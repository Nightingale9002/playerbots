#include "playerbot/encounters/lurker/lurker.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "Maps/GridMap.h"
#include <iterator>
#include <limits>

namespace ai::lurker
{
    namespace
    {
        struct Station { float x, y, z, waterX, waterY; };
        // Map 548. Keep the shore and deep-water exit together. Heights are
        // measured floors, never the bottom of the adjacent water volume.
        constexpr Station stations[] = {
            {22,-417,-19.798f,25,-416}, // main tank
            // Guardians at waypoint 6, path 0/1/2
            {63,-433,-19.275f,66,-435}, {40,-389,-19.229f,41,-386}, {10,-427,-19.749f,7,-427},
            // Outer platforms in rounds, nearest seats first. Ambusher paths 0/1, 2/3, 4/5.
            {65,-381,-19.722f,64,-384}, {54,-456,-19.793f,57,-455}, {14,-456,-19.793f,15,-453},
            {74,-383,-19.791f,74,-386}, {59,-458,-19.793f,58,-455}, {9,-458,-19.793f,9,-455},
            {78,-383,-19.722f,81,-385}, {64,-458,-19.793f,66,-455}, {3,-457,-19.793f,3,-454},
            // Inner ring. Healers cover the three platforms from the ring.
            {48,-393,-18.901f,50,-389}, {50,-433,-19.357f,47,-430}, {20,-409,-19.843f,25,-409},
            {30,-399,-19.566f,32,-402}, {55,-427,-19.098f,51,-425}, {23,-405,-19.577f,26,-407},
            {40,-398,-19.387f,38,-402}, {26,-402,-19.444f,28,-405}, {33,-396,-19.370f,33,-401},
            {65,-421,-19.438f,69,-419}, {65,-417,-19.435f,69,-417}
        };
        // serpent_shrine.h has global enumerators shared with other raid headers.
        constexpr uint32 Pool = 184956, LurkerEvent = 5;
        constexpr unsigned mobile = std::size(stations);
        constexpr float arrival = 0.75f;
    }

    bool AtPool(Player* player)
    {
        if (player->GetMapId() != MapId) return false;
        auto* instance = dynamic_cast<ScriptedInstance*>(player->GetInstanceData());
        if (!instance) return false;
        uint32 const state = instance->GetData(LurkerEvent);
        if (state != NOT_STARTED && state != FAIL) return false;
        GameObject* pool = instance->GetSingleGameObjectFromStorage(Pool, true);
        if (!pool || !pool->IsSpawned() || !player->IsWithinDistInMap(pool, 35.0f)) return false;
        Creature* selected = player->GetMap()->GetCreature(player->GetSelectionGuid());
        return !selected || !partypos::IsBossLike(selected);
    }

    bool Ended(Player* member)
    {
        auto* instance = member->GetInstanceData();
        return !instance || instance->GetData(LurkerEvent) != IN_PROGRESS;
    }

    Layout Assign(Player* requester, std::vector<encountergroup::ReadyMember> const& roster, unsigned mainTank)
    {
        Layout layout;
        unsigned tank = 1, outer = 4, ring = 13;
        std::vector<unsigned> ranged, melee;
        for (auto const& r : roster)
        {
            unsigned const id = r.member.guid;
            Player* member = requester->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, id));
            if (!member || !member->IsAlive()) return {};
            if (id == mainTank) layout[id] = {0, 3};
            else if (r.member.tank && tank <= 2) { layout[id] = {tank,tank}; ++tank; }
            else if (r.member.healer && ring < std::size(stations)) layout[id] = {ring++,0};
            else if (r.human ? (r.member.classId == CLASS_MAGE || r.member.classId == CLASS_WARLOCK
                || r.member.classId == CLASS_HUNTER || r.member.classId == CLASS_PRIEST
                || ((r.member.classId == CLASS_DRUID || r.member.classId == CLASS_SHAMAN) && r.talents[0] > r.talents[1]))
                : member->GetPlayerbotAI()->IsRanged(member)) ranged.push_back(id);
            else melee.push_back(id);
        }
        for (unsigned id : ranged)
        {
            if (outer < 13) layout[id] = {outer++,0};
            else if (ring < std::size(stations)) layout[id] = {ring++,0};
            else melee.push_back(id);
        }
        // Melee normally use the shared melee position. Their water escape
        // starts at the closest verified shore, not a distant reserved post.
        for (unsigned id : melee) layout[id] = {mobile,0};
        for (auto const& item : layout)
        {
            if (item.second.home == mobile) continue;
            auto const& s = stations[item.second.home];
            Player* member = requester->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER,item.first));
            encountergroup::AnnouncePreparationPoint(requester, member, s.x,s.y,s.z);
        }
        return layout;
    }

    bool Fixed(Post post) { return post.home != mobile; }

    bool AtPost(Player* bot, Post post)
    {
        if (!Fixed(post)) return false;
        auto const& s = stations[post.home];
        return partypos::ReachedPoint2d(bot,s.x,s.y,arrival);
    }

    bool Move(Player* bot, Post post, Creature* boss)
    {
        bool const submerged = boss && boss->HasAura(28819);
        bool const spout = boss && (boss->HasAura(37429) || boss->HasAura(37430)
            || (boss->GetCurrentSpell(CURRENT_GENERIC_SPELL)
                && boss->GetCurrentSpell(CURRENT_GENERIC_SPELL)->m_spellInfo->Id == 37431));
        if (post.home == mobile)
        {
            if (!spout && !bot->HasMovementFlag(MOVEFLAG_SWIMMING)) return false;
            float best = std::numeric_limits<float>::max();
            for (unsigned i = 0; i < mobile; ++i)
            {
                float const distance = bot->GetDistance2d(stations[i].x, stations[i].y);
                if (distance < best) { best = distance; post.home = i; }
            }
        }
        bool const pickup = submerged && post.pickup;
        if (pickup && bot->GetVictim() && bot->GetVictim()->GetEntry() == 21873)
        {
            botmove::StopOwned(bot,MovementOwner::BossMechanic);
            return false;
        }
        auto const& site = stations[pickup ? post.pickup : post.home];
        MotionMaster::MovementScope owner(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
        if (spout)
        {
            if (bot->IsInWater() && bot->IsInHighLiquid() && bot->HasMovementFlag(MOVEFLAG_SWIMMING))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return false;
            }
            float floor = INVALID_HEIGHT;
            float const level = bot->GetTerrain()->GetWaterLevel(site.waterX,site.waterY,site.z,&floor);
            if (level <= INVALID_HEIGHT || floor <= INVALID_HEIGHT || level-floor <= bot->GetCollisionHeight()) return false;
            bot->InterruptNonMeleeSpells(false);
            return botmove::MoveTo(bot,site.waterX,site.waterY,level-bot->GetSwimDepthForWaterDepth(level-floor),{false,arrival});
        }
        if (partypos::ReachedPoint2d(bot,site.x,site.y,arrival))
        {
            botmove::Hold(bot,MovementOwner::BossMechanic);
            return false;
        }
        if (bot->IsNonMeleeSpellCasted(false)) return false;
        return botmove::MoveTo(bot,site.x,site.y,site.z,{false,arrival});
    }
}
