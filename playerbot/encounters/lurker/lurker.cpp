#include "playerbot/encounters/lurker/lurker.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "Maps/GridMap.h"
#include "Spells/SpellAuras.h"
#include <cmath>
#include "playerbot/playerbot.h"
#include <mutex>
#include <iterator>
#include <limits>
#include <tuple>
#include "AI/ScriptDevAI/include/sc_grid_searchers.h"

namespace ai::lurker
{
    unsigned GuardianRoute(Unit* target)
    {
        if (!target || target->GetEntry() != 21873 || target->GetMapId() != MapId
            || target->GetSpawnerGuid().GetEntry() != Boss) return 0;
        unsigned const path = target->GetMotionMaster()->GetPathId();
        return path < 3 ? path + 1 : 0;
    }

    bool SubmergedPost(Player* bot, Post& post, Creature*& boss)
    {
        return bot->GetMapId() == MapId && encountergroup::LurkerPost(bot, post, boss)
            && boss && boss->HasAura(28819);
    }

    // The summon script removes player immunity at waypoint 6. MotionMaster
    // retains the route ID when the waypoint generator is cleared there.
    Creature* AddFocus(Player* bot, Creature* boss, Post post, std::function<bool(Creature*)> const& admit)
    {
        CreatureList nearby;
        GetCreatureListWithEntryInGrid(nearby, boss, {21873, 21865}, 75.0f);
        Creature* best = nullptr;
        std::tuple<unsigned, float, ObjectGuid> score;
        for (Creature* add : nearby)
        {
            if (add->GetSpawnerGuid() != boss->GetObjectGuid() || !add->IsAlive() || !add->IsInCombat()
                || add->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE_TO_PLAYER) || !bot->CanAttack(add)) continue;
            if (post.pickup)
            {
                if (GuardianRoute(add) == post.pickup && admit(add)) return add;
                continue;
            }
            unsigned const path = add->GetMotionMaster()->GetPathId();
            bool const local = add->GetEntry() == 21865 && post.OnIsland()
                && path / 2 == post.Island();
            // All seats on one island use the same health/GUID ordering.
            auto const rank = std::make_tuple(local ? 0u : 1u,
                local ? add->GetHealthPercent() : bot->GetDistance(add), add->GetObjectGuid());
            if ((!best || rank < score) && admit(add)) { best = add; score = rank; }
        }
        return best;
    }

    Unit* DamageFocus(PlayerbotAI* ai, bool melee, std::function<Unit*()> const& priority, bool& submerged)
    {
        Player* bot = ai->GetBot();
        submerged = false;
        Post post{};
        Creature* boss = nullptr;
        if (bot->GetMapId() != MapId || !encountergroup::LurkerPost(bot, post, boss))
            return nullptr;
        submerged = boss->HasAura(28819);
        if (!submerged && !post.OnIsland()) return nullptr;
        Unit* target = priority();
        if (!target)
        {
            float const range = melee ? 0.f : partypos::RangedRotationRange(bot, 30.f);
            target = AddFocus(bot, boss, post, [&](Creature* add)
            {
                if (!submerged && (add->GetEntry() != 21865
                    || add->GetMotionMaster()->GetPathId() / 2 != post.Island())) return false;
                if (melee ? add->GetEntry() != 21873
                          : !(bot->GetDistance(add, true, DIST_CALC_COMBAT_REACH) <= range
                              && bot->IsWithinLOSInMap(add, true))) return false;
                return PossibleAttackTargetsValue::AllowsDamageTarget(add, bot)
                    && !AttackAction::WaitingForTankThreat(ai, bot, add);
            });
        }
        return target;
    }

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
            {74,-383,-19.791f,74,-386}, {54,-456,-19.793f,57,-455}, {14,-456,-19.793f,15,-453},
            {74,-383,-19.791f,74,-386}, {59,-458,-19.793f,57,-455}, {9,-458,-19.793f,9,-455},
            {76,-383,-19.722f,74,-386}, {64,-458,-19.793f,66,-455}, {12,-457,-19.793f,9,-455},
            {64,-379,-19.722f,62,-377}, {55,-458,-19.793f,57,-455}, {12,-457,-19.793f,9,-455},
            {72,-383,-19.791f,71,-385}, {62,-458,-19.793f,66,-455}, {7,-459,-19.793f,7,-455},
            {66,-382,-19.722f,64,-384}, {54,-459,-19.793f,57,-455}, {11,-459,-19.793f,9,-455},
            // Inner ring. Two tank healers cover the west and north, one the east.
            {23,-405,-19.577f,26,-407}, {30,-399,-19.566f,32,-402}, {50,-433,-19.357f,47,-430},
            {23,-405,-19.577f,26,-407}, {30,-399,-19.566f,32,-402}, {50,-433,-19.357f,47,-430},
            {55,-427,-19.098f,47,-430} // dry rear bank nearest the 320.77 degree rear axis
        };
        constexpr uint32 Pool = 184956, LurkerEvent = 5;
        constexpr unsigned rear = std::size(stations) - 1;
        constexpr unsigned mobile = std::size(stations);

        // Initial aggro goes to the closest player. Keep melee behind the
        // tank until the boss engages, then release them to normal melee.
        unsigned StagingPost(Post post) { return post.home == mobile ? FirstRing : post.home; }

        bool SpoutApproaching(Creature* boss, Player* bot, Station const& site, Station const& edge)
        {
            // SpoutTurning rotates 5 degrees every 200 ms. Allow 3.6 s
            // to reach deep water and 0.8 s to clear the trailing edge.
            Aura const* left = boss->GetAura(37429, EFFECT_INDEX_0);
            Aura const* turn = left ? left : boss->GetAura(37430, EFFECT_INDEX_0);
            auto threatened = [&](float angle)
            {
                float delta = std::remainder(angle - boss->GetOrientation(), 2.0f * M_PI_F);
                // Direction is chosen only when the initial cast completes.
                if (!turn) return std::abs(delta) <= M_PI_F / 3.0f;
                if (!left) delta = -delta;
                return delta >= -M_PI_F / 9.0f && delta <= M_PI_F / 2.0f;
            };
            return threatened(boss->GetAngle(bot)) || threatened(boss->GetAngle(site.x, site.y))
                || threatened(boss->GetAngle(edge.waterX, edge.waterY));
        }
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

    void PreferMeleeTank(std::vector<encountergroup::ReadyMember>& roster)
    {
        // Preserve an explicit raid assignment. Only the planning copy changes.
        std::map<unsigned, unsigned> melee;
        for (auto const& r : roster)
        {
            if (r.member.tank && r.mainTank) return;
            if (!r.member.tank && encountergroup::GruulInnerRole(r)) ++melee[r.subgroup];
        }
        encountergroup::ReadyMember* best = nullptr;
        for (auto& r : roster)
            if (r.member.tank && melee[r.subgroup] && (!best || melee[r.subgroup] > melee[best->subgroup]))
                best = &r;
        if (best) best->mainTank = true;
    }

    Layout Assign(Player* requester, std::vector<encountergroup::ReadyMember> const& roster, unsigned mainTank)
    {
        Layout layout;
        std::map<unsigned, unsigned> hunters, party;
        std::vector<unsigned> tanks, healers;
        std::map<unsigned, std::vector<unsigned>> ranged;
        for (auto const& r : roster)
        {
            unsigned const id = r.member.guid;
            Player* member = requester->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, id));
            if (!member || (!r.human && !member->IsAlive())) return {};
            party[id] = r.subgroup;
            if (r.member.classId == CLASS_HUNTER) ++hunters[r.subgroup];
            if (id == mainTank) layout[id] = {0, 3};
            else if (r.member.tank) tanks.push_back(id);
            else if (r.member.healer) healers.push_back(id);
            else if (r.human ? !encountergroup::GruulInnerRole(r) : member->GetPlayerbotAI()->IsRanged(member))
                ranged[r.subgroup].push_back(id);
            else layout[id] = {mobile,0};
        }
        // The hunter tank stays in melee on the inner ring, within 30 yards
        // of island 1. Only submerge sends it to guardian route 1.
        auto hunterCount = [&](unsigned id) { return hunters[party[id]]; };
        std::stable_sort(tanks.begin(), tanks.end(), [&](unsigned a, unsigned b) { return hunterCount(a)>hunterCount(b); });
        for (unsigned i = 0; i < tanks.size(); ++i)
            layout[tanks[i]] = i == 0 ? Post{FirstRing+5,1} : i == 1 ? Post{FirstRing+4,2} : Post{mobile,0};

        // Keep the hunter party's healer and ranged together. Reserve the
        // other two platforms for the largest remaining ranged parties.
        std::array<unsigned,3> seats{FirstIsland, FirstIsland+1, FirstIsland+2};
        unsigned ring = FirstRing;
        unsigned const hunterParty = tanks.empty() ? party[mainTank] : party[tanks.front()];
        std::stable_sort(healers.begin(), healers.end(), [&](unsigned a, unsigned b) {
            return (party[a]==hunterParty) > (party[b]==hunterParty);
        });
        unsigned const outside = healers.size()>3 ? std::min(3u,unsigned(healers.size()-3)) : 0;
        unsigned placed = 0;
        for (unsigned id : healers)
        {
            if (placed < outside)
            {
                unsigned const island = (1 + placed++) % 3;
                layout[id] = {seats[island],0};
                seats[island] += 3;
            }
            else layout[id] = {ring < FirstRing+4 ? ring++ : FirstRing,0};
        }
        auto place = [&](unsigned id, unsigned island)
        {
            if (seats[island] >= FirstRing)
                island = unsigned(std::min_element(seats.begin(), seats.end()) - seats.begin());
            if (seats[island] >= FirstRing) { layout[id] = {FirstRing,0}; return; }
            layout[id] = {seats[island],0};
            seats[island] += 3;
        };
        // Keep each full ranged party together, even if an earlier party
        // left a couple of free seats. Only fill spare seats after that.
        for (unsigned id : ranged[hunterParty]) place(id,1);
        ranged.erase(hunterParty);
        unsigned nextIsland = 0;
        while (!ranged.empty())
        {
            auto group = std::max_element(ranged.begin(),ranged.end(),[](auto const& a, auto const& b) {
                return a.second.size() < b.second.size();
            });
            unsigned const island = nextIsland == 0 ? 0 : nextIsland == 1 ? 2 :
                unsigned(std::min_element(seats.begin(), seats.end()) - seats.begin());
            ++nextIsland;
            for (unsigned id : group->second) place(id,island);
            ranged.erase(group);
        }
        // Human roles still own their guardians, but only bots stage at a post.
        return layout;
    }

    bool AtPost(Player* bot, Post post)
    {
        auto const& s = stations[StagingPost(post)];
        return partypos::ReachedPoint2d(bot,s.x,s.y,botmove::MoveOptions{}.tolerance);
    }

    namespace
    {
        struct Gear { ObjectGuid main, off; uint32 nextCast; };
        std::mutex gearLock;
        std::map<ObjectGuid,Gear> gear;
        // Map 548 requires 430 for the cast itself. The area skill (300)
        // is only consulted later when reeling in the fish.
        constexpr uint32 pole = 6367, lure = 6533;
        constexpr uint16 castSkill = 430, poleBonus = 20, lureBonus = 100;

        Item* Supply(Player* bot, uint32 entry)
        {
            if (Item* item=bot->GetItemByEntry(entry)) return item;
            ItemPosCountVec dest;
            if (bot->CanStoreNewItem(NULL_BAG,NULL_SLOT,dest,entry,1)!=EQUIP_ERR_OK) return nullptr;
            return bot->StoreNewItem(dest,entry,true);
        }

        Item* Hand(Player* bot, uint8 slot)
        {
            return bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        }

        void Equip(Player* bot, Item* item, uint8 slot)
        {
            if (item && !item->IsEquipped())
                bot->SwapItem(item->GetPos(), uint16(INVENTORY_SLOT_BAG_0 << 8) | slot);
        }
    }

    bool HasFishingGear(Player const* bot)
    {
        std::lock_guard<std::mutex> lock(gearLock);
        return gear.count(bot->GetObjectGuid()) != 0;
    }

    void RestoreWeapons(Player* bot)
    {
        Gear old;
        {
            std::lock_guard<std::mutex> lock(gearLock);
            auto it=gear.find(bot->GetObjectGuid());
            if (it==gear.end()) return;
            old=it->second;
        }
        if (WorldObject* channel=bot->GetChannelObject(); channel && channel->GetEntry()==35591)
            bot->InterruptSpell(CURRENT_CHANNELED_SPELL);
        Item* main=bot->GetItemByGuid(old.main);
        if (!main) return;
        Equip(bot,main,EQUIPMENT_SLOT_MAINHAND);
        if (Hand(bot,EQUIPMENT_SLOT_MAINHAND)!=main) return;
        if (old.off)
        {
            Item* off=bot->GetItemByGuid(old.off);
            Equip(bot,off,EQUIPMENT_SLOT_OFFHAND);
            if (!off || Hand(bot,EQUIPMENT_SLOT_OFFHAND)!=off) return;
        }
        std::lock_guard<std::mutex> lock(gearLock);
        gear.erase(bot->GetObjectGuid());
    }

    unsigned FishingSpell(Player* bot, Post post)
    {
        // Tanks stay armed. Only inner-ring bots with sufficient skill can fish.
        if (post.pickup || post.OnIsland() || bot->GetSkillValuePure(SKILL_FISHING)+poleBonus+lureBonus<castSkill)
            return 0;
        for (uint32 id : {33095u,18248u,7732u,7731u,7620u})
            if (bot->HasSpell(id)) return id;
        return 0;
    }

    bool Fish(Player* bot, Post post)
    {
        uint32 const spell = FishingSpell(bot,post);
        if (!spell || !AtPost(bot,post) || bot->IsInWater()) return false;
        auto* instance=dynamic_cast<ScriptedInstance*>(bot->GetInstanceData());
        GameObject* pool=instance ? instance->GetSingleGameObjectFromStorage(Pool,true) : nullptr;
        if (!pool || !pool->IsSpawned()) return false;
        if (GameObject* bobber=bot->GetGameObject(spell))
        {
            if (bobber->GetEntry()==35591 && bobber->GetOwnerGuid()==bot->GetObjectGuid()
                && bobber->GetLootState()==GO_READY)
            {
                WorldPacket use(CMSG_GAMEOBJ_USE,8);
                use << bobber->GetObjectGuid();
                bot->GetSession()->HandleGameObjectUseOpcode(use);
                if (bot->GetLootGuid())
                {
                    WorldPacket close(CMSG_LOOT_RELEASE,8);
                    close << bot->GetLootGuid();
                    bot->GetSession()->HandleLootReleaseOpcode(close);
                }
            }
            return true;
        }
        if (bot->IsNonMeleeSpellCasted(false)) return true;
        Item* main=Hand(bot,EQUIPMENT_SLOT_MAINHAND);
        if (!main) return false;
        if (main->GetEntry()!=pole)
        {
            Item* rod=Supply(bot,pole);
            if (!rod) return false;
            Item* off=Hand(bot,EQUIPMENT_SLOT_OFFHAND);
            Gear old{main->GetObjectGuid(),off ? off->GetObjectGuid() : ObjectGuid(),0};
            Equip(bot,rod,EQUIPMENT_SLOT_MAINHAND);
            if (Hand(bot,EQUIPMENT_SLOT_MAINHAND)!=rod) return false;
            std::lock_guard<std::mutex> lock(gearLock);
            gear.emplace(bot->GetObjectGuid(),old);
            return true;
        }
        if (bot->IsMoving()) {bot->GetPlayerbotAI()->StopMoving();return true;}
        {
            std::lock_guard<std::mutex> lock(gearLock);
            auto it=gear.find(bot->GetObjectGuid());
            if (it==gear.end()) return false;
            uint32 const now=WorldTimer::getMSTime();
            if (it->second.nextCast && int32(now-it->second.nextCast)<0) return true;
            it->second.nextCast=now+1500;
        }
        if (bot->GetSkillValue(SKILL_FISHING)<castSkill)
        {
            if (main->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT)) return false;
            Item* bait=Supply(bot,lure);
            if (!bait || bot->CanUseItem(bait)!=EQUIP_ERR_OK) return false;
            SpellCastTargets targets;
            targets.setItemTarget(main);
            bot->CastItemUseSpell(bait,targets,0,0);
            return true;
        }
        bot->SetFacingToObject(pool);
        bot->CastSpell(bot,spell,TRIGGERED_NONE);
        return true;
    }

    bool Move(Player* bot, Post post, Creature* boss)
    {
        bool const submerged = boss && boss->HasAura(28819);
        bool const spout = boss && (boss->HasAura(37429) || boss->HasAura(37430)
            || (boss->GetCurrentSpell(CURRENT_GENERIC_SPELL)
                && boss->GetCurrentSpell(CURRENT_GENERIC_SPELL)->m_spellInfo->Id == 37431));
        if (!boss) post.home = StagingPost(post);
        if (post.home == mobile && !submerged) post.home = rear;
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
        bool const pickup = submerged && post.pickup && !post.returnToWater;
        if (pickup && !bot->IsInWater() && bot->GetVictim() && bot->GetVictim()->GetEntry() == 21873)
        {
            botmove::StopOwned(bot,MovementOwner::BossMechanic);
            return false;
        }
        unsigned const home = post.home;
        auto const& site = stations[pickup ? post.pickup : home];
        MotionMaster::MovementScope owner(*bot->GetMotionMaster(), MovementOwner::BossMechanic);
        constexpr unsigned exits[] = {13,5,9};
        // Keep the main tank in front of the boss in deep water. From
        // here Whirl still leaves the bear in melee range. On submerge
        // the same bear leaves the water to intercept the west guardian.
        bool const waterTank = boss && (!submerged || post.returnToWater) && post.pickup == 3;
        auto const& edge = post.OnIsland() ? stations[exits[post.Island()]] : site;
        if (waterTank || (spout && SpoutApproaching(boss, bot, site, edge)))
        {
            if (bot->GetPlayerbotAI()->IsJumping()) return true;
            // Platform centers (paired ambusher endpoints) bear 48.15,
            // 233.38 and 295.53 degrees. Face into the widest gap at
            // 140.77 degrees from (38.4567, -417.324).
            // 12.46 yd from center + 10.4 knockback + default 1 yd
            // arrival tolerance stays inside the bear's 24.53 yd reach.
            float const waterX = waterTank ? 28.806f : edge.waterX;
            float const waterY = waterTank ? -409.443f : edge.waterY;
            if (bot->IsInWater() && bot->IsInHighLiquid() && bot->HasMovementFlag(MOVEFLAG_SWIMMING)
                && (!waterTank || partypos::ReachedPoint2d(bot,waterX,waterY,botmove::MoveOptions{}.tolerance)))
            {
                botmove::Hold(bot,MovementOwner::BossMechanic);
                return false;
            }
            float floor = INVALID_HEIGHT;
            float const level = bot->GetTerrain()->GetWaterLevel(waterX,waterY,edge.z,&floor);
            if (level <= INVALID_HEIGHT || floor <= INVALID_HEIGHT || level-floor <= bot->GetCollisionHeight()) return false;
            bot->InterruptNonMeleeSpells(false);
            return botmove::MoveTo(bot,waterX,waterY,level-bot->GetSwimDepthForWaterDepth(level-floor));
        }
        // Clear water before holding a post. A knockback can strand the
        // swimmer under the lip of a platform even inside the XY tolerance.
        if (bot->IsInWater() || bot->HasMovementFlag(MOVEFLAG_SWIMMING))
        {
            if (bot->GetPlayerbotAI()->IsJumping()) return true;
            botmove::Reserve(bot,MovementOwner::BossMechanic);
            if (!bot->movespline->Finalized()) return true;
            auto approach = [&](float x, float y, float z)
            {
                // A projected route can end back at the swimmer. Do not accept
                // a stationary spline or let a ground recovery step replace it.
                float const before = std::hypot(x-bot->GetPositionX(),y-bot->GetPositionY());
                return encounterposition::MoveToPoint(bot, {x,y,z}, [&](Movement::PointsArray const& path)
                {
                    return !path.empty() && std::hypot(x-path.back().x,y-path.back().y) < before;
                }, nullptr, botmove::MoveOptions{}.tolerance, false, nullptr,
                    spread::RouteEnd::Exact, nullptr, false);
            };
            auto climb = [&](Station const& bank)
            {
                if (partypos::ReachedPoint2d(bot,bank.x,bank.y,botmove::MoveOptions{}.tolerance)) return false;
                if (post.OnIsland() ? approach(bank.x,bank.y,bank.z) : botmove::MoveTo(bot,bank.x,bank.y,bank.z))
                    return true;
                // A full jump can clear the edge and land beyond the
                // chosen lip. Dry ground is the goal of this step.
                return botmove::JumpTo(bot,bank.x,bank.y,bank.z,false,
                    [bot](WorldPosition const& landing, std::vector<WorldPosition> const&)
                    {
                        float bed = INVALID_HEIGHT;
                        float const water = bot->GetTerrain()->GetWaterLevel(landing.getX(),landing.getY(),landing.getZ(),&bed);
                        return (water <= INVALID_HEIGHT || landing.getZ() >= water)
                            && partypos::SafeFromHazards(bot,landing.getX(),landing.getY());
                    });
            };
            if (climb(edge) || (&edge != &site && climb(site))) return true;
            // A second shoreline on the same island, or the closest inner
            // bank after a knockback. Never change the assigned combat post.
            unsigned alternate = mobile;
            float best = std::numeric_limits<float>::max();
            Station const* nearest = &edge;
            for (unsigned i = 0; i < mobile; ++i)
            {
                Post const other{i,0};
                if (other.OnIsland() != post.OnIsland() || (post.OnIsland() && other.Island()!=post.Island())) continue;
                auto const& bank = stations[i];
                float const distance = bot->GetDistance2d(bank.x,bank.y);
                if (distance < bot->GetDistance2d(nearest->x,nearest->y)) nearest = &bank;
                if (&bank == &edge || &bank == &site || partypos::ReachedPoint2d(bot,bank.x,bank.y,botmove::MoveOptions{}.tolerance)) continue;
                if (distance < best) { best = distance; alternate = i; }
            }
            if (alternate != mobile && climb(stations[alternate])) return true;
            if (!post.OnIsland()) return false;

            // Whirl can leave a caster beyond a single jump on the far side
            // of the platform. Approach the near lip from the swimmer's side.
            float const dx = bot->GetPositionX()-nearest->x, dy = bot->GetPositionY()-nearest->y;
            float const distance = std::hypot(dx,dy);
            // A swimmer pinned under the lip also needs space to jump.
            constexpr float takeoff = 4.0f;
            float const x = distance > 0 ? nearest->x + dx * takeoff / distance : edge.waterX;
            float const y = distance > 0 ? nearest->y + dy * takeoff / distance : edge.waterY;
            if (partypos::ReachedPoint2d(bot,x,y,botmove::MoveOptions{}.tolerance)) return false;
            float bed = INVALID_HEIGHT;
            float const water = bot->GetTerrain()->GetWaterLevel(x,y,nearest->z,&bed);
            if (water > INVALID_HEIGHT && bed > INVALID_HEIGHT && water-bed > bot->GetCollisionHeight()
                && approach(x,y,water-bot->GetSwimDepthForWaterDepth(water-bed))) return true;

            // Missing water polygons cannot authorize a straight swim. Let
            // JumpAction validate a shorter landing that advances to this bank.
            if (distance <= takeoff) return false;
            return botmove::JumpTo(bot,nearest->x,nearest->y,nearest->z,false,
                [bot,nearest,distance](WorldPosition const& landing, std::vector<WorldPosition> const&)
                {
                    return std::hypot(landing.getX()-nearest->x,landing.getY()-nearest->y)
                            + botmove::MoveOptions{}.tolerance < distance
                        && partypos::SafeFromHazards(bot,landing.getX(),landing.getY());
                });
        }
        if (partypos::ReachedPoint2d(bot,site.x,site.y,botmove::MoveOptions{}.tolerance))
        {
            botmove::Hold(bot,MovementOwner::BossMechanic);
            return false;
        }
        // A caster waiting for range must not start a lower-priority chase
        // while finishing a cast or while the shared route planner is busy.
        botmove::Reserve(bot,MovementOwner::BossMechanic);
        if (bot->IsNonMeleeSpellCasted(false) && !bot->IsInHighLiquid()) return false;
        return botmove::MoveTo(bot,site.x,site.y,site.z);
    }
}
