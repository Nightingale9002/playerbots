#include "playerbot/EncounterPositioning.h"
// Migrated from playerbot/AkilzonTactics.h (file-architecture move only).
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/BotMovement.h"
#include "playerbot/WorldPosition.h"

#include <cstring>
#include <tuple>

namespace ai::akilzon {
bool GauntletRaidReady(Player*, float, float, float, float, bool tanks = true, bool opening = false);
bool GauntletPatrolClear(Player*, std::vector<pullback::Point> const&, bool openingCarrierRoute = false);
bool GauntletPairPulled(Player*, size_t);
namespace {
    struct GauntletFrame {
        Player* bot = nullptr;
        uint32 tick = 0, instance = 0, group = 0, stage = 0;
        bool valid = false, patrolLoaded = false;
        std::list<Unit*> patrols;
    };
    thread_local GauntletFrame gauntletFrame;
    constexpr float CampX = 225.0f, CampY = 1351.0f, CampZ = 49.72111f;
    constexpr float TankCampZ = 48.82993698f;
    constexpr float CampReadyRange = 10.0f;
    constexpr float RoadEntranceX = 225.0f, RoadEntranceY = 1502.0f, RoadEntranceZ = 26.86f;
    constexpr float TankHeadStart = 4.0f;
    struct GauntletRampPoint { float x, y, z; };
    // The known native ramp from the wall corner into the camp. Giving the
    // lead these successive points keeps the climb on the walkable strip;
    // native-follow followers no longer cut the camp lip and stall behind it.
    constexpr GauntletRampPoint GauntletCampRamp[] = {
        {219.76008606f, 1378.07287598f, 46.55988312f},
        {220.52017212f, 1374.14575195f, 48.50544357f},
        {221.28025818f, 1370.21862793f, 48.50f},
        {222.04034424f, 1366.29150391f, 46.06641769f},
        {222.80043030f, 1362.36437988f, 47.13642120f},
        {223.56051636f, 1358.43725586f, 49.10284424f},
        {224.32061768f, 1354.51013184f, 49.40f},
    };
    int GauntletRampIndex(Player* bot)
    {
        if (!bot) return int(sizeof(GauntletCampRamp) / sizeof(GauntletCampRamp[0]));
        for (size_t i = 0; i < sizeof(GauntletCampRamp) / sizeof(GauntletCampRamp[0]); ++i)
            if (bot->GetPositionY() > GauntletCampRamp[i].y + 0.5f) return int(i);
        return int(sizeof(GauntletCampRamp) / sizeof(GauntletCampRamp[0]));
    }
    constexpr float WallX = 219.0f, WallY = 1382.0f, WallZ = 44.62169f;
    constexpr float RaidX = 232.0f, RaidY = 1339.0f, RaidZ = 47.8f;
    constexpr float RaidSlotRadius = 1.5f;
    constexpr float LateRaidX = 230.0f, LateRaidY = 1350.0f;
    constexpr float TempestHoldX = 246.36396f, TempestHoldY = 1374.46392f, TempestHoldZ = 49.32013f;
    constexpr float FourthStageX = 264.0f, FourthStageY = 1355.0f, FourthStageZ = 50.87458f;
    constexpr float TempestStageX = 273.0f, TempestStageY = 1351.0f, TempestStageZ = 49.405f;

    bool EligibleGauntletTank(Player* member, Player* bot)
    {
        return member && !member->IsGameMaster() && member->IsAlive() && member->IsInWorld()
            && member->IsInMap(bot) && !member->IsBeingTeleported() && PlayerbotAI::IsTank(member);
    }

    bool GauntletSnapTargetToNavmesh(Player* bot, float& x, float& y, float& z)
    {
        if (!bot || !bot->IsInWorld()) return false;
        using Key = std::tuple<uint32, uint32, float, float, float>;
        static thread_local std::map<Key, std::array<float, 3>> cache;
        Key const key{bot->GetMapId(), bot->GetInstanceId(), x, y, z};
        if (auto const it = cache.find(key); it != cache.end())
        {
            x = it->second[0]; y = it->second[1]; z = it->second[2];
            return true;
        }
        // TerrainOK only grounds against ADT height. Project the fixed road
        // seats to the native navmesh so PathFinder can actually finish on them.
        WorldPosition target(bot->GetMapId(), x, y, z);
        if (!target.ClosestCorrectPoint(5.0f, 5.0f, bot->GetInstanceId()))
            return false;
        x = target.getX(); y = target.getY(); z = target.getZ();
        cache.emplace(key, std::array<float, 3>{x, y, z});
        return true;
    }

    bool HumanProtectionPaladin(Player* tank)
    {
        return tank && tank->getClass() == CLASS_PALADIN && tank->isRealPlayer();
    }

    bool CampRouteOpen(Player* lead, GauntletProgress const& progress)
    {
        return lead && (lead->isRealPlayer() ? progress.firstPairsEngaged : progress.followersReleased);
    }

    bool GauntletCanRide(Player* bot)
    {
        if (!bot) return false;
        // A bear tank walks only when it is the sole/lead tank that has no one
        // else to carry the pull. When another tank leads, the bear rides with
        // the party and dismounts at camp like everyone else.
        return !(bot->getClass() == CLASS_DRUID && PlayerbotAI::IsTank(bot) && GauntletTank(bot) == bot);
    }

    bool AtOpeningBackline(Player* member)
    {
        return !PlayerbotAI::IsTank(member)
            && member->GetDistance(RaidX, RaidY, RaidZ, DIST_CALC_NONE) <= 3.0f * 3.0f;
    }

    bool GauntletBacklinePoint(Player* bot, bool late, partypos::Slot& out)
    {
        size_t index = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource())
                if (!PlayerbotAI::IsTank(member) && member->GetGUIDLow() < bot->GetGUIDLow()) ++index;
        float const angle = float(index % 8) * 0.78539816f;
        out.x = (late ? LateRaidX : RaidX) + RaidSlotRadius * std::cos(angle);
        out.y = (late ? LateRaidY : RaidY) + RaidSlotRadius * std::sin(angle);
        out.z = late ? 47.56617f : RaidZ;
        if (!partypos::TerrainOK(bot->GetMap(), out.z, out.x, out.y, out.z, false)) return false;
        (void)GauntletSnapTargetToNavmesh(bot, out.x, out.y, out.z);
        return true;
    }

    struct GauntletFinalTanks { Player* tempest; Player* fourth; };

    GauntletFinalTanks FinalTanks(Player* lead, Player* puller)
    {
        if (lead && lead->getClass() == CLASS_PALADIN) return {lead, puller};
        return {puller, lead};
    }
}
void GauntletBeginFrame(Player*) { gauntletFrame = {}; }


bool GauntletActive(Player* bot) {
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

Player* GauntletTank(Player* bot) {
        Player* best = nullptr;
        if (!bot || !bot->GetGroup()) return best;
        ObjectGuid const mainTank = bot->GetGroup()->GetMainTankGuid();
        auto priority = [](Player* tank)
        {
            switch (tank->getClass())
            {
                case CLASS_PALADIN: return HumanProtectionPaladin(tank) ? 0 : 1;
                case CLASS_WARRIOR: return 2;
                case CLASS_DRUID: return 3;
                default: return 4;
            }
        };
        auto isMarkedPaladin = [&](Player* tank)
        { return tank->getClass() == CLASS_PALADIN && mainTank == tank->GetObjectGuid(); };
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!EligibleGauntletTank(member, bot)) continue;
            if (!best || priority(member) < priority(best)
                || (priority(member) == priority(best) && (isMarkedPaladin(member)
                    || (!isMarkedPaladin(best) && member->GetGUIDLow() < best->GetGUIDLow()))))
                best = member;
        }
        return best;
    }

std::set<Unit*> GauntletEnemies(Player* bot) {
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

Player* GauntletPullTank(Player* bot) {
        Player* collector = GauntletTank(bot);
        Player* puller = nullptr;
        if (!collector) return nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member != collector && EligibleGauntletTank(member, bot)
                && (!puller || member->GetGUIDLow() < puller->GetGUIDLow())) puller = member;
        }
        return puller ? puller : collector;
    }

bool GauntletSpawnDead(Player* bot, uint32 guid) {
        // An unloaded grid is not a kill. A live respawn overrides its old timer.
        if (Creature* creature = bot->GetMap()->GetCreature(guid)) return !creature->IsAlive();
        return bot->GetMap()->GetPersistentState()->GetCreatureRespawnTime(guid) > time(nullptr);
    }

bool GauntletFinished(Player* bot) {
        return GauntletSpawnDead(bot, GauntletTempest);
    }

GauntletProgress& GauntletMemory(Player* bot) {
        static thread_local std::map<uint64, GauntletProgress> progress;
        return progress[(uint64(bot->GetInstanceId()) << 32) | bot->GetGroup()->GetId()];
    }

bool GauntletOnFoot(Player* lead) {
        if (!lead) return true;
        if (lead->IsMounted()) return false;
        for (CurrentSpellTypes slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL,
                CURRENT_MELEE_SPELL, CURRENT_AUTOREPEAT_SPELL})
        {
            Spell* cast = lead->GetCurrentSpell(slot);
            if (!cast || !cast->m_spellInfo) continue;
            for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (cast->m_spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOUNTED) return false;
        }
        if (lead->isRealPlayer()) return true;
        auto& progress = GauntletMemory(lead);
        uint32 const guid = lead->GetGUIDLow();
        if (progress.rideArrived.count(guid)) return true;
        if (!progress.mountingAttempted.count(guid))
            return lead->IsInCombat() || !GauntletCanRide(lead);
        return progress.mountingResolved.count(guid);
    }

bool GauntletPreparingWithLeader(Player* bot) {
        if (!bot || bot->GetMapId() != 568 || !bot->GetGroup() || !bot->IsInWorld() || bot->IsInCombat()
            || bot->GetDistance(RoadEntranceX, RoadEntranceY, RoadEntranceZ, DIST_CALC_NONE) > 45.0f * 45.0f)
            return false;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_AKILZON_GAUNTLET) != NOT_STARTED
            || instance->GetData(TYPE_AKILZON) != NOT_STARTED) return false;
        Player* leader = bot->GetMap()->GetPlayer(bot->GetGroup()->GetLeaderGuid());
        return leader && leader->isRealPlayer() && !leader->IsGameMaster() && leader->IsAlive()
            && leader->IsMounted() && leader->IsInMap(bot) && !leader->IsBeingTeleported();
    }

void GauntletMountResolved(Player* bot) {
        GauntletMemory(bot).mountingResolved.insert(bot->GetGUIDLow());
    }

GauntletRide GauntletRideOf(Player* bot) {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup()) return GauntletRide::None;
        auto& progress = GauntletMemory(bot);
        // Target admission asks this repeatedly; reuse the decision's stage
        // snapshot rather than reread all four opening spawns for each target.
        uint32 const stage = GauntletStage(bot);
        if (stage != 1 && stage != 3) return GauntletRide::None;
        if (progress.rideArrived.count(bot->GetGUIDLow())) return GauntletRide::Arrived;
        Player* lead = GauntletTank(bot);
        // Bot followers now travel the same ramp point sequence as the lead.
        // Keep them in the ride until they personally reach the camp radius;
        // releasing on the lead's arrival would make them stop on the ramp.
        if (lead && lead != bot && !lead->isRealPlayer() && !bot->isRealPlayer())
        {
            if (GauntletOnFoot(lead) && progress.rideArrived.count(lead->GetGUIDLow())
                && (bot->GetDistance(CampX, CampY, CampZ, DIST_CALC_NONE)
                    <= CampReadyRange * CampReadyRange || AtOpeningBackline(bot)))
            {
                progress.rideArrived.insert(bot->GetGUIDLow());
                return GauntletRide::Arrived;
            }
            return GauntletRide::Riding;
        }
        float const tolerance = botmove::MoveOptions{}.tolerance;
        partypos::Slot destination;
        destination.x = CampX; destination.y = CampY; destination.z = CampZ;
        if (!bot->isRealPlayer() && PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot))
        {
            float const near = RaidSlotRadius + tolerance;
            if (std::abs(bot->GetPositionX() - RaidX) > near || std::abs(bot->GetPositionY() - RaidY) > near
                || !GauntletBacklinePoint(bot, false, destination)) return GauntletRide::Riding;
        }
        if (bot->GetDistance(destination.x, destination.y, destination.z, DIST_CALC_NONE) <= tolerance * tolerance)
            if (Player* lead = GauntletTank(bot); bot == lead || CampRouteOpen(lead, progress))
                progress.rideArrived.insert(bot->GetGUIDLow());
        return progress.rideArrived.count(bot->GetGUIDLow()) ? GauntletRide::Arrived : GauntletRide::Riding;
    }

static bool GauntletOpeningRoute(Player* bot) {
        if (GauntletRideOf(bot) != GauntletRide::Riding) return false;
        Player* lead = GauntletTank(bot);
        return lead && (bot == lead || CampRouteOpen(lead, GauntletMemory(bot)));
    }

    bool GauntletWantsMount(Player* bot) {
        if (!bot || bot->isRealPlayer() || !GauntletCanRide(bot)) return false;
        if (GauntletPreparingWithLeader(bot)) return true;
        Player* lead = GauntletTank(bot);
        bool const simpleFollower = bot != lead && lead && !lead->isRealPlayer() && !bot->isRealPlayer();
        if (GauntletRideOf(bot) != GauntletRide::Riding) return false;
        if (lead != bot && GauntletOnFoot(lead))
        {
            if (!simpleFollower) return false;
            // Keep closing the gap at riding speed until the lead is in heal range.
            if (PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot)
                && bot->IsWithinDistInMap(lead, 40.0f)) return false;
        }
        auto& progress = GauntletMemory(bot);
        if (bot->IsMounted())
        {
            progress.mountingResolved.insert(bot->GetGUIDLow());
            return true;
        }
        return !progress.mountingResolved.count(bot->GetGUIDLow());
    }

bool GauntletCampOpening(Player* bot) {
        return bot && bot->getClass() == CLASS_PALADIN && GauntletRideOf(bot) == GauntletRide::Arrived && bot == GauntletTank(bot)
            && !GauntletMemory(bot).campConsecrated;
    }

bool GauntletCampCombatReady(Player* bot, Player* lead) {
        return bot == lead || (lead && GauntletOnFoot(lead)
            && (lead->isRealPlayer() || GauntletMemory(bot).rideArrived.count(lead->GetGUIDLow())));
    }

bool GauntletTravelHeld(Player* bot) {
        auto const ride = GauntletRideOf(bot);
        return ride == GauntletRide::Riding
            || (ride == GauntletRide::Arrived && (bot->IsMounted()
                || !GauntletCampCombatReady(bot, GauntletTank(bot))));
    }

void GauntletCampConsecrated(Player* bot) {
        if (GauntletCampOpening(bot)) GauntletMemory(bot).campConsecrated = true;
    }

bool GauntletRideSlot(Player* bot, partypos::Slot& out) {
        if (GauntletRideOf(bot) != GauntletRide::Riding) return false;
        Player* lead = GauntletTank(bot);
        if (!lead) return false;
        auto& progress = GauntletMemory(bot);
        out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, lead);
        if (bot == lead && !lead->isRealPlayer() && !progress.rallyReleased)
        {
            progress.rallyY = lead->GetPositionY();
            progress.rallyReleased = true;
        }
        out.x = lead->GetPositionX(); out.y = lead->GetPositionY() + 2.0f; out.z = lead->GetPositionZ();
        bool fixedTarget = false;
        if (bot == lead || CampRouteOpen(lead, progress))
        {
            if (bot->GetPositionY() <= 1379.0f
                || bot->GetDistance(WallX, WallY, WallZ, DIST_CALC_NONE) <= 1.0f)
                progress.wallPassed.insert(bot->GetGUIDLow());
            bool const corner = !progress.wallPassed.count(bot->GetGUIDLow());
            bool const following = bot != lead && !lead->isRealPlayer()
                && !progress.rideArrived.count(lead->GetGUIDLow());
            // Before the wall keep the trailing position computed above.
            if (following && lead->GetPositionY() > WallY + 0.5f)
                return partypos::TerrainOK(bot->GetMap(), out.z, out.x, out.y, out.z, false);
            if (corner)
            {
                out.x = WallX; out.y = WallY; out.z = WallZ;
            }
            else if (!lead->isRealPlayer())
            {
                int const leaderNext = GauntletRampIndex(lead);
                int const botNext = GauntletRampIndex(bot);
                int const target = following ? std::min(leaderNext - 1, botNext) : botNext;
                if (target < 0)
                {
                    out.x = WallX; out.y = WallY; out.z = WallZ;
                }
                else if (target < int(sizeof(GauntletCampRamp) / sizeof(GauntletCampRamp[0])))
                {
                    out.x = GauntletCampRamp[target].x;
                    out.y = GauntletCampRamp[target].y;
                    out.z = GauntletCampRamp[target].z;
                }
                else if (!bot->isRealPlayer() && PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot))
                    return GauntletBacklinePoint(bot, false, out);
                else
                {
                    out.x = CampX; out.y = CampY; out.z = TankCampZ;
                }
            }
            else
            {
                if (!bot->isRealPlayer() && PlayerbotAI::IsHeal(bot) && !PlayerbotAI::IsTank(bot))
                    return GauntletBacklinePoint(bot, false, out);
                out.x = CampX; out.y = CampY; out.z = CampZ;
            }
            fixedTarget = true;
        }
        if (!partypos::TerrainOK(bot->GetMap(), out.z, out.x, out.y, out.z, false)) return false;
        if (fixedTarget)
            (void)GauntletSnapTargetToNavmesh(bot, out.x, out.y, out.z);
        return true;
    }

uint32 ComputeGauntletStage(Player* bot) {
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != 568 || !bot->GetGroup()) return 0;
        auto& progress = GauntletMemory(bot);
        Player* lead = GauntletActive(bot) ? GauntletTank(bot) : nullptr;
        if (!lead)
        { progress = {}; return 0; }
        bool openingDead = true;
        for (size_t i = 0; i < 2; ++i)
            for (uint32 guid : {GauntletWalkers[i], GauntletProtectors[i]})
                openingDead &= GauntletSpawnDead(bot, guid);
        if (!openingDead)
        {
            progress.released = progress.finalReleased = false;
            if (lead->isRealPlayer() && !progress.firstPairsEngaged)
                progress.firstPairsEngaged = GauntletPairPulled(bot, 0) && GauntletPairPulled(bot, 1);
            if (!lead->isRealPlayer() && progress.rallyReleased && !progress.followersReleased
                && (lead->GetPositionY() <= progress.rallyY - TankHeadStart || lead->GetPositionY() <= CampY))
                progress.followersReleased = true;
            return 1;
        }
        progress.firstPairsEngaged = progress.rallyReleased = progress.followersReleased = true;
        if (!progress.released)
        {
            if (!GauntletEnemies(bot).empty() || !GauntletRaidReady(bot, CampX, CampY, CampZ, CampReadyRange, true, true)) return 3;
            progress.released = true;
        }
        // The second tank pulls the third pair back to camp.
        if (!GauntletSpawnDead(bot, GauntletWalkers[2]) || !GauntletSpawnDead(bot, GauntletProtectors[2])) return 4;
        if (progress.finalReleased) return 6;
        if (!GauntletEnemies(bot).empty()) return 4;
        // Dispatch both tanks together; later reinforcements cannot recall them.
        auto const final = FinalTanks(lead, GauntletPullTank(bot));
        if ((final.fourth == final.tempest || final.fourth->isRealPlayer()
                || final.fourth->GetDistance(FourthStageX, FourthStageY, FourthStageZ, DIST_CALC_NONE) <= 9.0f)
            && (final.tempest->isRealPlayer()
                || final.tempest->GetDistance(TempestStageX, TempestStageY, TempestStageZ, DIST_CALC_NONE) <= 9.0f)
            && GauntletRaidReady(bot, LateRaidX, LateRaidY, 49.4f, 10.0f, false)
            && GauntletPatrolClear(bot, {{FourthStageX, FourthStageY, FourthStageZ}, {284.044f, 1372.32f, 49.405f}})
            && GauntletPatrolClear(bot, {{TempestStageX, TempestStageY, TempestStageZ}, {301.1223f, 1385.5999f, 57.75306f}}))
        { progress.finalReleased = true; return 6; }
        return 5;
    }

uint32 GauntletStage(Player* bot) {
        if (!bot || !bot->GetGroup() || bot->GetMapId() != 568) return 0;
        auto& f = gauntletFrame;
        uint32 const tick = WorldTimer::getMSTime();
        if (f.valid && f.bot == bot && f.tick == tick
            && f.instance == bot->GetInstanceId() && f.group == bot->GetGroup()->GetId()) return f.stage;
        f.bot = bot; f.tick = tick; f.instance = bot->GetInstanceId();
        f.group = bot->GetGroup()->GetId(); f.valid = true;
        f.patrolLoaded = false; f.patrols.clear();
        return f.stage = ComputeGauntletStage(bot);
    }

int GauntletDamagePriority(Player* bot, Unit* enemy) {
        if (!enemy || !enemy->IsCreature() || !bot || PlayerbotAI::IsTank(bot)) return -1;
        uint32 const stage = GauntletStage(bot);
        if (!stage) return -1;
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        for (size_t i = 0; i < (stage < 4 ? 2u : 4u); ++i)
            if (guid == GauntletWalkers[i]) return 5;
        if (enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior
            || enemy->GetEntry() == NPC_PROTECTOR) return 5;
        return -1;
    }

int GauntletDamageOrder(Player* bot, Unit* enemy) {
        if (!enemy || !enemy->IsCreature() || !bot || PlayerbotAI::IsTank(bot)) return 0;
        uint32 const stage = GauntletStage(bot);
        if (!stage) return 0;
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        size_t const walkers = stage < 4 ? 2 : 4;
        for (size_t i = 0; i < walkers; ++i)
            if (guid == GauntletWalkers[i]) return int(i) + 1;
        return 0;
    }

bool GauntletDamageHeld(Player* bot, Unit* enemy) {
        if (!enemy || !enemy->IsCreature() || !bot) return false;
        if (GauntletRideOf(bot) == GauntletRide::Riding && (bot->IsMounted() || !partypos::EngagedByParty(bot, enemy))) return true;
        if (PlayerbotAI::IsTank(bot)) return false;
        if (static_cast<Creature*>(enemy)->GetDbGuid() != GauntletTempest || !GauntletStage(bot)) return false;
        for (Unit* other : GauntletEnemies(bot))
            if (other != enemy && (other->GetEntry() == GauntletEagle || other->GetEntry() == GauntletWarrior
                || other->GetEntry() == NPC_PROTECTOR || other->GetEntry() == NPC_WIND_WALKER)) return true;
        return false;
    }

bool GauntletAdvanceReady(Player* bot) {
        // Carry both opening pairs alive. No kill gate on the walk-in.
        return GauntletStage(bot) != 0;
    }

bool GauntletTankAdvance(Player* bot) {
        return bot && PlayerbotAI::IsTank(bot) && GauntletAdvanceReady(bot)
            && !GauntletSpawnDead(bot, GauntletTempest);
    }

bool GauntletBurstTarget(Player* bot, Unit* enemy) {
        if (!bot || !enemy || !enemy->IsCreature() || !enemy->IsInMap(bot)
            || !partypos::EngagedByParty(bot, enemy) || GauntletRideOf(bot) != GauntletRide::Arrived) return false;
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        return guid == GauntletWalkers[0] || guid == GauntletWalkers[1];
    }

bool GauntletRunIn(Player* bot) {
        if (!GauntletAdvanceReady(bot) || PlayerbotAI::IsTank(bot)) return false;
        auto& progress = GauntletMemory(bot);
        if (progress.rideArrived.count(bot->GetGUIDLow())
            || bot->GetDistance(RaidX, RaidY, RaidZ, DIST_CALC_NONE) <= 9.0f)
            progress.entered.insert(bot->GetGUIDLow());
        return !progress.entered.count(bot->GetGUIDLow());
    }

bool GauntletRaidReady(Player* bot, float x, float y, float z, float range, bool tanks, bool opening) {
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member->IsGameMaster() || member->isRealPlayer() || !member->GetPlayerbotAI()
                || (!tanks && PlayerbotAI::IsTank(member))) continue;
            if (!member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot) || member->IsBeingTeleported()
                || (member->GetDistance(x, y, z, DIST_CALC_NONE) > range * range
                    && !(opening && AtOpeningBackline(member)))) return false;
        }
        return true;
    }

bool GauntletPairPulled(Player* bot, size_t index) {
        for (uint32 guid : {GauntletWalkers[index], GauntletProtectors[index]})
        {
            if (GauntletSpawnDead(bot, guid)) continue;
            Creature* enemy = bot->GetMap()->GetCreature(guid);
            if (!enemy || !partypos::EngagedByParty(bot, enemy)) return false;
        }
        return true;
    }

static bool GauntletPatrolIntersectsRoute(Player* bot, Unit* unit, std::vector<pullback::Point> const& path) {
        pullback::Point const position{unit->GetPositionX(), unit->GetPositionY(), unit->GetPositionZ()};
        pullback::Point next = position;
        if (!unit->movespline->Finalized())
        {
            auto const& spline = unit->movespline->_Spline();
            int const index = unit->movespline->_currentSplineIdx() + 1;
            if (index <= spline.last())
            { auto const& p = spline.getPoint(index); next = {p.x, p.y, p.z}; }
        }
        float const radius = unit->GetAttackDistance(bot) + 1.0f;
        for (auto const& point : path)
            if (pullback::SegmentDistance(point, position, next) <= radius) return true;
        for (size_t i = 1; i < path.size(); ++i)
            if (pullback::SegmentDistance(position, path[i-1], path[i]) <= radius
                || pullback::SegmentDistance(next, path[i-1], path[i]) <= radius) return true;
        return false;
    }

bool GauntletPatrolClear(Player* bot, std::vector<pullback::Point> const& path, bool openingCarrierRoute) {
        auto& frame = gauntletFrame;
        if (!frame.patrolLoaded)
        {
            frame.patrols = partypos::ScanHostiles(bot, 100.0f);
            frame.patrolLoaded = true;
        }
        std::vector<Unit*> blockers;
        for (Unit* unit : frame.patrols)
        {
            if (!unit || !unit->IsAlive() || !unit->IsInWorld() || !unit->IsInMap(bot)
                || unit->IsInCombat() || partypos::EngagedByParty(bot, unit)
                || (unit->GetEntry() != GauntletEagle && unit->GetEntry() != GauntletWarrior)) continue;
            if (!GauntletPatrolIntersectsRoute(bot, unit, path)) continue;
            if (!openingCarrierRoute) return false;
            blockers.push_back(unit);
        }
        // Admission can refresh the frame's patrol list while checking the stage.
        return std::all_of(blockers.begin(), blockers.end(), [bot](Unit* unit)
        { return pullback::AdmittedEncounterApproach(bot, unit); });
    }

Creature* GauntletFocusedWalker(Player* bot) {
        Creature* best = nullptr;
        unsigned bestVotes = 0;
        for (uint32 guid : GauntletWalkers)
        {
            Creature* mob = bot->GetMap()->GetCreature(guid);
            if (!mob || !mob->IsAlive() || !partypos::EngagedByParty(bot, mob)) continue;
            if (bot->GetGroup()->GetTargetIcon(7) == mob->GetObjectGuid()) return mob;
            unsigned votes = 0;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (!PlayerbotAI::IsTank(member) && member->GetVictim() == mob) ++votes;
            if (!best || votes > bestVotes) { best = mob; bestVotes = votes; }
        }
        return best;
    }

Player* GauntletAssignedTank(Player* bot, Unit* enemy) {
        uint32 const stage = GauntletStage(bot);
        if (!enemy || !stage || !enemy->IsCreature()) return nullptr;
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        Player* lead = GauntletTank(bot);
        Player* puller = GauntletPullTank(bot);
        auto const final = FinalTanks(lead, puller);
        if (guid == GauntletTempest)
        {
            Unit* victim = enemy->GetVictim();
            // Let the regular pickup rotation rescue a teammate from a loose Tempest.
            if (final.tempest && final.tempest->isRealPlayer() && victim && victim->IsPlayer()
                && bot->GetGroup()->IsMember(victim->GetObjectGuid()) && !PlayerbotAI::IsTank(static_cast<Player*>(victim)))
                return final.fourth && !final.fourth->isRealPlayer() ? final.fourth : nullptr;
            return final.tempest;
        }
        if (stage >= 6 && (guid == GauntletWalkers[3] || guid == GauntletProtectors[3])) return final.fourth;
        if (stage == 4 && (guid == GauntletWalkers[2] || guid == GauntletProtectors[2])) return puller;
        if (enemy == GauntletFocusedWalker(bot)) return puller;
        bool road = enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior;
        for (size_t i = 0; i < GauntletWalkers.size(); ++i)
            road |= guid == GauntletWalkers[i] || guid == GauntletProtectors[i];
        if (!road) return nullptr;
        Unit* victim = enemy->GetVictim();
        if (victim && victim->IsPlayer() && bot->GetGroup()->IsMember(victim->GetObjectGuid()))
        {
            Player* holder = static_cast<Player*>(victim);
            if (holder->IsAlive() && holder->IsInWorld() && holder->IsInMap(bot) && PlayerbotAI::IsTank(holder)) return holder;
            return nullptr; // Existing nearest-tank rescue handles non-tank victims.
        }
        return lead;
    }

bool GauntletPermitsPull(Player* bot, Unit* enemy) {
        if (!GauntletTankAdvance(bot) || GauntletRideOf(bot) == GauntletRide::Riding
            || !enemy || !enemy->IsCreature() || !enemy->IsInMap(bot)) return false;
        uint32 const stage = GauntletStage(bot);
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        bool allowed = false;
        if (stage < 4)
        {
            size_t const pair = GauntletPairPulled(bot, 0) ? 1 : 0;
            allowed = bot == GauntletTank(bot) && (guid == GauntletWalkers[pair] || guid == GauntletProtectors[pair])
                && GauntletRaidReady(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), 12.0f, true, true);
        }
        else if (stage == 4)
            allowed = bot == GauntletPullTank(bot) && (guid == GauntletWalkers[2] || guid == GauntletProtectors[2]);
        else if (stage == 6)
        {
            auto const final = FinalTanks(GauntletTank(bot), GauntletPullTank(bot));
            allowed = (bot == final.tempest && guid == GauntletTempest)
                || (bot == final.fourth && (guid == GauntletWalkers[3] || guid == GauntletProtectors[3]));
        }
        return allowed && GauntletPatrolClear(bot, {{bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()},
            {enemy->GetPositionX(), enemy->GetPositionY(), enemy->GetPositionZ()}});
    }

void GauntletAppendPullTargets(Player* bot, float range, std::vector<Unit*>& targets) {
        uint32 const stage = GauntletStage(bot);
        if (stage != 4 && stage != 6) return;
        auto add = [&](uint32 spawn)
        {
            Creature* enemy = bot->GetMap()->GetCreature(spawn);
            if (enemy && enemy->IsAlive() && enemy->IsInWorld() && !enemy->IsInCombat() && !enemy->GetVictim()
                && bot->CanAttack(enemy) && !enemy->GetCombatManager().IsInEvadeMode()
                && bot->GetDistance(enemy) <= range && GauntletPermitsPull(bot, enemy)) targets.push_back(enemy);
        };
        size_t const pair = stage == 4 ? 2 : 3;
        add(GauntletWalkers[pair]);
        add(GauntletProtectors[pair]);
        if (stage == 6) add(GauntletTempest);
}

bool GauntletPermitsApproach(Player* bot, Unit* enemy) {
        if (!enemy || !enemy->IsCreature() || !enemy->IsInMap(bot)) return false;
        // Tempest links pair four. Both final tank routes may enter this one
        // scheduled pack; target selection still retains each tank's own role.
        uint32 const guid = static_cast<Creature*>(enemy)->GetDbGuid();
        if (GauntletOpeningRoute(bot))
        {
            if (enemy->GetEntry() == GauntletEagle || enemy->GetEntry() == GauntletWarrior)
                return targetpolicy::IgnoresAdd(PossibleAttackTargetsValue::IgnoreModeOf(enemy));
            for (size_t i = 0; i < 2; ++i)
                if (guid == GauntletWalkers[i] || guid == GauntletProtectors[i]) return true;
        }
        if (!GauntletTankAdvance(bot)) return false;
        if (GauntletStage(bot) < 4 && bot == GauntletTank(bot))
            for (size_t i=0; i<2; ++i)
                if (guid==GauntletWalkers[i] || guid==GauntletProtectors[i]) return true;
        return GauntletPermitsPull(bot, enemy) || (GauntletStage(bot) == 6
            && (guid == GauntletTempest || guid == GauntletWalkers[3] || guid == GauntletProtectors[3]));
    }

bool GauntletAdvanceSlot(Player* bot, partypos::Slot& out) {
        if (GauntletRideOf(bot) == GauntletRide::Riding) return GauntletRideSlot(bot, out);
        if (!GauntletTankAdvance(bot)) return false;
        uint32 const stage = GauntletStage(bot);
        Player* lead = GauntletTank(bot);
        Player* puller = GauntletPullTank(bot);
        auto const final = FinalTanks(lead, puller);
        uint32 guid = 0, phase = 0;
        out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, bot);
        out.x = CampX; out.y = CampY; out.z = CampZ;
        if (stage < 4)
        {
            // The ride ends at camp. Do not send either tank back to the
            // old second-pack approach when a pursuer has not arrived yet.
            phase = 1;
        }
        else if (stage == 4)
        {
            if (bot == puller && !GauntletPairPulled(bot, 2))
            { out.x = 235.0f; out.y = 1353.0f; out.z = 49.58429f; phase = 4; }
        }
        else if (stage == 5)
        {
            if (bot == final.tempest) { out.x = TempestStageX; out.y = TempestStageY; out.z = TempestStageZ; phase = 6; }
            else if (bot == final.fourth) { out.x = FourthStageX; out.y = FourthStageY; out.z = FourthStageZ; phase = 5; }
        }
        else if (bot == final.tempest || bot == final.fourth)
        {
            Creature* tempest = bot->GetMap()->GetCreature(GauntletTempest);
            bool const tempestHeld = tempest && tempest->GetVictim() == final.tempest;
            if (bot == final.tempest)
            {
                if (!tempestHeld) { out.x = 293.0f; out.y = 1360.0f; out.z = 49.33449f; guid = GauntletTempest; phase = 7; }
                else { out.x = TempestHoldX; out.y = TempestHoldY; out.z = TempestHoldZ; phase = 8; }
            }
            else if (tempestHeld && GauntletPairPulled(bot, 3))
            { out.x = final.tempest->GetPositionX(); out.y = final.tempest->GetPositionY(); out.z = final.tempest->GetPositionZ(); phase = 9; }
            else { out.x = FourthStageX; out.y = FourthStageY; out.z = FourthStageZ; phase = 10; }
        }
        // Wait for the bot backline at the later joint-pull staging point.
        if (bot == lead && stage == 5
            && !GauntletRaidReady(bot, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), 38.0f, false))
        { out.x = bot->GetPositionX(); out.y = bot->GetPositionY(); out.z = bot->GetPositionZ(); phase = 11; }
        if (!partypos::TerrainOK(bot->GetMap(), out.z, out.x, out.y, out.z, false)) return false;
        static thread_local std::map<uint32, std::array<uint32, 3>> last;
        auto& previous = last[bot->GetGUIDLow()];
        std::array<uint32, 3> const snapshot = {{stage, guid, phase}};
        if (previous != snapshot)
        {
        previous = snapshot;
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
            sLog.outError("[GAUNTLET-STAGE] inst=%u bot=%u stage=%u collector=%u puller=%u goalDbGuid=%u gauntletState=%u phase=%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), stage, lead->GetGUIDLow(), puller->GetGUIDLow(), guid, nativeState, phase);
            sLog.outError("[GAUNTLET-ROAD] inst=%u bot=%u known=%u alive=%u combat=%u runtime=%u,%u,%u,%u,%u,%u,%u,%u,%u",
                bot->GetInstanceId(), bot->GetGUIDLow(), known, alive, combat, runtime[0], runtime[1],
                runtime[2], runtime[3], runtime[4], runtime[5], runtime[6], runtime[7], runtime[8]);
        }
        return true;
    }

Player* GauntletReturnTank(Player* bot, std::set<Unit*> const& enemies) {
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

DynamicObject* GauntletConsecration(Player* bot, Player* tank) {
        if (!tank) tank = GauntletTank(bot);
        if (!tank || tank->getClass() != CLASS_PALADIN) return nullptr;
        DynamicObject* best = nullptr;
        for (uint32 rank = 26573; rank; rank = sSpellMgr.GetNextSpellInChain(rank))
        {
            DynamicObject* ground = tank->GetDynObject(rank);
            if (ground && ground->IsInWorld() && ground->GetDuration() && ground->GetRadius() > 0.0f
                && InsideConsecration(tank, ground)
                && (!best || ground->GetDuration() > best->GetDuration())) best = ground;
        }
        return best;
    }

bool InsideConsecration(Unit* unit, DynamicObject* ground) {
        return unit && ground && unit->IsInMap(ground)
            && ground->GetDistance(unit, true, DIST_CALC_NONE) <= ground->GetRadius() * ground->GetRadius();
    }

bool ProtectedGauntletAoe(Player* bot, Unit* enemy) {
        // Area admission must visit every actual victim, including idle mobs
        // outside the group's current threat references.
        if (!enemy || !GauntletActive(bot) || bot->getClass() != CLASS_WARLOCK
            || !(bot->HasAura(1022) || bot->HasAura(5599) || bot->HasAura(10278))) return false;
        DynamicObject* ground = GauntletConsecration(bot);
        return partypos::EngagedByParty(bot, enemy) && InsideConsecration(enemy, ground);
    }

bool GauntletRangedPosition(Player* bot) {
        if (!GauntletAdvanceReady(bot)) return false;
        uint8 const role = partypos::RoleOf(bot, bot);
        return role == partypos::ROLE_MID || role == partypos::ROLE_RANGED
            || role == partypos::ROLE_HEALER || GauntletRunIn(bot);
    }

bool GauntletPositionActive(Player* bot) {
        if (GauntletRideOf(bot) == GauntletRide::Riding || GauntletTankAdvance(bot)) return true;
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

bool GauntletRouteAllowed(Player* bot, partypos::Slot const& slot, std::vector<pullback::Point>* checkedPath, pullback::FailureDetails* failure) {
        // Native idle aggro and floor checks remain authoritative. Reinforcement
        // lanes may cross the route: they must encounter the receiving tank first.
        std::vector<pullback::Point> path;
        if (checkedPath) checkedPath->clear();
        if (failure) *failure = pullback::FailureDetails();
        if (!pullback::MoveAllowed(bot, slot.x, slot.y, slot.z, &path, false, nullptr, failure) || path.empty())
        {
            if (failure && !failure->reason) failure->reason = "path";
            return false;
        }
        auto const& end = path.back();
        float const dx = end.x - slot.x, dy = end.y - slot.y, dz = end.z - slot.z;
        float const tolerance = botmove::MoveOptions{}.tolerance;
        if (dx * dx + dy * dy + dz * dz > tolerance * tolerance)
        {
            if (failure && !failure->reason)
            {
                failure->reason = "endpoint";
                failure->probe = {end.x, end.y, end.z};
            }
            return false;
        }
        if (!GauntletPatrolClear(bot, path, GauntletOpeningRoute(bot)))
        {
            if (failure && !failure->reason) failure->reason = "patrol";
            return false;
        }
        if (checkedPath) *checkedPath = std::move(path);
        return true;
    }

bool GauntletCasterSlot(Player* bot, Player* tank, partypos::Slot& out) {
        if (!tank || !GauntletRangedPosition(bot)) return false;
        auto& progress = GauntletMemory(bot);
        out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, bot);
        if (bot->GetPositionY() <= 1383.0f) progress.wallPassed.insert(bot->GetGUIDLow());
        if (!progress.wallPassed.count(bot->GetGUIDLow()))
        { out.x = 219.0f; out.y = 1382.0f; out.z = 44.62169f; }
        else if (!GauntletBacklinePoint(bot, GauntletStage(bot) >= 5, out)) return false;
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

bool GauntletAoeTargetAllowed(Player* bot, Unit* enemy) {
        if (!GauntletStage(bot) || (bot->getClass() != CLASS_MAGE && bot->getClass() != CLASS_WARLOCK)) return true;
        if (!partypos::EngagedByParty(bot, enemy) || GauntletDamageHeld(bot, enemy)) return false;
        DynamicObject* ground = GauntletConsecration(bot);
        return !ground || InsideConsecration(enemy, ground);
    }

void GauntletGroundPoint(Player* bot, uint32 spellId, float& x, float& y, float& z) {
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

bool GauntletNeedsMove(Player* bot, partypos::Slot const& slot) {
        // Blocked routes reserve the current position. Keep the cast in that case.
        float const tolerance = botmove::MoveOptions{}.tolerance;
        return bot->GetDistance(slot.x, slot.y, slot.z, DIST_CALC_NONE) > tolerance * tolerance;
    }

bool GauntletSlot(Player* bot, partypos::Slot& out) {
        if (GauntletRideOf(bot) == GauntletRide::Riding)
        {
            partypos::Slot target{};
            pullback::FailureDetails failure;
            if (GauntletRideSlot(bot, target) && GauntletRouteAllowed(bot, target, nullptr, &failure))
            {
                out = target;
                return true;
            }
            Player* lead = GauntletTank(bot);
            // Stay on the same ramp leg behind the carrier. The west edge drops
            // off sharply, so try the east shoulder only, with full route checks.
            if (lead && lead != bot && !bot->isRealPlayer() && failure.reason
                && !std::strcmp(failure.reason, "hazard-endpoint")
                && target.y < WallY && target.y > CampY && CampRouteOpen(lead, GauntletMemory(bot)))
            {
                partypos::Slot side = target;
                side.x += 5.0f;
                if (partypos::TerrainOK(bot->GetMap(), side.z, side.x, side.y, side.z, false)
                    && GauntletSnapTargetToNavmesh(bot, side.x, side.y, side.z)
                    && std::abs(side.y - target.y) <= 0.5f && GauntletRouteAllowed(bot, side))
                {
                    out = side;
                    return true;
                }
            }
            if (failure.reason && !std::strcmp(failure.reason, "endpoint"))
            {
                // The fixed seat can sit just beyond the native navmesh end.
                // Use that verified executable end as the next leg instead of
                // holding every tick; the fallback is revalidated below.
                partypos::Slot fallback = target;
                fallback.x = failure.probe.x; fallback.y = failure.probe.y; fallback.z = failure.probe.z;
                pullback::FailureDetails fallbackFailure;
                if (GauntletRouteAllowed(bot, fallback, nullptr, &fallbackFailure))
                {
                    out = fallback;
                    return true;
                }
            }
            static thread_local std::map<uint32, uint32> lastLog;
            uint32 const now = WorldTimer::getMSTime();
            uint32& logged = lastLog[bot->GetGUIDLow()];
            if (!logged || WorldTimer::getMSTimeDiff(logged, now) >= 5000)
            {
                logged = now ? now : 1;
                sLog.outError("[GAUNTLET-RIDE] bot=%u stage=%u lead=%u leadFoot=%u leadMounted=%u leadCombat=%u result=hold target=%.2f,%.2f,%.2f why=%s obstacleEntry=%u obstacle=%.2f,%.2f,%.2f distance=%.2f radius=%.2f",
                    bot->GetGUIDLow(), GauntletStage(bot), lead ? lead->GetGUIDLow() : 0,
                    uint32(GauntletOnFoot(lead)), uint32(lead && lead->IsMounted()), uint32(lead && lead->IsInCombat()),
                    target.x, target.y, target.z, failure.reason ? failure.reason : "unknown",
                    failure.sourceEntry, failure.obstacle.x, failure.obstacle.y, failure.obstacle.z,
                    failure.distance, failure.radius);
            }
            // Keep the follow slot while the leader is across an idle pack or the route is blocked.
            out.guid = bot->GetGUIDLow(); out.role = partypos::RoleOf(bot, bot);
            out.x = bot->GetPositionX(); out.y = bot->GetPositionY(); out.z = bot->GetPositionZ();
            return true;
        }
        if (GauntletAdvanceSlot(bot, out)) return GauntletRouteAllowed(bot, out);
        if (!GauntletAdvanceReady(bot)) return false;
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

Player* MainTank(Player* bot) {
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

Creature* ActiveBoss(Player* bot) {
        if (bot->GetMapId() != 568 || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        auto* instance = dynamic_cast<instance_zulaman*>(bot->GetMap()->GetInstanceData());
        if (!instance || instance->GetData(TYPE_AKILZON) != IN_PROGRESS) return nullptr;
        Creature* boss = instance->GetSingleCreatureFromStorage(NPC_AKILZON, true);
        return boss && boss->IsAlive() ? boss : nullptr;
    }

bool OpeningHeld(Player* bot, Unit* boss) {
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

bool RecoverBoss(PlayerbotAI* ai, Creature* boss) {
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

std::vector<Creature*> LiveEagles(Creature* boss) {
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

} // ai::akilzon

namespace ai::akilzon {
    bool UpdateFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        bool const hunter = bot->getClass() == CLASS_HUNTER;
        if (!hunter && bot->getClass() != CLASS_WARLOCK) return false;
        Creature* boss = ai::akilzon::ActiveBoss(bot);
        if (!boss || !partypos::EngagedByParty(bot, boss) || ai::akilzon::OpeningHeld(bot, boss))
            return false;

        Unit* previous = bot->GetVictim();
        Unit* target = boss;
        auto const eagles = ai::akilzon::LiveEagles(boss);
        size_t const aoeEagles = std::count_if(eagles.begin(), eagles.end(), [](Creature* eagle)
            { return !targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(eagle)); });
        if (!hunter && aoeEagles >= ai::akilzon::SeedPackSize)
        {
            SpellEntry const* blast = sServerFacade.LookupSpellInfo(ai::akilzon::SeedExplosion);
            float const radius = blast ? GetSpellRadius(sSpellRadiusStore.LookupEntry(blast->EffectRadiusIndex[EFFECT_INDEX_0])) : 0.0f;
            Unit* seedTarget = nullptr;
            size_t bestCount = ai::akilzon::SeedPackSize - 1;
            auto consider = [&](Unit* center)
            {
                if (center->HasAura(ai::akilzon::Seed)) return;
                size_t count = 0;
                for (Creature* eagle : eagles)
                    if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(eagle))
                        && (eagle == center || center->IsWithinDistInMap(eagle, radius)))
                        ++count;
                if (count <= bestCount || !ai->CanCastSpell(ai::akilzon::Seed, center, 0)) return;
                bestCount = count;
                seedTarget = center;
            };
            if (radius > 0.0f)
            {
                consider(boss);
                for (Creature* eagle : eagles)
                    if (PossibleAttackTargetsValue::AllowsTarget(eagle, bot))
                        consider(eagle);
            }
            if (seedTarget && ai->CastSpell(ai::akilzon::Seed, seedTarget))
            {
                sLog.outDebug("[ZA] Akilzon seed instance=%u bot=%u center=%u live=%zu cluster=%zu",
                    bot->GetInstanceId(), bot->GetGUIDLow(), seedTarget->GetGUIDLow(), eagles.size(), bestCount);
                return true;
            }
        }
        if (hunter && !eagles.empty())
        {
            // Pick off exposed eagles while the warlock handles the clustered ones.
            SpellEntry const* blast = sServerFacade.LookupSpellInfo(ai::akilzon::SeedExplosion);
            float const radius = blast ? GetSpellRadius(sSpellRadiusStore.LookupEntry(blast->EffectRadiusIndex[EFFECT_INDEX_0])) : 0.0f;
            float distance = std::numeric_limits<float>::max();
            for (Creature* eagle : eagles)
            {
                if (!PossibleAttackTargetsValue::AllowsTarget(eagle, bot)) continue;
                size_t neighbours = 0;
                for (Creature* other : eagles)
                    if (!targetpolicy::IgnoresAoe(PossibleAttackTargetsValue::IgnoreModeOf(other))
                        && (eagle == other || eagle->IsWithinDistInMap(other, radius)))
                        ++neighbours;
                if (neighbours >= ai::akilzon::SeedPackSize) continue;
                float const candidate = eagle == previous ? -1.0f : bot->GetDistance(eagle);
                if (candidate < distance)
                {
                    target = eagle;
                    distance = candidate;
                }
            }
        }

        auto* context = ai->GetAiObjectContext();
        if (previous != target)
        {
            if (!bot->CanAttack(target) || !PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
            if (bot->IsNonMeleeSpellCasted(false, false, true)) return true;
            if (!bot->Attack(target, false)) return false;
            context->GetValue<ObjectGuid>("old target")->Set(previous ? previous->GetObjectGuid() : ObjectGuid());
            if (hunter && target != boss)
                sLog.outDebug("[ZA] Akilzon hunter instance=%u bot=%u eagle=%u live=%zu",
                    bot->GetInstanceId(), bot->GetGUIDLow(), target->GetGUIDLow(), eagles.size());
        }
        context->GetValue<ObjectGuid>("current target")->Set(target->GetObjectGuid());
        bot->SetSelectionGuid(target->GetObjectGuid());
        return true;
    }
    bool IsEagle(Unit const* unit) { return unit && unit->GetMapId() == 568 && unit->GetEntry() == Eagle; }
}

namespace ai::akilzon
{
    bool StormActive(Player* bot)
    {
        auto const fight = encounterposition::mechanics::FindZulAmanFight(bot);
        return fight.boss && fight.boss->GetEntry() == NPC_AKILZON
            && (fight.instance->HasAkilzonRain()
                || encounterposition::mechanics::AkilzonStormTarget(fight.boss));
    }
}
