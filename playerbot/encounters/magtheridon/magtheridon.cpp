#include "playerbot/EncounterCombat.h"
#include <tuple>
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/EncounterSpread.h"
#include "playerbot/EncounterPullCountdown.h"
#include "playerbot/HealingStrategy.h"
#include "playerbot/BotHazardEscape.h"
#include "playerbot/BotMovement.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/InterruptControl.h"
#include "playerbot/PartySupply.h"
#include "playerbot/PartyControl.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/HunterMisdirection.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/actions/AttackAction.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "AI/BaseAI/CreatureAI.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/hellfire_citadel/magtheridons_lair/magtheridons_lair.h"
#include "Chat/Chat.h"
#include "Combat/HostileRefManager.h"
#include "Entities/DynamicObject.h"
#include "Entities/Pet.h"
#include "Movement/BotKnockbackCollision.h"
#include "Server/WorldPacket.h"
#include "Spells/SpellAuras.h"
#include "Spells/BotCastTrace.h"
#include "Spells/SpellMgr.h"
#include "Util/Timer.h"
#include <G3D/Box.h>
#include <G3D/CoordinateFrame.h>
#include <G3D/Quat.h>
#include <array>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace ai::magtheridon
{
    namespace
    {
        using Point = G3D::Vector3;
        constexpr uint32 Nova = 30616, Grasp = 30410, ShadowGrasp = 30166, Cage = 30168, Exhaustion = 44032;
        constexpr uint32 Fire = 30757, Blaze = 30541, DebrisWarning = 30632, DebrisDamage = 30631, DebrisKnockdown = 36449;
        constexpr uint32 Misdirection = 34477, QuakeKnockback = 30571;
        // Banish 读条约 1.5 秒；剩余不足 1.5 秒就预刷新，避免 aura 断档期间火魔自由行动。
        constexpr int32 BanishRefreshMs = 1500;
        constexpr MovementOwner PositionOwner = MovementOwner::BossMechanic;
        constexpr uint32 BossPreparationMs = 15000;
        constexpr float SeatTolerance = 1.8f;
        constexpr unsigned InnerCubeCount = 2, EntranceCube = 4;
        constexpr float CubeStandbyRadius = 8.f, EntranceHealRadius = 16.f;
        constexpr float CubeUserSpread = 0.45f;
        constexpr float CubeStopHealth = 35.f;
        constexpr std::array<float, 8> CubeTurns{0.f, 0.65f, -0.65f, 1.3f, -1.3f, 2.f, -2.f, 3.14f};

        struct Duty
        {
            uint32 guid = 0;
            uint32 healTank = 0;
            int cube = -1;
            int tank = -1;
            int hunter = -1;
            bool human = false;
            bool healer = false;
            bool ranged = false;
            int backlineSide = -1;
            Point station;
            std::optional<Point> openingDpsSeat;
            uint32 retryAt = 0;
            uint32 spline = 0;
            Point goal;
            unsigned approach = 0, failedApproaches = 0, standbyApproach = 0;
            int approachCube = -1;
            float interruptRange = 0.f;
            bool bossCarry = false;
            uint32 hazardVersion = 0;
            uint32 coverUntil = 0, nextControl = 0, nextTaunt = 0;
            uint32 approachRound = std::numeric_limits<uint32>::max(), approachHazardVersion = 0;
            uint32 escapeSpline = 0;
            uint32 emergencyCubeRound = std::numeric_limits<uint32>::max();
            ObjectGuid controlling, fearing;
        };

        struct Cube
        {
            ObjectGuid guid;
            Point station;
            std::array<uint32, 2> users{};
            uint32 selected = 0, lastClick = 0;
            uint32 notified = 0;
            bool clickPrompt = false;
            std::vector<uint32> blockedUsers;

            bool RouteBlocked(uint32 user) const
            {
                return std::find(blockedUsers.begin(), blockedUsers.end(), user) != blockedUsers.end();
            }
        };

        enum class Collapse { Waiting, Preparing, Landed };

        struct Raid
        {
            void (*notify)(Player*, unsigned, std::string const&) = nullptr;
            ObjectGuid boss, door;
            std::array<ObjectGuid, 5> adds;
            std::array<Point, 5> spawns;
            std::array<Point, 3> openingTankSeats;
            std::array<Point, 48> ring{};
            unsigned ringCount = 0;
            bool ringBuilt = false;
            std::array<Cube, 5> cubes;
            std::array<uint32, 3> tanks{};
            std::array<uint32, healing::PressureHealers> bossHealers{};
            uint32 entranceHealer = 0;
            std::vector<Duty> duties;
            std::vector<hazard::Hazard> hazards;
            GuidVector abyssals, quakeTriggers;
            Point bossSeat, bossPickup;
            float knockbackRange = 0.f;
            bool started = false, nova = false, window = false, caged = false;
            bool released = false, ended = false, doorWarning = false;
            Collapse collapse = Collapse::Waiting;
            unsigned round = 0;
            uint32 readAt = 0, hazardVersion = 0, novaAt = 0, novaMapTime = 0;
            uint32 novaRemaining = std::numeric_limits<uint32>::max();
            uint32 abyssalCasts = 0, abyssalRefreshes = 0;
            std::array<uint32, 2> wardens{};
            std::array<uint32, 8> dpsBlock{};
            uint32 dpsCalls = 0, dpsAttackFail = 0;
            std::array<bool, 3> tankHasAdds{};
            int focusAdd = -1;
            int focusGroup = -1;
            bool stopCubeChannels = false;
            botmove::HazardEscapeBudget budget;
        };

        constexpr std::array<unsigned, 5> TankForAdd{0, 1, 1, 2, 2};
        constexpr std::array<unsigned, 3> FirstAdd{0, 1, 3};
        constexpr std::array<unsigned, 2> HunterAdd{2, 4};
        // The two 3T adds are visited east-then-west so the 2T-east -> 3T jump is
        // ~45 yards instead of ~77 yards across the room.
        constexpr std::array<unsigned, 5> FocusOrder{0, 1, 2, 4, 3};
        enum DpsBlock { BlockFocus = 0, BlockInside, BlockBossLocked,
            BlockNotStarted, BlockOther, BlockCount };
        constexpr float CenterX = -16.683f, CenterY = 2.34519f;
        constexpr float TriangleRadius = 33.f;
        enum class CubeAction { None, Waiting, Busy };

        bool IsFocusGroupAdd(Raid const& raid, unsigned index)
        {
            return raid.focusGroup >= 0 && index < TankForAdd.size()
                && TankForAdd[index] == unsigned(raid.focusGroup);
        }

        bool Eligible(Player const* player)
        {
            return player && player->IsInWorld() && !player->IsBeingTeleported()
                && player->GetMapId() == MapId && player->GetGroup() && player->GetMap()->GetInstanceData();
        }

        // Cross-thread throttled diagnostic log (one line per key/interval).
        bool ThrottleLog(std::string const& key, uint32 now, uint32 intervalMs)
        {
            static std::mutex logMutex;
            static std::map<std::string, uint32> last;
            std::lock_guard<std::mutex> lock(logMutex);
            uint32& at = last[key];
            if (at && int32(now - at) >= 0 && int32(now - at) < int32(intervalMs)) return false;
            at = now;
            return true;
        }

        struct KnockbackProbe
        {
            bool active = false;
            Point from;
            bool fire = false;
            uint32 landedAt = 0;
            uint32 avoidAt = 0;
            uint32 avoidHazards = 0;
        };
        std::mutex kbProbeMutex;
        std::map<uint32, KnockbackProbe> kbProbeStates;
        // Short critical section only for cube selection after Magtheridon is released.
        // Deliberately NOT a global Refresh lock: live-31 serialized every Refresh call
        // (spell/attack admission on all 25 bots) and wiped the raid at 91s.
        std::mutex& CubeSelectionMutex()
        {
            static std::mutex mutex;
            return mutex;
        }

        std::mutex& RingBuildMutex()
        {
            static std::mutex mutex;
            return mutex;
        }

        encounterstate::Key Key(Player const* player)
        {
            return {reinterpret_cast<std::uintptr_t>(player->GetMap()), player->GetInstanceId(), player->GetGroup()->GetId()};
        }

        auto& Store() { return encounterstate::SharedStore<Raid>(); }
        auto Find(Player const* player)
        {
            if (!Eligible(player)) return decltype(Store().Find({}, 0)){};
            return Store().Find(Key(player), WorldTimer::getMSTime());
        }

        auto* Instance(Player* player)
        {
            return dynamic_cast<ScriptedInstance*>(player->GetMap()->GetInstanceData());
        }

        Player* Member(Player* scope, uint32 guid)
        {
            Player* player = guid ? scope->GetMap()->GetPlayer(ObjectGuid(HIGHGUID_PLAYER, guid)) : nullptr;
            return Eligible(player) && player->IsAlive() && player->GetGroup() == scope->GetGroup() ? player : nullptr;
        }

        template<class RaidState>
        auto Role(RaidState& raid, uint32 guid)
        {
            auto const it = std::lower_bound(raid.duties.begin(), raid.duties.end(), guid,
                [](Duty const& duty, uint32 actor) { return duty.guid < actor; });
            return it != raid.duties.end() && it->guid == guid ? &*it : nullptr;
        }

        Point Position(WorldObject const* object)
        {
            return {object->GetPositionX(), object->GetPositionY(), object->GetPositionZ()};
        }

        Point Ground(Player* scope, Point point)
        {
            partypos::TerrainOK(scope->GetMap(), point.z, point.x, point.y, point.z);
            return point;
        }

        Creature* AliveCreature(Player* scope, ObjectGuid guid)
        {
            Creature* creature = scope->GetMap()->GetCreature(guid);
            return creature && creature->IsAlive() && creature->IsInWorld() ? creature : nullptr;
        }

        float DarkMendingInterruptRange(Player* member)
        {
            if (!member || member->isRealPlayer() || !member->GetPlayerbotAI()) return 0.f;
            auto* context = member->GetPlayerbotAI()->GetAiObjectContext();
            if (!context) return 0.f;
            Pet* pet = member->GetPet();
            for (char const* name : interrupts::SpellNames(member))
            {
                uint32 const id = context->GetValue<uint32>("spell id", name)->Get();
                SpellEntry const* spell = sServerFacade.LookupSpellInfo(id);
                if (!spell || (!member->HasSpell(id) && (!pet || !pet->HasSpell(id)))) continue;
                if (spell->rangeIndex == SPELL_RANGE_IDX_COMBAT) return 5.f;
                float range = GetSpellMaxRange(sServerFacade.LookupSpellRangeEntry(spell->rangeIndex));
                if (spell->rangeIndex == SPELL_RANGE_IDX_SELF_ONLY)
                    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                        range = std::max(range, GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[i])));
                if (range > 0.f) return range;
            }
            return 0.f;
        }

        unsigned WardenPriority(Player* member)
        {
            if (member->getClass() == CLASS_ROGUE || member->getClass() == CLASS_WARRIOR) return 0;
            if (member->getClass() == CLASS_SHAMAN)
            {
                switch (member->GetPlayerbotAI()->GetTalentSpec())
                {
                    case PlayerTalentSpec::TALENT_SPEC_SHAMAN_ENHANCEMENT: return 0;
                    case PlayerTalentSpec::TALENT_SPEC_SHAMAN_ELEMENTAL: return 1;
                    case PlayerTalentSpec::TALENT_SPEC_SHAMAN_RESTORATION: return 2;
                    default: break;
                }
            }
            return 3;
        }

        bool Released(Player* scope)
        {
            return scope->GetMap()->GetInstanceData()->GetData(TYPE_MAGTHERIDON_EVENT) == IN_PROGRESS;
        }

        bool InProgress(Player* scope)
        {
            auto* instance = scope->GetMap()->GetInstanceData();
            return instance->GetData(TYPE_CHANNELER_EVENT) == IN_PROGRESS || Released(scope);
        }

        bool Inside(Player* player, GameObject const* door)
        {
            // The entrance runs west to east. Keep the staging spline far
            // enough through the doorway for the server-side door collision.
            return door && player->GetPositionX() > door->GetPositionX() + 2.5f
                && player->GetPositionZ() > door->GetPositionZ() - 4.f
                && player->GetPositionZ() < door->GetPositionZ() + 4.f;
        }

        void Announce(Player* scope, std::string const& text)
        {
            WorldPacket packet;
            ChatHandler::BuildChatPacket(packet, CHAT_MSG_RAID, text.c_str(), LANG_UNIVERSAL, CHAT_TAG_NONE,
                scope->GetObjectGuid(), scope->GetName());
            scope->GetGroup()->BroadcastPacket(packet, true);
        }

        Point Triangle(Player* scope, unsigned index)
        {
            static constexpr std::array<float, 3> X{-1.f, 0.5f, 0.5f};
            static constexpr std::array<float, 3> Y{0.f, 0.8660254f, -0.8660254f};
            return Ground(scope, {CenterX + TriangleRadius * X[index], CenterY + TriangleRadius * Y[index], 0.f});
        }

        bool BindActors(Player* scope, Raid& raid)
        {
            auto* instance = Instance(scope);
            if (!instance) return false;
            Creature* boss = instance->GetSingleCreatureFromStorage(NPC_MAGTHERIDON, true);
            GameObject* door = instance->GetSingleGameObjectFromStorage(GO_DOODAD_HF_MAG_DOOR01, true);
            if (!boss || !boss->IsAlive() || !door) return false;
            raid.boss = boss->GetObjectGuid();
            raid.door = door->GetObjectGuid();
            // Tank Magtheridon between the two inner cubes, clear of both platforms.
            raid.bossSeat = Ground(scope, {25.934603f, 2.036814f, -0.405551f});
            Point const captive = Position(boss);
            Point const towardSeat = Point(raid.bossSeat.x - captive.x, raid.bossSeat.y - captive.y, 0.f).direction();
            raid.bossPickup = Ground(scope, captive + 5.f * towardSeat);

            GuidVector guids;
            instance->GetCreatureGuidVectorFromStorage(NPC_CHANNELER, guids, true);
            std::vector<std::pair<Point, ObjectGuid>> adds;
            for (ObjectGuid guid : guids)
                if (Creature* add = AliveCreature(scope, guid))
                {
                    Point spawn;
                    add->GetRespawnCoord(spawn.x, spawn.y, spawn.z);
                    adds.emplace_back(spawn, guid);
                }
            if (adds.size() != raid.adds.size()) return false;
            std::sort(adds.begin(), adds.end(), [](auto const& a, auto const& b)
            {
                // Door mob first. The inner mob on each side gets the
                // hunter's shot and the outward mob gets the tank's opener.
                auto key = [](Point const& p)
                { return std::make_pair(std::abs(p.y - CenterY) < 10.f ? 0 : (p.y > CenterY ? 1 : 2), p.x); };
                return key(a.first) < key(b.first);
            });
            if (std::abs(adds[0].first.y - CenterY) >= 10.f || adds[1].first.y <= CenterY
                || adds[2].first.y <= CenterY || adds[3].first.y >= CenterY || adds[4].first.y >= CenterY)
                return false;
            for (unsigned i = 0; i < adds.size(); ++i)
            {
                raid.adds[i] = adds[i].second;
                raid.spawns[i] = adds[i].first;
            }
            for (unsigned tank = 1; tank < raid.tanks.size(); ++tank)
            {
                Point const& spawn = raid.spawns[FirstAdd[tank]];
                Point const inward = Point(CenterX - spawn.x, CenterY - spawn.y, 0.f).direction();
                raid.openingTankSeats[tank] = Ground(scope, spawn + 6.f * inward);
            }

            guids.clear();
            instance->GetGameObjectGuidVectorFromStorage(GO_MANTICRON_CUBE, guids, true);
            std::vector<std::pair<float, ObjectGuid>> distances;
            for (ObjectGuid guid : guids)
                if (GameObject* cube = scope->GetMap()->GetGameObject(guid))
                    distances.emplace_back((Position(cube) - raid.bossSeat).squaredLength(), guid);
            if (distances.size() != raid.cubes.size()) return false;
            std::sort(distances.begin(), distances.end());
            for (unsigned i = 0; i < distances.size(); ++i)
            {
                Cube& cube = raid.cubes[i];
                cube.guid = distances[i].second;
                cube.station = Position(scope->GetMap()->GetGameObject(cube.guid));
            }
            instance->GetCreatureGuidVectorFromStorage(NPC_QUAKE_TRIGGER, raid.quakeTriggers, true);
            return true;
        }

        bool BindRaid(Player* scope, Raid& raid, std::vector<encountergroup::ReadyMember> const& roster)
        {
            std::vector<uint32> tanks, healers, ranged, hunters;
            for (auto const& entry : roster)
            {
                Player* member = Member(scope, entry.member.guid);
                if (!member) return false;
                Duty duty;
                duty.guid = entry.member.guid;
                duty.human = entry.human;
                duty.healer = entry.member.healer;
                duty.interruptRange = DarkMendingInterruptRange(member);
                auto* ai = member->GetPlayerbotAI();
                duty.ranged = !entry.member.tank && !duty.healer && (entry.human
                    ? (entry.member.classId == CLASS_HUNTER || entry.member.classId == CLASS_MAGE
                        || entry.member.classId == CLASS_WARLOCK
                        || (entry.member.classId == CLASS_PRIEST && entry.talents[2] > entry.talents[0])
                        || (entry.member.classId == CLASS_SHAMAN && entry.talents[0] > entry.talents[1])
                        || (entry.member.classId == CLASS_DRUID && entry.talents[0] > entry.talents[1]))
                    : ai && ai->IsRanged(member));
                raid.duties.push_back(duty);
                if (entry.member.tank)
                {
                    if (entry.mainTank) tanks.insert(tanks.begin(), duty.guid);
                    else tanks.push_back(duty.guid);
                }
                if (duty.healer) healers.push_back(duty.guid);
                if (duty.ranged) ranged.push_back(duty.guid);
                if (duty.ranged && (entry.abilities & encountergroup::ReadyMisdirection))
                    hunters.push_back(duty.guid);
            }
            // BindRaid locks three tanks (main tank first). Any further
            // tank-specialized members keep Duty::tank == -1 and fight as
            // ordinary melee, so a roster with extra tanks still binds.
            if (tanks.size() < 3 || healers.size() < 3 || ranged.size() < 6 || hunters.size() < 2)
                return false;
            // Lead durability: protection paladins have lower single-target TPS than
            // bears/warriors. live-26 (paladin as 1T) was blocked by the 1000-lead gate
            // for ~7s during 20-30s, so keep non-paladins in 1T/2T (main tank first among
            // them) and put a paladin in 3T, whose adds have long threat buildup before
            // they become the focus.
            std::map<uint32, uint32> classByGuid;
            for (auto const& entry : roster) classByGuid[entry.member.guid] = entry.member.classId;
            auto classOf = [&](uint32 guid) -> uint32
            {
                auto const it = classByGuid.find(guid);
                return it == classByGuid.end() ? 0 : it->second;
            };
            std::stable_sort(tanks.begin(), tanks.end(), [&](uint32 a, uint32 b)
            {
                return (classOf(a) != CLASS_PALADIN) > (classOf(b) != CLASS_PALADIN);
            });
            std::sort(raid.duties.begin(), raid.duties.end(), [](Duty const& a, Duty const& b) { return a.guid < b.guid; });
            std::copy(tanks.begin(), tanks.begin() + raid.tanks.size(), raid.tanks.begin());
            for (unsigned i = 0; i < raid.tanks.size(); ++i)
            {
                Role(raid, tanks[i])->tank = int(i);
                Role(raid, healers[i])->healTank = tanks[i];
            }
            for (unsigned i = 0; i < HunterAdd.size(); ++i) Role(raid, hunters[i])->hunter = int(i);
            std::vector<std::pair<unsigned, uint32>> candidates;
            for (Duty const& duty : raid.duties)
                if (duty.tank < 0 && duty.interruptRange > 0.f)
                    if (Player* member = Member(scope, duty.guid))
                        candidates.emplace_back(WardenPriority(member), duty.guid);
            std::sort(candidates.begin(), candidates.end());
            for (unsigned i = 0; i < raid.wardens.size() && i < candidates.size(); ++i)
                raid.wardens[i] = candidates[i].second;

            Creature* opener = AliveCreature(scope, raid.adds[FocusOrder.front()]);
            if (!opener) return false;
            Point const openingAdd = Position(opener);
            Point const nextGroup = Triangle(scope, TankForAdd[FocusOrder[1]]);
            float const heading = std::atan2(nextGroup.y - openingAdd.y, nextGroup.x - openingAdd.x);
            unsigned openingSlot = 0;
            for (Duty& duty : raid.duties)
            {
                if (duty.human || !duty.ranged || duty.hunter >= 0) continue;
                Player* member = Member(scope, duty.guid);
                float range = partypos::UsableCombatCenterRange(member, opener, partypos::ROLE_RANGED);
                if (std::find(raid.wardens.begin(), raid.wardens.end(), duty.guid) != raid.wardens.end())
                    range = std::min(range, duty.interruptRange);
                float const distance = std::min(28.f, range - SeatTolerance - 1.f);
                if (distance <= 0.f) continue;
                // Fan out toward the first two-add group while staying in range of the opener.
                float const offset = (openingSlot % 2 ? -1.f : 1.f) * float((openingSlot + 1) / 2) * 0.085f;
                ++openingSlot;
                float const angle = heading + offset;
                Point point = openingAdd + Point(std::cos(angle), std::sin(angle), 0.f) * distance;
                if (partypos::TerrainOK(scope->GetMap(), point.z, point.x, point.y, point.z)
                    && scope->GetMap()->IsInLineOfSight(point.x, point.y, point.z + member->GetCollisionHeight(),
                        openingAdd.x, openingAdd.y, openingAdd.z + opener->GetCollisionHeight(), true))
                    duty.openingDpsSeat = point;
            }

            auto takeRanged = [&](Point const& point, int hunterPreference)
            {
                auto const it = std::min_element(ranged.begin(), ranged.end(), [&](uint32 a, uint32 b)
                {
                    if (hunterPreference != 0)
                    {
                        bool const aHunter = classOf(a) == CLASS_HUNTER;
                        bool const bHunter = classOf(b) == CLASS_HUNTER;
                        if (aHunter != bHunter) return hunterPreference > 0 ? aHunter : !aHunter;
                    }
                    return (Position(Member(scope, a)) - point).squaredLength()
                        < (Position(Member(scope, b)) - point).squaredLength();
                });
                uint32 const guid = *it;
                ranged.erase(it);
                return guid;
            };
            for (unsigned i = 0; i < raid.cubes.size(); ++i)
            {
                Cube& cube = raid.cubes[i];
                bool const outer = i >= InnerCubeCount;
                cube.users[0] = i < InnerCubeCount ? healers[i + 1] : i == 2 ? takeRanged(cube.station, 1) : tanks[i - 2];
                cube.users[1] = takeRanged(cube.station, outer ? 1 : -1);
                // One near-cube healer per round, leaving the main tank
                // healer and the other side's healer free throughout.
                if (i == 1 || i == 3 || i == EntranceCube) std::swap(cube.users[0], cube.users[1]);
                for (uint32& guid : cube.users)
                {
                    Duty* user = Role(raid, guid);
                    if (user->human) guid = 0;
                    else user->cube = int(i);
                }
            }
            // Preserve every bot already in the rotation before filling vacant slots.
            for (unsigned i = 0; i < raid.cubes.size(); ++i)
                for (uint32& guid : raid.cubes[i].users)
                {
                    if (guid) continue;
                    Duty* best = nullptr;
                    auto priority = [&](Duty const& d)
                    {
                        return std::make_tuple(d.human, d.ranged ? 0 : d.healer ? 2 : 1,
                            d.healTank != 0, d.guid);
                    };
                    for (Duty& d : raid.duties)
                        if (d.cube < 0 && d.tank < 0 && (!best || priority(d) < priority(*best))) best = &d;
                    if (!best) continue;
                    guid = best->guid;
                    best->cube = int(i);
                }

            // Leave the three P1 tank healers available for their P2 assignments.
            for (auto it = healers.begin() + raid.tanks.size(); it != healers.end(); ++it)
                if (!Role(raid, *it)->human)
                {
                    raid.entranceHealer = *it;
                    break;
                }
            sLog.outError("[MAG-CUBE-HEALER] entrance=%u healers=%u",
                raid.entranceHealer, unsigned(healers.size()));

            // Alternate each role between the inner cubes. Inner-cube users
            // stay on their own side so the next interaction is close by.
            unsigned healSide = 0, rangedSide = 0;
            std::array<unsigned, 2> occupants{};
            for (Duty& duty : raid.duties)
                if (duty.healer || duty.ranged)
                {
                    unsigned& next = duty.healer ? healSide : rangedSide;
                    unsigned const side = duty.cube >= 0 && unsigned(duty.cube) < InnerCubeCount ? unsigned(duty.cube) : next++ % 2;
                    duty.backlineSide = int(side);
                    Point const base = raid.cubes[side].station;
                    float const outward = base.y > CenterY ? 1.f : -1.f;
                    unsigned const slot = occupants[side]++ % 4;
                    duty.station = {base.x + 12.f - 2.f * float(slot), base.y + outward * (2.f + 4.f * float(slot)), base.z};
                }
            return true;
        }

        float Radius(uint32 spellId)
        {
            auto const* spell = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
            float radius = 0.f;
            if (spell)
                for (unsigned i = 0; i < MAX_EFFECT_INDEX; ++i)
                    if (spell->Effect[i] && spell->EffectRadiusIndex[i])
                        if (SpellRadiusEntry const* entry = sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[i]))
                            radius = std::max(radius, GetSpellRadius(entry));
            return radius;
        }

        void ReadHazards(Player* bot, ScriptedInstance& instance, Raid& raid)
        {
            std::vector<hazard::Hazard> next;
            auto add = [&](WorldObject const& object, ObjectGuid source, uint32 spell, float radius)
            {
                if (radius <= 0.f) return;
                hazard::Hazard zone;
                zone.kind = hazard::HazardKind::GroundAoe;
                zone.source = source;
                zone.spell = spell;
                zone.x = object.GetPositionX(); zone.y = object.GetPositionY(); zone.z = object.GetPositionZ();
                zone.radius = radius;
                next.push_back(zone);
            };
            GuidVector guids;
            instance.GetGameObjectGuidVectorFromStorage(GO_MAGHERIDON_BLAZE, guids, true);
            float const fireRadius = guids.empty() ? 0.f : Radius(Fire);
            for (ObjectGuid guid : guids)
                if (GameObject* fire = bot->GetMap()->GetGameObject(guid); fire && fire->IsSpawned())
                    add(*fire, guid, Fire, std::max(fireRadius, 0.5f * float(fire->GetGOInfo()->trap.diameter)));
            guids.clear();
            instance.GetCreatureGuidVectorFromStorage(NPC_DEBRIS_TRIGGER, guids, true);
            float const debrisRadius = guids.empty() ? 0.f : Radius(DebrisDamage);
            for (ObjectGuid guid : guids)
                if (Creature* trigger = AliveCreature(bot, guid))
                    if (auto const* warning = trigger->GetDynObject(DebrisWarning))
                        add(*warning, guid, DebrisWarning, debrisRadius);

            if (next.size() != raid.hazards.size() || !std::equal(next.begin(), next.end(), raid.hazards.begin(),
                [](hazard::Hazard const& a, hazard::Hazard const& b)
                { return a.source == b.source && a.x == b.x && a.y == b.y && a.z == b.z; }))
                ++raid.hazardVersion;
            raid.hazards = std::move(next);
        }

        Player* AvailableCubeUser(Player* scope, Raid const& raid, uint32 guid, bool retainDuringPreparation = false, bool allowManual = false)
        {
            Player* player = Member(scope, guid);
            if (!player || (!allowManual && player->isRealPlayer()) || !Inside(player, scope->GetMap()->GetGameObject(raid.door))
                || player->IsBeingTeleported() || !player->IsSelfMover()
                || player->HasAura(Exhaustion) || player->HasAura(Grasp)
                || player->HasAuraType(SPELL_AURA_SPIRIT_OF_REDEMPTION))
                return nullptr;
            uint32 unavailable = UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL | UNIT_STAT_PROPELLED;
            // 三阶段转场 Debris Knockdown(36449) 的昏迷不移动玩家：保持本轮选中，
            // 不绕过核心施法规则；昏迷结束后 ClickReadyCubes() 继续尝试直到引导成功。
            if (player->HasAura(DebrisKnockdown))
                unavailable &= ~UNIT_STAT_STUNNED;
            if (retainDuringPreparation)
            {
                unavailable &= ~UNIT_STAT_PROPELLED;
            }
            if (player->hasUnitState(unavailable)) return nullptr;
            Duty const* duty = Role(raid, guid);
            return duty && (allowManual || !duty->human) && duty->tank != 0 && (duty->tank < 0 || !raid.tankHasAdds[unsigned(duty->tank)]) ? player : nullptr;
        }

        bool PrepareBoss(Raid const& raid, uint32 releaseRemaining);

        int BossHealSlot(Raid const& raid, uint32 guid)
        {
            auto const found = std::find(raid.bossHealers.begin(), raid.bossHealers.end(), guid);
            return !guid || found == raid.bossHealers.end() ? -1 : int(found - raid.bossHealers.begin());
        }

        void RefreshBossHealers(Player* scope, Raid& raid, uint32 releaseRemaining)
        {
            bool const prepare = raid.released || PrepareBoss(raid, releaseRemaining);
            std::array<uint32, healing::PressureHealers> next{};
            std::vector<Duty const*> unassigned;
            auto add = [&](Duty const& healer)
            {
                if (healer.cube >= 0 && unsigned(healer.cube) < InnerCubeCount)
                {
                    unsigned slot = unsigned(healer.cube);
                    if (next[slot]) slot += 2;
                    next[slot] = healer.guid;
                    return;
                }
                auto const slot = std::find(next.begin(), next.end(), 0u);
                if (slot != next.end()) *slot = healer.guid;
            };
            if (Member(scope, raid.tanks[0]))
            {
                GameObject const* door = scope->GetMap()->GetGameObject(raid.door);
                for (Duty const& duty : raid.duties)
                {
                    if (!duty.healer || (prepare && duty.guid == raid.entranceHealer)) continue;
                    Player* healer = Member(scope, duty.guid);
                    if (!healer || !Inside(healer, door)) continue;
                    if (!duty.healTank)
                    {
                        unassigned.push_back(&duty);
                        continue;
                    }
                    auto const tank = std::find(raid.tanks.begin(), raid.tanks.end(), duty.healTank);
                    if (tank != raid.tanks.end()
                        && (tank == raid.tanks.begin() ? prepare : !raid.tankHasAdds[tank - raid.tanks.begin()]))
                        add(duty);
                }
                // Released tank healers take priority. Fill all free boss slots
                // without taking healers from occupied add tanks.
                if (prepare)
                    for (unsigned i = 0; i < unassigned.size(); ++i)
                    {
                        auto const open = std::count(next.begin(), next.end(), 0u);
                        if (!open) break;
                        add(*unassigned[i]);
                    }
            }
            if (next != raid.bossHealers)
            {
                raid.bossHealers = next;
                sLog.outError("[MAG-BOSS-HEALERS] released=%u tank=%u slots=%u,%u,%u,%u",
                    uint32(raid.released), raid.tanks[0], next[0], next[1], next[2], next[3]);
            }
        }

        // Describe positions from the entrance looking into the room (+X).
        std::string CubePlace(Cube const& cube)
        {
            if (std::abs(cube.station.y - CenterY) < 10.f) return "入口正中";
            return std::string(cube.station.y > CenterY ? "左侧" : "右侧")
                + (cube.station.x > CenterX ? "靠近BOSS" : "靠近中场");
        }

        void Refresh(Player* scope, Raid& raid)
        {
            if (raid.ended || raid.boss.IsEmpty()) return;
            bool const active = InProgress(scope);
            if (!active)
            {
                raid.ended = raid.started;
                return;
            }
            uint32 const now = WorldTimer::tickTime();
            if (raid.started && raid.readAt == now) return;
            if (!raid.started && raid.notify)
                for (Duty const& d : raid.duties)
                    if (d.human && d.hunter >= 0)
                        raid.notify(scope, d.guid, std::string("【玛瑟里顿】现在误导给")
                            + (d.hunter == 0 ? "左" : "右") + "侧副坦，射击同侧靠里的导魔者。");
            raid.started = true;
            raid.readAt = now;
            if (!raid.ringBuilt)
            {
                std::lock_guard<std::mutex> ringBuildLock(RingBuildMutex());
                if (!raid.ringBuilt)
                {
                    // Sample backline positions along the walls: cast 48 rays from the centre,
                    // take each wall hit, pull 1y inward, then Ground/TerrainOK validate.
                    std::array<Point, 48> ring{};
                    unsigned ringCount = 0;
                    Point const center = Ground(scope, Point(CenterX, CenterY, 0.f));
                    float const castZ = center.z + 1.f;
                    for (unsigned i = 0; i < ring.size(); ++i)
                    {
                        float const angle = float(i) * (2.f * 3.14159265f / float(ring.size()));
                        float x = CenterX + std::cos(angle) * 80.f;
                        float y = CenterY + std::sin(angle) * 80.f;
                        float z = castZ;
                        if (!scope->GetMap()->GetHitPosition(CenterX, CenterY, castZ, x, y, z, 0.f)) continue;
                        float const dist = std::hypot(x - CenterX, y - CenterY);
                        if (dist < 15.f || dist > 70.f) continue;
                        float const radius = dist - 1.f;
                        Point const inward(CenterX + (x - CenterX) / dist * radius,
                            CenterY + (y - CenterY) / dist * radius, center.z);
                        Point const p = Ground(scope, inward);
                        float tz = p.z;
                        if (!partypos::TerrainOK(scope->GetMap(), center.z, p.x, p.y, tz)) continue;
                        ring[ringCount++] = Point(p.x, p.y, tz);
                    }
                    raid.ring = ring;
                    raid.ringCount = ringCount;
                    raid.ringBuilt = true;
                    DEBUG_LOG("[MAG-RING] rays=%u inward=1 points=%u", uint32(ring.size()), ringCount);
                }
            }
            bool const released = Released(scope);
            if (released && !raid.released && raid.notify)
                raid.notify(scope, raid.tanks[0], "【玛瑟里顿】首领已解封，现在接住首领，背对大团。");
            raid.released = released;
            raid.focusAdd = -1;
            raid.focusGroup = -1;
            raid.tankHasAdds.fill(false);
            for (unsigned i = 0; i < raid.adds.size(); ++i)
                if (AliveCreature(scope, raid.adds[i]))
                    raid.tankHasAdds[TankForAdd[i]] = true;
            for (unsigned group = 0; group < raid.tankHasAdds.size(); ++group)
                if (raid.tankHasAdds[group])
                {
                    raid.focusGroup = int(group);
                    for (unsigned i : FocusOrder)
                        if (TankForAdd[i] == group && AliveCreature(scope, raid.adds[i]))
                        {
                            raid.focusAdd = int(i);
                            break;
                        }
                    break;
                }

            auto* instance = Instance(scope);
            RefreshBossHealers(scope, raid, instance->GetData(DATA_CAGE_BREAK_REMAINING));
            ReadHazards(scope, *instance, raid);
            raid.abyssals.clear();
            instance->GetCreatureGuidVectorFromStorage(NPC_BURNING_ABYSSAL, raid.abyssals, true);
            raid.quakeTriggers.clear();
            instance->GetCreatureGuidVectorFromStorage(NPC_QUAKE_TRIGGER, raid.quakeTriggers, true);
            {
                std::string const logKey = "magblock:"
                    + std::to_string(reinterpret_cast<std::uintptr_t>(scope->GetMap())) + ":"
                    + std::to_string(scope->GetGroup() ? scope->GetGroup()->GetId() : 0);
                if (ThrottleLog(logKey, now, 10000))
                {
                    auto const& b = raid.dpsBlock;
                    sLog.outError("[MAG-DPS-BLOCK] calls=%u focus=%u inside=%u boss=%u notStarted=%u other=%u attackFail=%u",
                        raid.dpsCalls, b[BlockFocus], b[BlockInside], b[BlockBossLocked],
                        b[BlockNotStarted], b[BlockOther], raid.dpsAttackFail);
                    raid.dpsCalls = 0;
                    raid.dpsAttackFail = 0;
                    raid.dpsBlock.fill(0);
                }
            }
            if (!raid.released) return;
            Creature* boss = AliveCreature(scope, raid.boss);
            if (!boss) return;
            // The 30% transition gives the raid a speech and a room shake
            // before impact. Observe the actual knockdown once per pull.
            if (raid.released && raid.collapse == Collapse::Waiting && boss->GetHealthPercent() < 30.f)
                raid.collapse = Collapse::Preparing;
            if (raid.collapse == Collapse::Preparing)
                for (Duty const& duty : raid.duties)
                    if (Player* member = Member(scope, duty.guid); member && member->HasAura(DebrisKnockdown))
                    {
                        raid.collapse = Collapse::Landed;
                        break;
                    }
            if (sLog.HasLogLevelOrHigher(LOG_LVL_DEBUG))
            {
                std::string const kbKey = "kbinfo:"
                    + std::to_string(reinterpret_cast<std::uintptr_t>(scope->GetMap())) + ":"
                    + std::to_string(scope->GetGroup() ? scope->GetGroup()->GetId() : 0);
                if (ThrottleLog(kbKey, now, 2000))
                {
                    uint32 quakeAura = 0, fires = 0;
                    for (ObjectGuid guid : raid.quakeTriggers)
                        if (Creature* trigger = AliveCreature(scope, guid); trigger && trigger->HasAura(30657)) ++quakeAura;
                    for (hazard::Hazard const& hazard : raid.hazards)
                        if (hazard.spell == Fire) ++fires;
                    sLog.outDebug("[MAG-KB-INFO] triggers=%u quakeAura=%u fireHazards=%u hazards=%u",
                        uint32(raid.quakeTriggers.size()), quakeAura, fires, uint32(raid.hazards.size()));
                }
            }
            Spell const* channel = boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            bool const nova = channel && channel->m_spellInfo->Id == Nova && channel->getState() == SPELL_STATE_CHANNELING;
            if (nova && !raid.nova)
            {
                raid.novaAt = now;
                raid.novaMapTime = scope->GetMap()->GetCurrentMSTime();
                // The rotation advances when the cage interrupts Nova, while the
                // cube channels can continue until the cage is released.
                raid.stopCubeChannels = false;
            }
            if (raid.nova && !nova)
            {
                ++raid.round;
                for (Cube& cube : raid.cubes)
                {
                    cube.notified = 0;
                    cube.clickPrompt = false;
                }
            }
            raid.nova = nova;
            raid.novaRemaining = std::numeric_limits<uint32>::max();
            uint32 remaining = 0;
            if (auto const* script = dynamic_cast<CreatureAI const*>(boss->AI()); script && script->GetSpellCastForecast(Nova, remaining))
                raid.novaRemaining = remaining;
            if (nova) raid.novaRemaining = 0;
            raid.caged = boss->HasAura(Cage);
            bool const window = !raid.caged && raid.novaRemaining <= 18000;
            std::lock_guard<std::mutex> cubeSelectionLock(CubeSelectionMutex());
            if (window && !raid.window)
            {
                for (Duty& duty : raid.duties) duty.failedApproaches = 0;
                for (Cube& cube : raid.cubes) cube.blockedUsers.clear();
            }
            std::vector<uint32> picked;
            std::array<bool, 5> kept{};
            // Keep the preselected user through Quake and the scripted collapse knockdown.
            // Pass 1: reserve every already-selected user before any cube takes a
            // replacement, so a fallback for cube N can never steal the retained user
            // of a later cube (live-32 round0: cube0 stole cube2's selection).
            for (unsigned ci = 0; ci < raid.cubes.size() && ci < kept.size(); ++ci)
            {
                Cube& cube = raid.cubes[ci];
                if (!window || !raid.window) continue;
                // Pre-nova retention ignores transient knockback; once Nova is channeling
                // the selected user must be strictly usable or be replaced immediately
                // (live-33 round0: soft-retained Aurole could not click, cube0 stayed empty).
                // A manual channel already running on this cube must not trigger a replacement.
                if (nova && cube.notified && cube.selected == cube.notified)
                    if (Player* user = Member(scope, cube.selected); user && user->HasAura(Grasp)
                        && instance->GetGuid(cube.guid.GetCounter()) == user->GetObjectGuid())
                    {
                        picked.push_back(cube.selected);
                        kept[ci] = true;
                        continue;
                    }
                Player* selected = AvailableCubeUser(scope, raid, cube.selected, !raid.nova, true);
                if (!selected || cube.RouteBlocked(cube.selected)
                    || std::find(picked.begin(), picked.end(), cube.selected) != picked.end()) continue;
                picked.push_back(cube.selected);
                kept[ci] = true;
            }
            // Pass 2: assign cubes that have no retained user.
            for (unsigned ci = 0; ci < raid.cubes.size() && ci < kept.size(); ++ci)
            {
                if (kept[ci]) continue;
                Cube& cube = raid.cubes[ci];
                auto assign = [&](uint32 value)
                {
                    if (value != cube.selected)
                        sLog.outError("[MAG-CUBE-SELECT] cube=%u round=%u old=%u new=%u window=%u novaRemaining=%u",
                            ci, raid.round, cube.selected, value, uint32(window), raid.novaRemaining);
                    cube.selected = value;
                };
                if (!window)
                {
                    assign(0);
                    continue;
                }
                unsigned preferred = raid.round % 2;
                auto const* first = Role(raid, cube.users[0]);
                auto const* second = Role(raid, cube.users[1]);
                if (first && second && !first->human && !second->human
                    && BossHealSlot(raid, cube.users[preferred]) >= 0
                    && BossHealSlot(raid, cube.users[1 - preferred]) < 0)
                    preferred = 1 - preferred;
                uint32 pick = 0;
                for (uint32 candidate : {cube.users[preferred], cube.users[1 - preferred]})
                    if (candidate && !cube.RouteBlocked(candidate)
                        && std::find(picked.begin(), picked.end(), candidate) == picked.end()
                        && AvailableCubeUser(scope, raid, candidate, false, true))
                    {
                        pick = candidate;
                        break;
                    }
                if (!pick)
                {
                    // Backup coverage: when both rota users are dead/exhausted/blocked
                    // (live-22/24/26 round 1 had only 3/5 cubes), pick the closest
                    // available bot to this cube, preferring members without a primary
                    // cube and non-tanks. Never select the same bot twice per refresh.
                    float best = 0.f;
                    for (Duty const& d : raid.duties)
                    {
                        if (d.guid == cube.users[0] || d.guid == cube.users[1]) continue;
                        if (cube.RouteBlocked(d.guid)) continue;
                        if (std::find(picked.begin(), picked.end(), d.guid) != picked.end()) continue;
                        Player* candidate = AvailableCubeUser(scope, raid, d.guid);
                        if (!candidate || candidate->isRealPlayer()) continue;
                        float distance = (Position(candidate) - cube.station).squaredLength();
                        if (d.cube >= 0) distance += 10000.f;
                        if (d.tank >= 0) distance += 2500.f;
                        if (BossHealSlot(raid, d.guid) >= 0) distance += 10000.f;
                        if (!pick || distance < best)
                        {
                            pick = d.guid;
                            best = distance;
                        }
                    }
                }
                assign(pick);
                if (pick) picked.push_back(pick);
            }
            if (raid.notify && (window || raid.window))
                for (Cube& cube : raid.cubes)
                {
                    Duty const* user = Role(raid, cube.selected);
                    uint32 const manual = user && user->human ? user->guid : 0;
                    if (manual != cube.notified || !window)
                    {
                        if (cube.notified && window)
                        {
                            Player* previous = Member(scope, cube.notified);
                            if (previous && !previous->HasAura(Grasp))
                                raid.notify(scope, cube.notified, "【玛瑟里顿】本轮已换人，请勿再点魔方。");
                        }
                        cube.notified = manual;
                        cube.clickPrompt = false;
                        if (manual && !nova)
                            raid.notify(scope, manual, "【玛瑟里顿】这轮你点。从入口面向场内，去"
                                + CubePlace(cube) + "的魔方旁，等提示再点。");
                    }
                    if (manual && nova && !cube.clickPrompt)
                    {
                        cube.clickPrompt = true;
                        raid.notify(scope, manual, "【玛瑟里顿】现在右键点击" + CubePlace(cube)
                            + "的魔方，保持引导直到首领被束缚！");
                    }
                }
            raid.window = window;
            {
                // 验收 3 证据：30166 层数、30168 笼、魔方选择/使用（5s 节流）。
                std::string const stateKey = "cubestate:"
                    + std::to_string(reinterpret_cast<std::uintptr_t>(scope->GetMap())) + ":"
                    + std::to_string(scope->GetGroup() ? scope->GetGroup()->GetId() : 0);
                if (ThrottleLog(stateKey, now, 5000))
                {
                    uint32 shadowGrasp = 0, graspUsers = 0, selected = 0;
                    if (Creature* boss = AliveCreature(scope, raid.boss)) shadowGrasp = boss->GetAuraCount(ShadowGrasp);
                    for (Duty const& d : raid.duties)
                        if (Player* p = Member(scope, d.guid); p && p->HasAura(Grasp)) ++graspUsers;
                    for (Cube const& c : raid.cubes) if (c.selected) ++selected;
                    sLog.outError("[MAG-CUBE-STATE] round=%u nova=%u cage=%u shadowGrasp=%u graspUsers=%u selected=%u novaRemaining=%u",
                        raid.round, uint32(raid.nova), uint32(raid.caged), shadowGrasp, graspUsers, selected, raid.novaRemaining);
                }
            }
        }

        bool RaidInside(Player* scope, Raid const& raid)
        {
            auto const* door = scope->GetMap()->GetGameObject(raid.door);
            size_t present = 0;
            for (auto const& slot : scope->GetGroup()->GetMemberSlots())
            {
                Player* member = Member(scope, slot.guid.GetCounter());
                if (member && member->IsGameMaster()) continue;
                if (!member || !Role(raid, slot.guid.GetCounter()) || !Inside(member, door)
                    || !encounterpull::ResourceReady(member->GetHealth(), member->GetMaxHealth()))
                    return false;
                ++present;
            }
            return present == raid.duties.size();
        }

        bool OpeningReady(Player* scope, Raid const& raid)
        {
            if (!RaidInside(scope, raid)) return false;
            for (unsigned tank = 1; tank < raid.tanks.size(); ++tank)
            {
                Player* member = Member(scope, raid.tanks[tank]);
                Creature* add = AliveCreature(scope, raid.adds[FirstAdd[tank]]);
                if (!member || !add || !member->IsWithinLOSInMap(add)) return false;
                Point const& seat = raid.openingTankSeats[tank];
                if (member->isRealPlayer() ? !member->IsWithinDistInMap(add, 10.f)
                    : !partypos::ReachedPoint2d(member, seat.x, seat.y, SeatTolerance))
                    return false;
            }
            for (Duty const& duty : raid.duties)
                if (duty.openingDpsSeat)
                {
                    Player* member = Member(scope, duty.guid);
                    Point const& seat = *duty.openingDpsSeat;
                    if (!member || !partypos::ReachedPoint2d(member, seat.x, seat.y, SeatTolerance))
                    {
                        if (ThrottleLog("mag-open-" + std::to_string(scope->GetInstanceId()), WorldTimer::tickTime(), 5000))
                            sLog.outString("[MAG-OPEN] inst=%u waiting=position guid=%u", scope->GetInstanceId(), duty.guid);
                        return false;
                    }
                }
            return true;
        }

        bool PrepareBoss(Raid const& raid, uint32 releaseRemaining)
        {
            return !raid.released && (!raid.tankHasAdds[0]
                || (releaseRemaining && releaseRemaining <= BossPreparationMs));
        }

        bool CanMoveBoss(Creature& boss, Player const& tank, bool carrying)
        {
            // 解封后的原生怒吼阶段仍是被动，选中主坦也不会开始追击。
            UnitAI const* ai = boss.AI();
            return ai && ai->HasReactState(REACT_AGGRESSIVE) && boss.GetVictim() == &tank
                && (carrying || tanksplit::HasSecuredMob(boss, tank, tanksplit::ThreatLead(boss, tank)));
        }

        Creature* AddFocus(Player* scope, Raid const& raid, unsigned tank)
        {
            Creature* first = nullptr;
            Creature* weakest = nullptr;
            float lowestLead = tanksplit::kMinimumThreatLead;
            for (unsigned i = FirstAdd[tank]; i < raid.adds.size() && TankForAdd[i] == tank; ++i)
                if (Creature* add = AliveCreature(scope, raid.adds[i]))
                {
                    if (!first) first = add;
                    if (add->GetVictim() != scope) return add;
                    float const lead = tanksplit::ThreatLead(*add, *scope);
                    if (lead < lowestLead && scope->CanReachWithMeleeAttack(add)
                        && scope->IsWithinLOSInMap(add, true))
                    {
                        weakest = add;
                        lowestLead = lead;
                    }
                }
            return weakest ? weakest : first;
        }

        // 指派坦克死亡/失效后，空闲的存活坦克依次接管遗留导魔者；已被某位存活坦克
        // 拉住的孤儿不抢（是否接手由 TankSplit 的负载判据处理）。本坦自己的存活 add
        // 优先，因此接管只在没有本场指派目标的空档发生。
        Creature* TakeoverAdd(Player* scope, Raid const& raid, unsigned tank)
        {
            std::array<Creature*, 5> orphans{};
            unsigned count = 0;
            for (unsigned i = 0; i < raid.adds.size(); ++i)
            {
                Creature* add = AliveCreature(scope, raid.adds[i]);
                if (!add || Member(scope, raid.tanks[TankForAdd[i]])) continue;
                Unit* victim = add->GetVictim();
                if (victim && victim->GetTypeId() == TYPEID_PLAYER)
                {
                    Player* holder = static_cast<Player*>(victim);
                    if (holder->IsAlive() && holder->IsInWorld() && holder->GetMapId() == MapId
                        && holder->GetGroup() == scope->GetGroup() && PlayerbotAI::IsTank(holder)) continue;
                }
                orphans[count++] = add;
            }
            if (!count) return nullptr;
            unsigned slot = 0;
            for (unsigned t = 0; t < raid.tanks.size(); ++t)
            {
                if (t == tank) break;
                Player* member = Member(scope, raid.tanks[t]);
                if (!member) continue;
                bool busy = AddFocus(scope, raid, t) != nullptr;
                if (!busy)
                    for (ObjectGuid guid : raid.adds)
                        if (Creature* add = AliveCreature(scope, guid); add && add->GetVictim() == member)
                        { busy = true; break; }
                if (!busy) ++slot;
            }
            if (slot >= count) return nullptr; // 排在前面且空闲的坦克会接管，本坦不重复抢
            return orphans[slot];
        }

        bool Redirecting(Player* hunter, Player* tank);

        Creature* Focus(Player* scope, Raid const& raid, Duty const& duty)
        {
            if (duty.tank >= 0)
            {
                if (raid.released && duty.tank == 0) return AliveCreature(scope, raid.boss);
                if (Creature* own = AddFocus(scope, raid, unsigned(duty.tank))) return own;
                if (Creature* orphan = TakeoverAdd(scope, raid, unsigned(duty.tank))) return orphan;
                if (raid.released && !Member(scope, raid.tanks[0]))
                    return AliveCreature(scope, raid.boss);
                return nullptr;
            }
            // 已分配猎人的误导窗口：攻击自己引导的那只 add，让转移的仇恨落在指定副坦
            // 负责的怪上（否则误导仇恨会被带到当前焦点怪，可能把 1T 的怪拉给 2T/3T）。
            if (duty.hunter >= 0)
            {
                unsigned const index = HunterAdd[unsigned(duty.hunter)];
                if (Player* tank = Member(scope, raid.tanks[TankForAdd[index]]);
                    tank && Redirecting(scope, tank))
                    if (Creature* add = AliveCreature(scope, raid.adds[index])) return add;
            }
            return raid.focusAdd >= 0 ? AliveCreature(scope, raid.adds[unsigned(raid.focusAdd)]) : AliveCreature(scope, raid.boss);
        }

        void Select(PlayerbotAI* ai, Unit* target, Raid* raid = nullptr)
        {
            Player* bot = ai->GetBot();
            if (bot->GetVictim() != target)
            {
                dpsfsm::SuspendOffense(bot);
                if (target && !bot->Attack(target, ai->IsMelee(bot)) && raid) ++raid->dpsAttackFail;
            }
            ObjectGuid const guid = target ? target->GetObjectGuid() : ObjectGuid();
            ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(guid);
            if (bot->GetSelectionGuid() != guid) bot->SetSelectionGuid(guid);
        }

        void Hold(Player* bot)
        {
            auto& motion = *bot->GetMotionMaster();
            if (motion.OwnsBotMovement(PositionOwner)) motion.StopOwnedBotMovement(PositionOwner);
            motion.HoldBotPosition(PositionOwner);
        }

        bool Move(Player* bot, Raid& raid, Duty& duty, Point const& goal, Unit* face = nullptr,
            bool carryBoss = false, char const** routeFailure = nullptr)
        {
            auto& motion = *bot->GetMotionMaster();
            MotionMaster::MovementScope owner(motion, PositionOwner);
            if (!motion.ReserveBotMovement(PositionOwner) || !bot->GetPlayerbotAI()->CanMove()) return false;
            uint32 const now = WorldTimer::tickTime();
            if (!bot->movespline->Finalized() && duty.spline == bot->movespline->GetId())
            {
                if (duty.hazardVersion == raid.hazardVersion && (duty.goal - goal).squaredLength() <= 0.0625f)
                    return true;
                if (duty.hazardVersion != raid.hazardVersion)
                {
                    auto const& spline = bot->movespline->_Spline();
                    Movement::PointsArray remaining{bot->movespline->ComputePosition()};
                    for (int32 i = bot->movespline->GetRawPathIndex() + 1; i <= spline.last(); ++i)
                        remaining.push_back(spline.getPoint(i));
                    if (!botmove::HazardPathSafe(bot, botmove::RouteHazards(bot), remaining))
                        motion.StopOwnedBotMovement(PositionOwner);
                    else if ((duty.goal - goal).squaredLength() <= 0.0625f)
                    {
                        duty.hazardVersion = raid.hazardVersion;
                        return true;
                    }
                }
            }
            if (int32(now - duty.retryAt) < 0 || !movementplanning::Frame::Allowed() || !raid.budget.Take(duty.guid, now)) return false;
            duty.retryAt = now + 450;
            auto const end = carryBoss ? ai::spread::RouteEnd::Advance : ai::spread::RouteEnd::Exact;
            std::function<bool(Movement::PointsArray const&)> progress;
            if (carryBoss)
                progress = [&goal](Movement::PointsArray const& path)
                {
                    // Accept partial ground paths only when they advance toward the tank seat.
                    auto distance = [&goal](G3D::Vector3 const& p) { return std::hypot(p.x - goal.x, p.y - goal.y); };
                    return path.size() >= 2 && distance(path.back()) < distance(path.front());
                };
            char const* failure = nullptr;
            if (!encounterposition::MoveToPoint(bot, {goal.x, goal.y, goal.z}, progress, face, 1.f,
                false, &failure, end, nullptr, !carryBoss))
            {
                if (routeFailure) *routeFailure = failure;
                if (carryBoss && ThrottleLog("bosscarry:" + std::to_string(duty.guid), now, 2000))
                    sLog.outError("[MAG-BOSS-CARRY] bot=%s blocked=%s at=%.2f,%.2f,%.2f",
                        bot->GetName(), failure ? failure : "route", bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                return false;
            }
            duty.goal = goal;
            duty.hazardVersion = raid.hazardVersion;
            duty.spline = bot->movespline->GetId();
            return true;
        }

        bool Settle(Player* bot, Raid& raid, Duty& duty, Point const& goal, Creature* face = nullptr)
        {
            if (partypos::ReachedPoint2d(bot, goal.x, goal.y, SeatTolerance))
            {
                Hold(bot);
                return false;
            }
            return Move(bot, raid, duty, goal, face);
        }

        bool EmergencyCubeClick(Player* bot, Raid const& raid)
        {
            if (!raid.nova || raid.stopCubeChannels) return false;
            auto const* duty = Role(raid, bot->GetGUIDLow());
            return duty && duty->emergencyCubeRound == raid.round
                && std::any_of(raid.cubes.begin(), raid.cubes.end(),
                    [&](Cube const& cube) { return cube.selected == duty->guid; });
        }

        hazard::Hazard const* BlockingHazard(Player* bot, Raid const& raid, Point const& point, bool ignoreDebris = false)
        {
            // The zone snapshot is shared. Actor body width is applied by the
            // shared hazard collector when solving or admitting actual paths.
            for (hazard::Hazard const& hazard : raid.hazards)
            {
                if (ignoreDebris && hazard.spell == DebrisWarning) continue;
                if (std::abs(point.z - hazard.z) <= 3.f
                    && std::hypot(point.x - hazard.x, point.y - hazard.y) <= hazard::Reach(hazard) + bot->GetObjectBoundingRadius())
                    return &hazard;
            }
            return nullptr;
        }

        bool SafeAt(Player* bot, Raid const& raid, Point const& point)
        {
            return !BlockingHazard(bot, raid, point);
        }

        bool PositionInterrupter(Player* bot, Raid& raid, Duty& duty)
        {
            if (duty.tank >= 0 || duty.interruptRange <= 0.f || raid.focusAdd < 0) return false;
            unsigned first = unsigned(raid.focusAdd);
            unsigned const group = TankForAdd[first];
            Player* patient = duty.healer ? AssignedPatient(bot) : nullptr;
            if (patient && patient->GetGUIDLow() != raid.tanks[group])
            {
                // A healer working another triangle can cover the casts at that tank's feet.
                Duty* tank = Role(raid, patient->GetGUIDLow());
                if (!tank || tank->tank < 0 || !raid.tankHasAdds[unsigned(tank->tank)]) return false;
                first = FirstAdd[unsigned(tank->tank)];
            }
            unsigned const firstInGroup = FirstAdd[TankForAdd[first]];
            unsigned const other = first == firstInGroup ? firstInGroup + 1 : firstInGroup;
            Creature* primary = AliveCreature(bot, raid.adds[first]);
            Creature* partner = firstInGroup ? AliveCreature(bot, raid.adds[other]) : nullptr;
            if (!primary) std::swap(primary, partner);
            if (!primary) return false;

            float const range = duty.interruptRange - SeatTolerance;
            auto inRange = [&](Point const& from, Creature* target)
            {
                return !target || (from - Position(target)).length() <= range;
            };
            Point const at = Position(bot);
            if (inRange(at, primary) && inRange(at, partner)
                && bot->IsWithinLOSInMap(primary, true) && (!partner || bot->IsWithinLOSInMap(partner, true)))
            {
                if (!duty.healer) Hold(bot);
                return false;
            }
            if (bot->IsNonMeleeSpellCasted(false, false, true)
                || (duty.healer && dpsfsm::HasPendingEmergencyHeal(bot->GetPlayerbotAI()))) return false;
            Point const primaryPosition = Position(primary);
            Point const center = partner ? (primaryPosition + Position(partner)) * 0.5f : primaryPosition;
            bool const coverPair = inRange(center, primary);
            Point const anchor = coverPair ? center : primaryPosition;
            Point offset = at - anchor;
            offset.z = 0.f;
            float const reach = range - (anchor - primaryPosition).length();
            if (offset.length() > reach) offset = offset.direction() * reach;
            Point goal = Ground(bot, anchor + offset);
            if (!primary->IsWithinLOS(goal.x, goal.y, goal.z, true)
                || (coverPair && partner && !partner->IsWithinLOS(goal.x, goal.y, goal.z, true)))
                goal = Ground(bot, anchor);
            if ((patient && (goal - Position(patient)).length() > 35.f) || !SafeAt(bot, raid, goal)) return false;
            return Settle(bot, raid, duty, goal, primary);
        }

        bool KnockbackSafe(Player* bot, Raid& raid, Creature* boss, Point const& point)
        {
            if (!boss || raid.hazards.empty()) return true;
            if (!raid.knockbackRange)
                if (SpellEntry const* spell = sSpellTemplate.LookupEntry<SpellEntry>(QuakeKnockback))
                    for (unsigned i = 0; i < MAX_EFFECT_INDEX; ++i)
                        if (spell->Effect[i] == SPELL_EFFECT_KNOCK_BACK)
                        {
                            auto const max = Movement::TraceKnockbackLanding(0, 0, 0, 0,
                                spell->EffectMiscValue[i] * 0.1f,
                                boss->CalculateSpellEffectValue(bot, spell, SpellEffectIndex(i), nullptr, true) * 0.1f,
                                [](auto const&, auto const&) { return 1.f; });
                            raid.knockbackRange = std::hypot(max.x, max.y);
                            break;
                        }
            if (!raid.knockbackRange) return true;
            auto checks = [&](WorldObject const& source)
            {
                Point const from = Position(&source);
                Point const offset(point.x - from.x, point.y - from.y, 0.f);
                float const len = offset.length();
                Point const direction = len > 0.01f ? offset / len : Point(1.f, 0.f, 0.f);
                float const size = bot->GetObjectBoundingRadius();
                for (hazard::Hazard const& hazard : raid.hazards)
                {
                    if (hazard.spell != Fire || std::abs(hazard.z - point.z) > 3.f) continue;
                    Point const delta(hazard.x - point.x, hazard.y - point.y, 0.f);
                    float const along = std::clamp(delta.dot(direction), 0.f, raid.knockbackRange);
                    float const radius = hazard::Reach(hazard) + size;
                    if ((delta - direction * along).squaredLength() >= radius * radius) continue;
                    float x = point.x + direction.x * raid.knockbackRange, y = point.y + direction.y * raid.knockbackRange;
                    float z = point.z + size;
                    boss->GetMap()->GetHitPosition(point.x, point.y, z, x, y, z, -size);
                    float const reach = std::hypot(x - point.x, y - point.y);
                    // Actual knockback travel is often shorter than the predicted range
                    // (live-37: ~6.6y vs ~10.4y); test several fractions so the real
                    // landing also stays outside the fire (nearestFire was 6.2).
                    for (float frac : {0.5f, 0.65f, 0.8f, 1.0f})
                    {
                        float const lx = point.x + direction.x * reach * frac;
                        float const ly = point.y + direction.y * reach * frac;
                        if (std::hypot(hazard.x - lx, hazard.y - ly) < radius) return false;
                    }
                }
                return true;
            };
            if (!checks(*boss)) return false;
            for (ObjectGuid guid : raid.quakeTriggers)
                if (Creature* trigger = AliveCreature(bot, guid);
                    trigger && trigger->HasAura(30657) && !checks(*trigger))
                    return false;
            return true;
        }

        Point Sidestep(Player* bot, Raid& raid, Creature* boss, Point const& from)
        {
            // Search all directions around the bot: knockback may come from the boss or
            // from one of the quake triggers (17474), so a fixed perpendicular offset to
            // the boss often left the predicted landing inside the same fire patch.
            for (float distance : {3.f, 5.f, 8.f, 12.f})
                for (unsigned step = 0; step < 16; ++step)
                {
                    float const angle = float(step) * (2.f * 3.14159265f / 16.f);
                    Point point(from.x + distance * std::cos(angle), from.y + distance * std::sin(angle), from.z);
                    if (partypos::TerrainOK(bot->GetMap(), from.z, point.x, point.y, point.z)
                        && SafeAt(bot, raid, point) && KnockbackSafe(bot, raid, boss, point))
                        return point;
                }
            return from;
        }

        Point CubePosition(Cube const& cube, float distance, float turn)
        {
            float const angle = std::atan2(CenterY - cube.station.y, CenterX - cube.station.x) + turn;
            return cube.station + Point(distance * std::cos(angle), distance * std::sin(angle), 0.f);
        }

        std::vector<Point> CubeInteractionPoints(GameObject* go)
        {
            std::vector<Point> out;
            if (!go) return out;
            GameObjectInfo const* info = go->GetGOInfo();
            GameObjectDisplayInfoEntry const* display = info
                ? sGameObjectDisplayInfoStore.LookupEntry(info->displayId) : nullptr;
            if (!display) return out;
            float const scale = go->GetObjectScale();
            float const radius = go->GetInteractionDistance();
            QuaternionData const rotation = go->GetWorldRotation();
            G3D::Quat const quat(rotation.x, rotation.y, rotation.z, rotation.w);
            G3D::CoordinateFrame const frame{{quat}, {go->GetPositionX(), go->GetPositionY(), go->GetPositionZ()}};
            float const minX = display->minX * scale - radius + 0.15f, maxX = display->maxX * scale + radius - 0.15f;
            float const minY = display->minY * scale - radius + 0.15f, maxY = display->maxY * scale + radius - 0.15f;
            float const z = (display->minZ + display->maxZ) * scale * 0.5f;
            for (float x : {minX, maxX, (minX + maxX) * 0.5f})
                for (float y : {minY, maxY, (minY + maxY) * 0.5f})
                {
                    Point point = frame.pointToWorldSpace({x, y, z});
                    point.z = go->GetPositionZ();
                    if (go->IsAtInteractDistance(::Position(point.x, point.y, point.z), radius))
                        out.push_back(point);
                }
            return out;
        }

        CubeAction CubeStandby(Player* bot, Raid& raid, Duty& duty, Creature* boss)
        {
            // Damage dealers use their normal combat positions until selected for Nova.
            bool const healer = duty.guid == raid.entranceHealer;
            bool const freeTank = duty.tank > 0 && !Focus(bot, raid, duty);
            if (!healer && !freeTank) return CubeAction::None;

            unsigned const station = healer || duty.cube < 0 ? EntranceCube : unsigned(duty.cube);
            Cube const& cube = raid.cubes[station];
            bool const primary = cube.users[0] == duty.guid;
            float const distance = healer ? EntranceHealRadius : CubeStandbyRadius;
            float const spread = healer ? 0.f : (primary ? CubeUserSpread : -CubeUserSpread);
            unsigned const approaches = healer ? 5 : CubeTurns.size();
            for (unsigned offset = 0; offset < approaches; ++offset)
            {
                unsigned const candidate = (duty.standbyApproach + offset) % approaches;
                Point goal = CubePosition(cube, distance, spread + CubeTurns[candidate]);
                if (!partypos::TerrainOK(bot->GetMap(), cube.station.z, goal.x, goal.y, goal.z)
                    || !SafeAt(bot, raid, goal) || !KnockbackSafe(bot, raid, boss, goal)) continue;
                if (partypos::ReachedPoint2d(bot, goal.x, goal.y, SeatTolerance))
                {
                    Hold(bot);
                    duty.standbyApproach = candidate;
                    return CubeAction::Waiting;
                }
                uint32 const retry = duty.retryAt;
                if (Move(bot, raid, duty, goal))
                    duty.standbyApproach = candidate;
                else if (duty.retryAt != retry)
                    duty.standbyApproach = (candidate + 1) % approaches;
                return CubeAction::Busy;
            }
            return CubeAction::None;
        }

        bool ClickReadyCubes(Player* scope, Raid& raid, Creature* boss)
        {
            struct Click
            {
                Player* user = nullptr;
                GameObject* cube = nullptr;
            };
            std::array<Click, 5> clicks{};
            auto* instance = Instance(scope);
            uint32 const now = WorldTimer::tickTime();
            for (unsigned i = 0; i < raid.cubes.size(); ++i)
            {
                Cube const& cube = raid.cubes[i];
                GameObject* go = scope->GetMap()->GetGameObject(cube.guid);
                if (!go || !go->IsSpawned()) return false;
                Player* lastUser = scope->GetMap()->GetPlayer(instance->GetGuid(go->GetGUIDLow()));
                if (SpellAuraHolder const* grasp = lastUser ? lastUser->GetSpellAuraHolder(Grasp) : nullptr)
                {
                    if (int32(grasp->GetAuraApplyMSTime() - raid.novaMapTime) < 0) return false;
                    continue; // This cube already has a channel for this Nova, including manual clicks.
                }
                Player* user = AvailableCubeUser(scope, raid, cube.selected);
                if (!user || user->isRealPlayer() || !user->movespline->Finalized()
                    || cube.RouteBlocked(cube.selected) || (cube.lastClick && now - cube.lastClick < 350)
                    || go->HasFlag(GAMEOBJECT_FLAGS, GO_FLAG_IN_USE | GO_FLAG_NO_INTERACT)
                    || go->GetSpellForLock(user) || !go->CanUseNow(user) || !go->IsAtInteractDistance(user))
                    return false;
                Point const here = Position(user);
                if (BlockingHazard(user, raid, here, EmergencyCubeClick(user, raid))
                    || !KnockbackSafe(user, raid, boss, here)) return false;
                clicks[i] = {user, go};
            }

            // Submit all ready bot clicks in this map update, with no per-bot AI delay between them.
            for (unsigned i = 0; i < clicks.size(); ++i)
            {
                auto const& [user, go] = clicks[i];
                if (!user) continue;
                dpsfsm::SuspendOffense(user);
                user->InterruptNonMeleeSpells(false);
                WorldPacket use(CMSG_GAMEOBJ_USE, 8);
                use << go->GetObjectGuid();
                user->GetSession()->HandleGameObjectUseOpcode(use);
                raid.cubes[i].lastClick = now;
                sLog.outError("[MAG-CUBE] bot=%s guid=%u cube=%u gameObject=%u selected=%u round=%u novaRemaining=%u grasp=%u",
                    user->GetName(), user->GetGUIDLow(), i, go->GetGUIDLow(), raid.cubes[i].selected, raid.round,
                    raid.novaRemaining, uint32(user->HasAura(Grasp)));
            }
            return true;
        }

        CubeAction CubeTurn(PlayerbotAI* ai, Raid& raid, Duty& duty, Creature* boss)
        {
            // A backup user may be selected for a cube other than its primary duty.
            int cubeIndex = -1;
            for (unsigned i = 0; i < raid.cubes.size(); ++i)
                if (raid.cubes[i].selected == duty.guid)
                {
                    cubeIndex = int(i);
                    break;
                }
            if (cubeIndex < 0) cubeIndex = duty.cube;
            if (cubeIndex < 0 || !raid.window) return CubeAction::None;
            if (raid.nova && raid.stopCubeChannels) return CubeAction::None;
            Player* bot = ai->GetBot();
            if (!AvailableCubeUser(bot, raid, duty.guid)) return CubeAction::None;
            Cube& cube = raid.cubes[unsigned(cubeIndex)];
            if (cube.RouteBlocked(duty.guid)) return CubeAction::None;
            GameObject* go = bot->GetMap()->GetGameObject(cube.guid);
            if (!go) return CubeAction::None;
            uint32 const now = WorldTimer::tickTime();
            Point const here = Position(bot);
            if (cube.selected != duty.guid) return CubeAction::None;
            if (duty.approachCube != cubeIndex || duty.approachRound != raid.round
                || duty.approachHazardVersion != raid.hazardVersion)
            {
                duty.approachCube = cubeIndex;
                duty.approachRound = raid.round;
                duty.approachHazardVersion = raid.hazardVersion;
                duty.approach = 0;
                duty.failedApproaches = 0;
            }
            if (go->IsAtInteractDistance(bot)
                && !BlockingHazard(bot, raid, here, EmergencyCubeClick(bot, raid))
                && KnockbackSafe(bot, raid, boss, here))
            {
                duty.failedApproaches = 0;
                Hold(bot);
                if (!raid.nova) return CubeAction::Waiting;
                return cube.selected == duty.guid && ClickReadyCubes(bot, raid, boss)
                    ? CubeAction::Busy : CubeAction::Waiting;
            }

            // Cube runners use the whole preparation window and the shared obstacle planner.
            movementplanning::Frame planning(true);
            std::vector<Point> candidates;
            std::vector<Point> debrisCandidates;
            bool covered = false;
            for (Point goal : CubeInteractionPoints(go))
            {
                if (!partypos::TerrainOK(bot->GetMap(), cube.station.z, goal.x, goal.y, goal.z)
                    || !go->IsAtInteractDistance(::Position(goal.x, goal.y, goal.z), go->GetInteractionDistance()))
                    continue;
                if (!KnockbackSafe(bot, raid, boss, goal))
                {
                    covered = true;
                    continue;
                }
                if (auto const* hazard = BlockingHazard(bot, raid, goal))
                {
                    covered = true;
                    if (hazard->spell == DebrisWarning && !BlockingHazard(bot, raid, goal, true))
                        debrisCandidates.push_back(goal);
                }
                else
                    candidates.push_back(goal);
            }
            // Only an active Nova justifies taking the debris risk.
            if (candidates.empty() && !debrisCandidates.empty() && raid.nova && cube.selected == duty.guid)
            {
                if (duty.emergencyCubeRound != raid.round)
                {
                    duty.emergencyCubeRound = raid.round;
                    duty.approach = duty.failedApproaches = 0;
                    sLog.outError("[MAG-CUBE-EMERGENCY] bot=%s cube=%u round=%u safePoints=0",
                        bot->GetName(), unsigned(cubeIndex), raid.round);
                }
                candidates = std::move(debrisCandidates);
            }
            else if (duty.emergencyCubeRound == raid.round)
            {
                duty.emergencyCubeRound = std::numeric_limits<uint32>::max();
                duty.approach = duty.failedApproaches = 0;
            }
            if (candidates.empty() && covered)
            {
                Hold(bot);
                if (ThrottleLog("cubecovered:" + std::to_string(duty.guid), now, 1000))
                    sLog.outError("[MAG-CUBE-COVERED] bot=%s cube=%u round=%u",
                        bot->GetName(), unsigned(cubeIndex), raid.round);
                return CubeAction::Waiting;
            }
            unsigned const approaches = unsigned(candidates.size());
            if (approaches)
            {
                unsigned const candidate = duty.approach % approaches;
                Point const& goal = candidates[candidate];
                uint32 const retry = duty.retryAt;
                char const* failure = nullptr;
                if (Move(bot, raid, duty, goal, nullptr, false, &failure))
                    duty.failedApproaches = 0;
                else if (duty.retryAt != retry && failure && std::string_view(failure) != "movement-owner"
                    && std::string_view(failure) != "planning-deferred" && std::string_view(failure) != "spline-launch")
                {
                    if (ThrottleLog("cubeapproach:" + std::to_string(duty.guid), now, 1000))
                        sLog.outError("[MAG-CUBE-ROUTE] bot=%s cube=%u reason=%s goal=%.2f,%.2f,%.2f",
                            bot->GetName(), unsigned(cubeIndex), failure, goal.x, goal.y, goal.z);
                    duty.approach = (candidate + 1) % approaches;
                    ++duty.failedApproaches;
                }
                if (duty.failedApproaches < approaches)
                {
                    if (raid.nova) dpsfsm::SuspendOffense(bot);
                    return CubeAction::Busy;
                }
            }
            {
                std::lock_guard<std::mutex> cubeSelectionLock(CubeSelectionMutex());
                cube.blockedUsers.push_back(duty.guid);
            }
            // Refresh reuses the raid-wide assignment, preserving other cubes' users.
            return CubeAction::None;
        }

        bool Redirecting(Player* hunter, Player* tank)
        {
            return tank && hunter->HasAura(Misdirection)
                && hunter->getHostileRefManager().GetThreatRedirectionTarget() == tank;
        }

        bool Redirect(PlayerbotAI* ai, Raid& raid, Duty& duty)
        {
            if (duty.hunter < 0) return false;
            Player* bot = ai->GetBot();
            unsigned const index = HunterAdd[unsigned(duty.hunter)];
            Creature* add = AliveCreature(bot, raid.adds[index]);
            Player* tank = Member(bot, raid.tanks[TankForAdd[index]]);
            if (!tank || !add || add->GetVictim() == tank) return false;
            Point const position = Position(add);
            Point const inward = Point(CenterX - position.x, CenterY - position.y, 0.f).direction();
            Point const goal = Ground(bot, position + inward * 24.f);
            if (!raid.started)
            {
                Settle(bot, raid, duty, goal, add);
                return true;
            }
            if (!bot->IsWithinDistInMap(add, 31.f) || bot->IsWithinDistInMap(add, 8.f) || !bot->IsWithinLOSInMap(add))
            {
                Settle(bot, raid, duty, goal, add);
                return true;
            }
            if (!Redirecting(bot, tank))
            {
                if (!bot->IsWithinDistInMap(tank, 33.f) || !bot->IsWithinLOSInMap(tank))
                {
                    Point const receiver = Position(tank);
                    Point const offset(position.x - receiver.x, position.y - receiver.y, 0.f);
                    Settle(bot, raid, duty, Ground(bot, receiver + offset.direction() * std::min(24.f, offset.length() * 0.5f)), add);
                    return true;
                }
                return ai->CastSpell(Misdirection, tank, nullptr, false);
            }
            return misdirection::Shoot(ai,tank,add);
        }

        bool PrepareAbyssalCast(PlayerbotAI* ai, Unit* target, uint32 spellId)
        {
            Player* bot = ai->GetBot();
            if (ai->IsJumping() || bot->IsFalling())
            {
                botcasttrace::Record(bot, spellId, target->GetGUIDLow(), "prepare-jumping-or-falling");
                return false;
            }
            if (!botmove::Hold(bot, PositionOwner))
            {
                botcasttrace::Record(bot, spellId, target->GetGUIDLow(), "prepare-movement-owner");
                return false;
            }
            if (sServerFacade.isMoving(bot) || !bot->movespline->Finalized())
            {
                botcasttrace::Record(bot, spellId, target->GetGUIDLow(), "prepare-stop-moving");
                MotionMaster::MovementScope owner(*bot->GetMotionMaster(), PositionOwner);
                ai->StopMoving();
                return false;
            }
            if (sServerFacade.IsInFront(bot, target, sPlayerbotAIConfig.sightDistance, CAST_ANGLE_IN_FRONT)) return true;
            botcasttrace::Record(bot, spellId, target->GetGUIDLow(), "prepare-face-target");
            botmove::Face(bot, target);
            return false;
        }

        bool ControlAbyssal(PlayerbotAI* ai, Raid& raid, Duty& duty)
        {
            Player* bot = ai->GetBot();
            uint32 const now = WorldTimer::tickTime();
            if (bot->getClass() != CLASS_WARLOCK || raid.abyssals.empty()
                || int32(now - duty.nextControl) < 0 || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
            if (int32(duty.coverUntil - now) > 0) return false;
            if (duty.controlling && !AliveCreature(bot, duty.controlling)) duty.controlling.Clear();
            if (duty.fearing && !AliveCreature(bot, duty.fearing)) duty.fearing.Clear();
            uint32 const banishSpell = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "banish")->Get();
            if (!banishSpell) return false;
            auto assignedElsewhere = [&](ObjectGuid guid)
            {
                return std::any_of(raid.duties.begin(), raid.duties.end(), [&](Duty const& warlock)
                { return warlock.guid != duty.guid && (warlock.controlling == guid || warlock.fearing == guid)
                    && Member(bot, warlock.guid); });
            };
            unsigned liveAbyssals = 0, warlocks = 0;
            for (ObjectGuid guid : raid.abyssals)
                if (AliveCreature(bot, guid)) ++liveAbyssals;
            for (Duty const& member : raid.duties)
                if (Player* player = Member(bot, member.guid); player && player->IsAlive()
                    && !member.human && player->getClass() == CLASS_WARLOCK) ++warlocks;

            Creature* banishTarget = nullptr;
            int32 shortest = std::numeric_limits<int32>::max();
            for (ObjectGuid guid : raid.abyssals)
            {
                Creature* abyssal = AliveCreature(bot, guid);
                if (!abyssal || !bot->IsWithinDistInMap(abyssal, 30.f) || !bot->IsWithinLOSInMap(abyssal)
                    || partycontrol::PendingLongControl(bot, bot, abyssal) || assignedElsewhere(guid)) continue;
                if (abyssal->HasAura(banishSpell))
                {
                    if (duty.controlling != guid) continue;
                    SpellAuraHolder* holder = abyssal->GetSpellAuraHolder(banishSpell);
                    int32 const remain = holder ? holder->GetAuraDuration() : -1;
                    if (remain >= 0 && remain < BanishRefreshMs && remain < shortest)
                    {
                        shortest = remain;
                        banishTarget = abyssal;
                    }
                    continue;
                }
                if (partycontrol::HasLongControl(abyssal)) continue;
                if (duty.controlling == guid)
                {
                    if (!abyssal->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)) banishTarget = abyssal;
                    continue;
                }
                if (!duty.controlling && !abyssal->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
                    && !partycontrol::HasLongControl(abyssal) && !banishTarget) banishTarget = abyssal;
            }

            if (banishTarget)
            {
                botcasttrace::Record(bot, banishSpell, banishTarget->GetGUIDLow(), "selected");
                if (!PrepareAbyssalCast(ai, banishTarget, banishSpell)) return true;
                duty.nextControl = now + 500;
                ObjectGuid const previous = duty.controlling;
                bool const refresh = banishTarget->HasAura(banishSpell);
                duty.controlling = banishTarget->GetObjectGuid();
                if (ai->CastSpell(banishSpell, banishTarget, nullptr, false))
                {
                    duty.coverUntil = now + 2200;
                    if (refresh) ++raid.abyssalRefreshes;
                    ++raid.abyssalCasts;
                    if (ThrottleLog("abyssal-ok:" + std::to_string(bot->GetGUIDLow()), now, 10000))
                        sLog.outError("[MAG-ABYSSAL] bot=%s spell=%u target=%u result=ok control=banish refresh=%u remain=%d casts=%u refreshes=%u abyssals=%u",
                            bot->GetName(), banishSpell, banishTarget->GetGUIDLow(), uint32(refresh), refresh ? shortest : -1,
                            raid.abyssalCasts, raid.abyssalRefreshes, uint32(raid.abyssals.size()));
                    return true;
                }
                duty.controlling = previous;
                if (ThrottleLog("abyssal-fail:" + std::to_string(bot->GetGUIDLow()), now, 10000))
                    sLog.outError("[MAG-ABYSSAL] bot=%s spell=%u target=%u result=fail control=banish refresh=%u abyssals=%u",
                        bot->GetName(), banishSpell, banishTarget->GetGUIDLow(), uint32(banishTarget->HasAura(banishSpell)),
                        uint32(raid.abyssals.size()));
            }

            if (duty.controlling && !AliveCreature(bot, duty.controlling)) duty.controlling.Clear();
            if (liveAbyssals <= warlocks) return false;
            uint32 const fearSpell = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "fear")->Get();
            if (!fearSpell) return false;

            Creature* fearTarget = nullptr;
            shortest = std::numeric_limits<int32>::max();
            for (ObjectGuid guid : raid.abyssals)
            {
                Creature* abyssal = AliveCreature(bot, guid);
                if (!abyssal || !bot->IsWithinDistInMap(abyssal, 30.f) || !bot->IsWithinLOSInMap(abyssal)
                    || partycontrol::PendingLongControl(bot, bot, abyssal) || assignedElsewhere(guid)
                    || abyssal->HasAura(banishSpell)) continue;
                SpellAuraHolder* fearAura = nullptr;
                for (auto const& application : abyssal->GetSpellAuraHolderMap())
                    if (SpellAuraHolder* holder = application.second; holder
                        && sSpellMgr.GetFirstSpellInChain(holder->GetId()) == sSpellMgr.GetFirstSpellInChain(fearSpell))
                    {
                        fearAura = holder;
                        break;
                    }
                if (fearAura)
                {
                    if (duty.fearing != guid) continue;
                    int32 const remain = fearAura->GetAuraDuration();
                    if (remain >= 0 && remain < BanishRefreshMs && remain < shortest)
                    {
                        shortest = remain;
                        fearTarget = abyssal;
                    }
                    continue;
                }
                if ((duty.fearing == guid || !duty.fearing) && !fearTarget
                    && !abyssal->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
                    && !partycontrol::HasLongControl(abyssal)) fearTarget = abyssal;
            }
            if (!fearTarget) return false;

            if (!PrepareAbyssalCast(ai, fearTarget, fearSpell)) return true;
            duty.nextControl = now + 500;
            ObjectGuid const previous = duty.fearing;
            duty.fearing = fearTarget->GetObjectGuid();
            if (!ai->CastSpell(fearSpell, fearTarget, nullptr, false))
            {
                duty.fearing = previous;
                if (ThrottleLog("abyssal-fail:" + std::to_string(bot->GetGUIDLow()), now, 10000))
                    sLog.outError("[MAG-ABYSSAL] bot=%s spell=%u target=%u result=fail control=fear refresh=%u abyssals=%u",
                        bot->GetName(), fearSpell, fearTarget->GetGUIDLow(), uint32(shortest != std::numeric_limits<int32>::max()),
                        uint32(raid.abyssals.size()));
                return false;
            }
            duty.coverUntil = now + 2200;
            ++raid.abyssalCasts;
            if (ThrottleLog("abyssal-ok:" + std::to_string(bot->GetGUIDLow()), now, 10000))
                sLog.outError("[MAG-ABYSSAL] bot=%s spell=%u target=%u result=ok control=fear refresh=%u remain=%d casts=%u refreshes=%u abyssals=%u",
                    bot->GetName(), fearSpell, fearTarget->GetGUIDLow(), uint32(shortest != std::numeric_limits<int32>::max()),
                    shortest != std::numeric_limits<int32>::max() ? shortest : -1,
                    raid.abyssalCasts, raid.abyssalRefreshes, uint32(raid.abyssals.size()));
            return true;
        }

        int AddIndex(Raid const& raid, Unit const* target)
        {
            auto const match = std::find(raid.adds.begin(), raid.adds.end(), target->GetObjectGuid());
            return match == raid.adds.end() ? -1 : int(match - raid.adds.begin());
        }

        bool MayDamage(Player* bot, Raid& raid, Duty& duty, Unit* target, bool taunt)
        {
            // Encounter admission handles assignments and phases. The attack and
            // cast paths apply the shared threat policy independently.
            bool const dps = duty.tank < 0 && !duty.healer;
            bool const counted = dps && target && target->GetEntry() != NPC_BURNING_ABYSSAL;
            if (counted) ++raid.dpsCalls;
            auto deny = [&](DpsBlock reason) -> bool
            {
                if (counted) ++raid.dpsBlock[unsigned(reason)];
                return false;
            };
            if (target->GetEntry() == NPC_BURNING_ABYSSAL) return false;
            bool const boss = target->GetObjectGuid() == raid.boss;
            int const index = boss ? -1 : AddIndex(raid, target);
            if (!boss && index < 0) return deny(BlockOther);
            if (!raid.started)
            {
                PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
                if (index >= 0 && duty.tank == int(TankForAdd[std::min<size_t>(unsigned(index), TankForAdd.size() - 1)])
                    && pull && pull->IsManualPullTarget(target)
                    && (pull->IsPullPendingToStart() || pull->HasPullStarted()) && OpeningReady(bot, raid)
                    && encounterpull::CanOpen(bot, target)) return true;
                return deny(BlockNotStarted);
            }
            if (!Inside(bot, bot->GetMap()->GetGameObject(raid.door))) return deny(BlockInside);
            unsigned const owner = boss ? 0 : TankForAdd[unsigned(index)];
            Player* assigned = Member(bot, raid.tanks[owner]);
            if (duty.tank == int(owner)) return boss ? raid.released : owner != 0 || !raid.released;
            if (duty.tank >= 0)
            {
                // 指派坦克仍在时其它坦克不抢；指派坦克死亡/失效后任意存活坦克可接手/嘲讽。
                return assigned ? false : (boss ? raid.released : true);
            }
            // Taunts are permitted only in the tank-assignment branches above.
            if (taunt) return false;
            // Assigned hunters may damage their own add during Misdirection.
            if (duty.hunter >= 0)
            {
                unsigned const redirectedAdd = HunterAdd[unsigned(duty.hunter)];
                if (Redirecting(bot, Member(bot, raid.tanks[TankForAdd[redirectedAdd]])))
                    return !boss && unsigned(index) == redirectedAdd;
            }
            if (boss ? !raid.released || raid.focusGroup >= 0
                : !IsFocusGroupAdd(raid, unsigned(index)))
                return deny(boss ? BlockBossLocked : BlockFocus);
            return true;
        }

        void HoldOutside(Player* bot, Raid* raid, GameObject const& door)
        {
            dpsfsm::SuspendOffense(bot);
            Hold(bot);
            if (!raid || raid->doorWarning) return;
            raid->doorWarning = true;
            std::string warning = "战斗门已关，门外等待开门";
            for (auto const& slot : bot->GetGroup()->GetMemberSlots())
                if (Player* player = Member(bot, slot.guid.GetCounter()); player && !Inside(player, &door))
                    warning += " " + std::string(player->GetName());
            Announce(bot, warning);
        }

        Point WaitingAt(Player* bot, Cube const& cube)
        {
            Point const dir = Point(CenterX - cube.station.x, CenterY - cube.station.y, 0).direction();
            return Ground(bot, cube.station + 4.f * dir);
        }

        bool NearBacklineCube(Point const& point, Point const& cube)
        {
            float const outward = cube.y > CenterY ? 1.f : -1.f;
            float const distance = std::hypot(point.x - cube.x, point.y - cube.y);
            return (point.y - cube.y) * outward >= -2.f && distance >= 6.f && distance <= 22.f;
        }

        bool PositionRangedOutsideVolley(Player* bot, Raid& raid, Duty& duty)
        {
            if (!duty.ranged || raid.focusAdd < 0) return false;
            Creature* focus = AliveCreature(bot, raid.adds[unsigned(raid.focusAdd)]);
            SpellEntry const* volley = sSpellTemplate.LookupEntry<SpellEntry>(30510);
            if (!focus || !volley) return false;
            float const radius = GetSpellRadius(sSpellRadiusStore.LookupEntry(volley->EffectRadiusIndex[EFFECT_INDEX_0]));
            if (radius <= 0.f) return false;

            Point const here = Position(bot);
            Point best = here;
            std::array<Creature*, 5> adds{};
            for (unsigned i = 0; i < adds.size(); ++i)
                adds[i] = AliveCreature(bot, raid.adds[i]);
            auto exposure = [&](Point const& point)
            {
                unsigned count = 0;
                for (unsigned i = 0; i < adds.size(); ++i)
                    if (adds[i] && (Position(adds[i]) - point).squaredLength() < (radius + 1.f) * (radius + 1.f))
                        count += TankForAdd[i] == unsigned(raid.focusGroup) ? 1 : unsigned(adds.size()) + 1;
                return count;
            };
            unsigned const currentExposure = exposure(here);
            if (!currentExposure) return false;
            unsigned fewest = currentExposure;
            float bestDistance = std::numeric_limits<float>::max();
            for (unsigned i = 0; i < raid.ringCount; ++i)
            {
                Point const& p = raid.ring[i];
                float const targetDistance = (p - Position(focus)).squaredLength();
                if (targetDistance < 9.f * 9.f || targetDistance > 28.f * 28.f) continue;
                unsigned const hit = exposure(p);
                float const travel = (p - here).squaredLength();
                if (hit > fewest || (hit == fewest && travel >= bestDistance)
                    || hit >= currentExposure || !SafeAt(bot, raid, p)
                    || !bot->GetMap()->IsInLineOfSight(p.x, p.y, p.z + bot->GetCollisionHeight(),
                        focus->GetPositionX(), focus->GetPositionY(), focus->GetPositionZ() + focus->GetCollisionHeight(), true))
                    continue;
                best = p;
                fewest = hit;
                bestDistance = travel;
            }
            return bestDistance != std::numeric_limits<float>::max() && Settle(bot, raid, duty, best, focus);
        }

        bool PositionBackline(Player* bot, Raid& raid, Duty& duty, Creature* boss)
        {
            int const healerSlot = BossHealSlot(raid, duty.guid);
            bool const bossHealer = healerSlot >= 0;
            unsigned const side = bossHealer ? unsigned(healerSlot) % 2 : unsigned(duty.backlineSide);
            Point const& cube = raid.cubes[side].station;
            Point const bossPosition = boss ? Position(boss) : raid.bossPickup;
            float const facing = boss ? boss->GetOrientation() : 0.f;
            float const fx = std::cos(facing);
            float const fy = std::sin(facing);
            Player* patient = duty.healer ? AssignedPatient(bot) : nullptr;
            float const outward = cube.y > CenterY ? 1.f : -1.f;
            std::array<Point, 2> const posts{
                cube + Point(-6.f, 4.f * outward, 0.f), cube + Point(-4.f, 5.f * outward, 0.f)
            };
            Point const& preferred = bossHealer ? posts[unsigned(healerSlot) / 2] : duty.station;
            float const healRange = bossHealer ? std::min(35.f, dpsfsm::HealingTargetRange(bot)) : 35.f;
            float const firingRange = boss && duty.ranged
                ? partypos::UsableCombatCenterRange(bot, boss, partypos::ROLE_RANGED) - SeatTolerance : 0.f;
            auto covers = [&](Point const& from, Point const& to)
            {
                return std::hypot(from.x - to.x, from.y - to.y) <= healRange
                    && bot->GetMap()->IsInLineOfSight(from.x, from.y, from.z + bot->GetCollisionHeight(),
                        to.x, to.y, to.z + (patient ? patient->GetCollisionHeight() : bot->GetCollisionHeight()), true);
            };
            Point best;
            float bestDistance = std::numeric_limits<float>::max();
            auto consider = [&](Point const& p)
            {
                if (!NearBacklineCube(p, cube)
                    || std::hypot(p.x - raid.bossSeat.x, p.y - raid.bossSeat.y) > 36.f)
                    return;
                float const dx = p.x - bossPosition.x, dy = p.y - bossPosition.y;
                float const distance = std::hypot(dx, dy);
                if (boss && (distance < 4.f || (distance < 12.f && dx * fx + dy * fy > 0.f)))
                    return;
                if (boss && duty.ranged && (firingRange <= 0.f || (p - bossPosition).squaredLength() > firingRange * firingRange
                    || !boss->IsWithinLOS(p.x, p.y, p.z + bot->GetCollisionHeight(), true)))
                    return;
                if (bossHealer && (!covers(p, raid.bossPickup) || !covers(p, raid.bossSeat)))
                    return;
                if (boss && patient && std::hypot(p.x - patient->GetPositionX(), p.y - patient->GetPositionY()) > healRange)
                    return;
                float const score = (p - preferred).squaredLength();
                if (score < bestDistance && SafeAt(bot, raid, p) && KnockbackSafe(bot, raid, boss, p))
                {
                    bestDistance = score;
                    best = p;
                }
            };
            if (bossHealer)
                for (Point post : posts)
                    if (partypos::TerrainOK(bot->GetMap(), post.z, post.x, post.y, post.z)) consider(post);
            for (unsigned i = 0; i < raid.ringCount; ++i)
                consider(raid.ring[i]);
            if (bestDistance != std::numeric_limits<float>::max()) return Settle(bot, raid, duty, best);
            if (duty.spline == bot->movespline->GetId())
                bot->GetMotionMaster()->StopOwnedBotMovement(PositionOwner);
            return false;
        }

    }

    bool Handles(Unit const* target)
    {
        if (!target || target->GetMapId() != MapId || target->GetTypeId() != TYPEID_UNIT) return false;
        uint32 const entry = target->GetEntry();
        return entry == NPC_MAGTHERIDON || entry == NPC_CHANNELER || entry == NPC_BURNING_ABYSSAL;
    }

    bool IsChanneler(Unit const* target)
    {
        return Handles(target) && target->GetEntry() == NPC_CHANNELER;
    }

    bool IgnoresFlee(Unit const* source)
    {
        return source && source->GetMapId() == MapId && source->GetTypeId() == TYPEID_UNIT
            && source->GetEntry() == NPC_BURNING_ABYSSAL;
    }

    void DarkMendingWardens(Player* player, uint32 out[2])
    {
        if (!out) return;
        out[0] = out[1] = 0;
        auto raid = Find(player);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return;
        for (unsigned i = 0; i < raid->wardens.size() && i < 2; ++i) out[i] = raid->wardens[i];
    }

    bool IsDarkMendingWarden(Player* player)
    {
        if (!player) return false;
        auto raid = Find(player);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return false;
        uint32 const guid = player->GetGUIDLow();
        return guid && std::find(raid->wardens.begin(), raid->wardens.end(), guid) != raid->wardens.end();
    }

    Spell* DarkMendingCast(Unit* enemy)
    {
        if (!enemy || enemy->GetMapId() != MapId || enemy->GetEntry() != NPC_CHANNELER) return nullptr;
        Spell* cast = partycontrol::ActiveCast(enemy);
        return cast && cast->m_spellInfo->Id == DarkMending ? cast : nullptr;
    }

    std::array<ObjectGuid, 2> FocusChannelers(Player* player)
    {
        auto raid = Find(player);
        std::array<ObjectGuid, 2> result{};
        if (!raid || raid->ended || raid->focusGroup < 0) return result;
        unsigned const group = unsigned(raid->focusGroup);
        result[0] = raid->adds[FirstAdd[group]];
        if (group > 0) result[1] = raid->adds[FirstAdd[group] + 1];
        return result;
    }

    std::array<ObjectGuid, 2> DamageFocus(Player* player)
    {
        auto raid = Find(player);
        if (!raid || !raid->started || raid->ended || raid->focusAdd < 0) return {};
        Duty* duty = Role(*raid, player->GetGUIDLow());
        if (!duty || duty->tank >= 0 || duty->healer) return {};
        if (duty->hunter >= 0)
        {
            unsigned const add = HunterAdd[unsigned(duty->hunter)];
            if (Redirecting(player, Member(player, raid->tanks[TankForAdd[add]]))) return {};
        }
        unsigned const first = FirstAdd[unsigned(raid->focusGroup)];
        unsigned const preferred = unsigned(raid->focusAdd);
        if (raid->focusGroup == 0) return {raid->adds[preferred], ObjectGuid()};
        return {raid->adds[preferred], raid->adds[preferred == first ? first + 1 : first]};
    }

    void ReadyCheck(Player* leader, std::vector<encountergroup::ReadyMember> const& roster,
        void (*whisper)(Player*, unsigned, std::string const&),
        std::string (*memberName)(Player*, unsigned))
    {
        if (!Eligible(leader) || InProgress(leader)) return;
        Raid next;
        if (!BindActors(leader, next) || !BindRaid(leader, next, roster))
        {
            *Store().Get(Key(leader), WorldTimer::tickTime()) = {};
            Announce(leader, "马瑟里顿分工未锁定。请确认全员已进副本，至少三坦、至少三名治疗、六名远程和两名会误导的猎人。");
            return;
        }
        auto name = [&](uint32 guid)
        {
            return guid ? memberName(leader, guid) : std::string("缺人");
        };
        next.notify = whisper;
        Announce(leader, "全员进门，生命和法力达到95%后等倒数。主坦接门口导魔者，两名副坦各接一侧。优先打断黑暗治愈。");
        char const* const posts[] = {"门口主坦", "左侧副坦", "右侧副坦"};
        for (unsigned i = 0; i < next.tanks.size(); ++i)
        {
            std::string line = std::string(posts[i]) + " " + name(next.tanks[i]);
            for (Duty const& duty : next.duties)
            {
                if (duty.healTank == next.tanks[i]) line += "，主刷 " + name(duty.guid);
                if (duty.hunter >= 0 && next.tanks[duty.hunter + 1] == next.tanks[i])
                    line += "，误导 " + name(duty.guid);
            }
            Announce(leader, line + "。");
        }
        Announce(leader, "黑暗治愈打断 " + name(next.wardens[0]) + "、" + name(next.wardens[1]) + "。");
        unsigned manual = 0, vacancies = 0;
        for (Cube const& cube : next.cubes)
            for (uint32 guid : cube.users)
            {
                Duty const* user = Role(next, guid);
                if (!user) ++vacancies;
                else if (user->human) ++manual;
            }
        for (unsigned turn = 0; turn < 2; ++turn)
        {
            std::string line = turn ? "第二组魔方" : "第一组魔方";
            for (Cube const& cube : next.cubes)
            {
                std::string const post = "　" + CubePlace(cube) + " " + name(cube.users[turn]);
                if (line.size() + post.size() > 240)
                {
                    Announce(leader, line);
                    line = turn ? "第二组魔方" : "第一组魔方";
                }
                line += post;
            }
            Announce(leader, line);
        }
        Announce(leader, vacancies ? "魔方轮班还缺" + std::to_string(vacancies) + "人，请团长补齐。"
            : manual ? "魔方分两组轮流点，已密语通知需要点击的队员。未收到提示请勿点击。"
                     : "魔方由两组机器人轮流引导，真人无需点击。");
        for (Duty const& duty : next.duties)
        {
            if (!duty.human || !whisper) continue;
            std::string task;
            if (duty.tank == 0)
                task = "你是主坦。等倒数结束后接门口导魔者，首领解封后接玛瑟里顿。";
            else if (duty.tank > 0)
                task = std::string("从入口面向首领，请提前站到") + (duty.tank == 1 ? "左" : "右")
                    + "侧靠门的导魔者 10 码内。开战后接住同侧两只。";
            else if (duty.hunter >= 0)
                task = std::string("从入口面向首领，开战后请误导给") + name(next.tanks[duty.hunter + 1])
                    + "，射击" + (duty.hunter == 0 ? "左" : "右") + "侧靠里的导魔者。";
            else if (duty.healTank)
                task = "开场请主刷" + name(duty.healTank) + "，保持坦克满血。";
            if (std::find(next.wardens.begin(), next.wardens.end(), duty.guid) != next.wardens.end())
                task += "请打断导魔者的黑暗治愈。";
            if (!task.empty()) whisper(leader, duty.guid, "【玛瑟里顿】" + task);
            if (duty.cube >= 0)
            {
                Cube const& cube = next.cubes[unsigned(duty.cube)];
                whisper(leader, duty.guid, std::string("【玛瑟里顿】你负责第")
                    + (cube.users[0] == duty.guid ? "一" : "二") + "组魔方。从入口面向场内，BOSS指对面坦位。找"
                    + CubePlace(cube) + "的魔方。等密语再右键点击，保持引导直到首领被束缚。");
            }
        }
        *Store().Get(Key(leader), WorldTimer::tickTime()) = std::move(next);
    }

    bool HasPrepullPost(Player* bot)
    {
        if (!bot || bot->GetMapId() != MapId || bot->IsInCombat()) return false;
        auto raid = Find(bot);
        Duty const* duty = raid && !raid->started && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
        return duty && !duty->human && (duty->tank > 0 || duty->hunter >= 0 || duty->openingDpsSeat.has_value());
    }

    bool ReadyForCheck(Player* bot)
    {
        auto raid = Find(bot);
        return raid && !raid->ended && Role(*raid, bot->GetGUIDLow()) && RaidInside(bot, *raid);
    }

    bool ReadyToPull(Player* bot, Unit* target)
    {
        if (!Handles(target)) return true;
        auto raid = Find(bot);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return false;
        if (InProgress(bot)) return target->IsInCombat();
        if (raid->started) return false;
        // [2026-12-24 站长口径] 对任意导魔者下达 pull 都应进入公共倒数：
        // 把该导魔者交给它对应的接怪坦克，而不再只接受 0 号（门口）导魔者。
        auto const it = std::find(raid->adds.begin(), raid->adds.end(), target->GetObjectGuid());
        if (it == raid->adds.end()) return false;
        unsigned const index = unsigned(it - raid->adds.begin());
        unsigned const tank = TankForAdd[std::min<size_t>(index, TankForAdd.size() - 1)];
        if (tank >= raid->tanks.size() || bot->GetGUIDLow() != raid->tanks[tank]) return false;
        return OpeningReady(bot, *raid);
    }

    bool AllowsAttack(Player* bot, Unit* target)
    {
        if (!Eligible(bot) || bot->isRealPlayer() || !Handles(target)) return true;
        auto raid = Find(bot);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return InProgress(bot) && target->IsInCombat();
        Refresh(bot, *raid);
        Duty* duty = Role(*raid, bot->GetGUIDLow());
        return duty && !raid->ended && MayDamage(bot, *raid, *duty, target, false);
    }

    bool AllowsSpell(Player* bot, Unit* /*caster*/, Unit* target, SpellEntry const* spell, uint8 mask)
    {
        if (!Eligible(bot) || bot->isRealPlayer() || !target || !spell) return true;
        if (spell->Id == Misdirection)
        {
            auto raid = Find(bot);
            Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
            // 非遭遇/未绑定：保持通用误导行为。
            if (!duty) return true;
            // Spell::CheckBotTargets() 会遍历施法目标里的自身目标；拒绝自身会让已分配
            // 猎人的整发误导以 0x3F 失败（历史实测 100% 失败）。
            if (target == bot) return true;
            // Once the channelers are cleared, the released boss has its own opener.
            if (raid->released && raid->focusGroup<0)
                return target==Member(bot,raid->tanks[0]);
            if (duty->hunter < 0) return false;
            Player* tank = Member(bot, raid->tanks[unsigned(duty->hunter) + 1]);
            return tank && target == tank;
        }
        if (!Handles(target) || bot->IsFriend(target)) return true;
        bool damage = false, taunt = false, interrupt = false;
        for (unsigned i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (mask & (1u << i))
            {
                damage |= IsSpellEffectDamage(*spell, SpellEffectIndex(i));
                taunt |= spell->Effect[i] == SPELL_EFFECT_ATTACK_ME || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_TAUNT;
                interrupt |= spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST;
            }
        bool const active = InProgress(bot);
        if (active && interrupt && target->GetEntry() == NPC_CHANNELER && partycontrol::ActiveCast(target)) return true;
        if (active && !damage && !taunt) return true;
        auto raid = Find(bot);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return active && target->IsInCombat();
        Refresh(bot, *raid);
        Duty* duty = Role(*raid, bot->GetGUIDLow());
        return duty && !raid->ended && MayDamage(bot, *raid, *duty, target, taunt);
    }

    bool PrepareAbyssalBanish(PlayerbotAI* ai, Unit* target, uint32 spellId)
    {
        return !IgnoresFlee(target) || sSpellMgr.GetFirstSpellInChain(spellId) != 710
            || PrepareAbyssalCast(ai, target, spellId);
    }

    bool CastingAbyssalBanish(Player* bot)
    {
        if (!bot || bot->GetMapId() != MapId || bot->getClass() != CLASS_WARLOCK) return false;
        Spell* cast = partycontrol::ActiveCast(bot);
        if (!cast || sSpellMgr.GetFirstSpellInChain(cast->m_spellInfo->Id) != 710) return false;
        Unit* target = bot->GetMap()->GetUnit(cast->m_targets.getUnitTargetGuid());
        return IgnoresFlee(target) && target->IsAlive() && !target->GetCombatManager().IsInEvadeMode();
    }

    bool AssignedBanish(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell)
    {
        if (!bot || bot != caster || !IgnoresFlee(target) || !spell || bot->IsFriend(target)
            || !target->IsAlive() || target->GetCombatManager().IsInEvadeMode()
            || sSpellMgr.GetFirstSpellInChain(spell->Id) != 710) return false;
        auto raid = Find(bot);
        Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
        return duty && duty->controlling == target->GetObjectGuid();
    }

    bool AssignedAbyssalFear(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell)
    {
        if (!bot || bot != caster || bot->getClass() != CLASS_WARLOCK || !IgnoresFlee(target) || !spell
            || bot->IsFriend(target) || !target->IsAlive() || target->GetCombatManager().IsInEvadeMode()) return false;
        bool fear = false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            fear |= spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_FEAR;
        if (!fear) return false;
        auto raid = Find(bot);
        Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
        return duty && duty->fearing == target->GetObjectGuid();
    }

    bool PreparingCollapse(Player* bot)
    {
        auto raid = Find(bot);
        return raid && !raid->ended && raid->collapse == Collapse::Preparing;
    }

    bool OwnsHealing(Player* bot)
    {
        auto raid = Find(bot);
        return raid && !raid->ended && !raid->boss.IsEmpty();
    }

    Player* AssignedTank(Player* bot, Unit* target)
    {
        if (!Handles(target)) return nullptr;
        auto raid = Find(bot);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return nullptr;
        if (target->GetObjectGuid() == raid->boss) return Member(bot, raid->tanks[0]);
        int const index = AddIndex(*raid, target);
        return index < 0 ? nullptr : Member(bot, raid->tanks[TankForAdd[unsigned(index)]]);
    }

    bool IsBossHealer(Player* bot)
    {
        auto raid = Find(bot);
        return raid && BossHealSlot(*raid, bot->GetGUIDLow()) >= 0;
    }

    Player* AssignedPatient(Player* bot)
    {
        auto raid = Find(bot);
        Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
        if (!duty) return nullptr;
        if (BossHealSlot(*raid, duty->guid) >= 0) return Member(bot, raid->tanks[0]);
        if (!duty->healTank) return nullptr;
        Duty* tank = Role(*raid, duty->healTank);
        if (tank && tank->tank > 0 && raid->started && !raid->tankHasAdds[unsigned(tank->tank)]) return nullptr;
        return Member(bot, duty->healTank);
    }

    uint32 AppendHazards(Player* bot, std::list<hazard::Hazard>& hazards, uint8 kinds)
    {
        if (!Eligible(bot)) return 0;
        auto raid = Find(bot);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return 0;
        Refresh(bot, *raid);
        uint32 count = 0;
        for (auto hazard : raid->hazards)
        {
            if (!(kinds & hazard::KindBit(hazard.kind))) continue;
            if (hazard.spell == DebrisWarning && EmergencyCubeClick(bot, *raid)) continue;
            hazard.radius += bot->GetObjectBoundingRadius();
            hazards.push_back(hazard);
            ++count;
        }
        return count;
    }

    bool UpdateFocus(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        auto raid = Find(bot);
        if (!raid || !raid->started || raid->ended) return false;
        Duty* duty = Role(*raid, bot->GetGUIDLow());
        if (!duty || duty->healer) return false;
        auto const group = DamageFocus(bot);
        if (!group.back().IsEmpty())
        {
            Unit* victim = bot->GetVictim();
            if (victim && std::find(group.begin(), group.end(), victim->GetObjectGuid()) == group.end())
                Select(ai, nullptr, &*raid);
            return true;
        }
        Creature* target = Focus(bot, *raid, *duty);
        bool const admitted = target && MayDamage(bot, *raid, *duty, target, false)
            && !AttackAction::WaitingForTankThreat(ai, bot, target);
        Select(ai, admitted ? target : nullptr, &*raid);
        return true;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        uint32 const now = WorldTimer::tickTime();
        if (!Eligible(bot) || !bot->IsAlive() || bot->isRealPlayer()) return false;
        auto raid = Find(bot);
        Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
        auto* instance = Instance(bot);
        if (!instance) return false;
        GameObject* door = instance->GetSingleGameObjectFromStorage(GO_DOODAD_HF_MAG_DOOR01, true);
        if (!door) return false;
        bool const inside = Inside(bot, door);
        if (!inside && InProgress(bot))
        {
            HoldOutside(bot, raid ? &*raid : nullptr, *door);
            return true;
        }
        if (!duty || raid->boss.IsEmpty()) return false;
        Refresh(bot, *raid);
        if (raid->ended) return false;
        if (!raid->started)
        {
            if (inside)
            {
                if (duty->tank > 0)
                {
                    unsigned const tank = unsigned(duty->tank);
                    Settle(bot, *raid, *duty, raid->openingTankSeats[tank],
                        AliveCreature(bot, raid->adds[FirstAdd[tank]]));
                    return true;
                }
                if (duty->openingDpsSeat)
                {
                    Settle(bot, *raid, *duty, *duty->openingDpsSeat, AliveCreature(bot, raid->adds[FocusOrder.front()]));
                    return true;
                }
                return Redirect(ai, *raid, *duty);
            }
            dpsfsm::SuspendOffense(bot);
            Point position = Position(door);
            position.x += 7.f;
            position.y += float(int(duty->guid % 5) - 2) * 1.2f;
            Move(bot, *raid, *duty, Ground(bot, position));
            return true;
        }

        Point const here = Position(bot);
        {
            // 验收 4 证据：只在真实击退状态（UNIT_STAT_PROPELLED，KnockbackAirMovement）
            // 结束时记录落点与 30757 火区重叠；普通下落/跳跃不参与。另记录玩家首次获得
            // 30757/30541 火系光环的时刻，用于核对击退后是否被火焰命中。
            bool const kbNow = bot->hasUnitState(UNIT_STAT_PROPELLED) && raid->released;
            bool const fireNow = bot->HasAura(Fire) || bot->HasAura(Blaze);
            std::lock_guard<std::mutex> lock(kbProbeMutex);
            KnockbackProbe& st = kbProbeStates[bot->GetGUIDLow()];
            if (kbNow)
            {
                if (!st.active) st.from = here;
                st.active = true;
            }
            else if (st.active)
            {
                st.active = false;
                st.landedAt = now;
                float nearest = -1.f;
                bool inFire = false;
                for (hazard::Hazard const& hazard : raid->hazards)
                {
                    if (hazard.spell != Fire) continue;
                    float const d = std::hypot(here.x - hazard.x, here.y - hazard.y);
                    if (nearest < 0.f || d < nearest) nearest = d;
                    if (std::abs(here.z - hazard.z) <= 3.f
                        && d <= hazard::Reach(hazard) + bot->GetObjectBoundingRadius()) inFire = true;
                }
                sLog.outError("[MAG-KB-LAND] bot=%s from=%.1f,%.1f to=%.1f,%.1f,%.1f nearestFire=%.1f inFire=%u fireAura=%u hazards=%u avoidMsAgo=%u hazardsAtAvoid=%u",
                    bot->GetName(), st.from.x, st.from.y, here.x, here.y, here.z, nearest, uint32(inFire),
                    uint32(fireNow), uint32(raid->hazards.size()),
                    st.avoidAt ? WorldTimer::getMSTimeDiff(st.avoidAt, now) : 0u, st.avoidHazards);
            }
            if (fireNow && !st.fire)
            {
                float nearest = -1.f;
                for (hazard::Hazard const& hazard : raid->hazards)
                    if (hazard.spell == Fire)
                    {
                        float const d = std::hypot(here.x - hazard.x, here.y - hazard.y);
                        if (nearest < 0.f || d < nearest) nearest = d;
                    }
                sLog.outError("[MAG-KB-FIRE-HIT] bot=%s x=%.1f y=%.1f nearestFire=%.1f sinceKbMs=%u kbLanded=%u",
                    bot->GetName(), here.x, here.y, nearest,
                    st.landedAt ? WorldTimer::getMSTimeDiff(st.landedAt, now) : 0u, uint32(st.landedAt != 0));
            }
            st.fire = fireNow;
        }
        auto const* hazard = BlockingHazard(bot, *raid, here, EmergencyCubeClick(bot, *raid));
        bool const escaping = duty->escapeSpline == bot->movespline->GetId() && !bot->movespline->Finalized();
        if (hazard || escaping)
        {
            bool const insideHazard = hazard != nullptr;
            if (insideHazard && bot->HasAura(Grasp)) bot->InterruptSpell(CURRENT_CHANNELED_SPELL);
            if (bot->movespline->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED)) return true;
            uint32 const spell = hazard ? hazard->spell : 0;
            ObjectGuid const source = hazard ? hazard->source : ObjectGuid();
            // Replace our own unsafe station route as soon as native movement allows it.
            botmove::HazardEscapeSearch search;
            search.owner = PositionOwner;
            auto const escape = botmove::EscapeFromHazards(bot, botmove::RouteHazards(bot), raid->budget, {}, search);
            duty->escapeSpline = escape == botmove::HazardEscape::Moving ? bot->movespline->GetId() : 0;
            if (spell == DebrisWarning && ThrottleLog("debrisescape:" + std::to_string(duty->guid), now, 1000))
            {
                char const* result = "not-needed";
                switch (escape)
                {
                    case botmove::HazardEscape::Moving: result = "moving"; break;
                    case botmove::HazardEscape::Blocked: result = "blocked"; break;
                    case botmove::HazardEscape::Deferred: result = "deferred"; break;
                    case botmove::HazardEscape::NotNeeded: break;
                }
                sLog.outError("[MAG-DEBRIS-ESCAPE] bot=%s source=%u at=%.2f,%.2f,%.2f result=%s",
                    bot->GetName(), source.GetCounter(), here.x, here.y, here.z, result);
            }
            if (insideHazard || escape == botmove::HazardEscape::Moving) return true;
        }
        if (bot->HasAura(Grasp))
        {
            bool const stop = raid->stopCubeChannels
                || bot->GetHealthPercent() <= CubeStopHealth;
            if (stop)
            {
                if (!raid->stopCubeChannels)
                {
                    raid->stopCubeChannels = true;
                    sLog.outError("[MAG-CUBE-STOP] bot=%s rotation=%u novaAt=%u hp=%.0f",
                        bot->GetName(), raid->round, raid->novaAt, bot->GetHealthPercent());
                }
                bot->InterruptNonMeleeSpells(false);
            }
            Hold(bot);
            return true;
        }
        if (bot->movespline->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED)) return false;

        if (CastingAbyssalBanish(bot))
        {
            Hold(bot);
            (void)partysupply::TryEmergencyConsumable(ai);
            return true;
        }

        Creature* boss = raid->released ? AliveCreature(bot, raid->boss) : nullptr;
        if (boss && duty->tank == 0 && bot->getClass() == CLASS_WARRIOR && boss->GetVictim() == bot)
        {
            uint32 quakeRemaining = 0;
            auto const* script = dynamic_cast<CreatureAI const*>(boss->AI());
            if (script && script->GetSpellCastForecast(30657, quakeRemaining) && quakeRemaining > 0
                && quakeRemaining <= 1500 && !ai->HasAura("shield wall", bot)
                && !ai->HasAura("last stand", bot)
                && (ai->CastSpell("shield wall", bot) || ai->CastSpell("last stand", bot)))
                return true;
        }
        CubeAction const cube = boss ? CubeTurn(ai, *raid, *duty, boss) : CubeAction::None;
        if (cube == CubeAction::Busy) return true;
        if (cube != CubeAction::Waiting && Redirect(ai, *raid, *duty)) return true;
        if (ControlAbyssal(ai, *raid, *duty)) return true;
        // Assigned interrupts must be able to fire from a warden station or cube waiting position.
        std::vector<Unit*> mendingCasters;
        for (ObjectGuid guid : raid->adds)
            if (Creature* add = AliveCreature(bot, guid); DarkMendingCast(add)) mendingCasters.push_back(add);
        if (!mendingCasters.empty() && dpsfsm::TickInterrupt(ai, &mendingCasters)) return true;
        if (cube == CubeAction::Waiting)
        {
            if (raid->nova) return true;
            if (duty->healer)
            {
                dpsfsm::TickStationaryEncounterHealing(ai, true);
                return true;
            }
            Creature* focus = raid->focusGroup >= 0 ? AliveCreature(bot, raid->adds[unsigned(raid->focusAdd)]) : nullptr;
            Unit* target = focus ? focus : boss;
            return !target || (duty->ranged
                ? bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH)
                    > partypos::UsableCombatRange(bot, target, partypos::ROLE_RANGED)
                    || !bot->IsWithinLOSInMap(target, true)
                : !bot->CanReachWithMeleeAttack(target));
        }
        CubeAction const standby = boss ? CubeStandby(bot, *raid, *duty, boss) : CubeAction::None;
        if (standby == CubeAction::Busy) return true;
        if (standby == CubeAction::Waiting)
        {
            if (duty->healer)
            {
                dpsfsm::TickStationaryEncounterHealing(ai, true);
                return true;
            }
            if (duty->tank < 0)
            {
                Creature* focus = raid->focusGroup >= 0 ? AliveCreature(bot, raid->adds[unsigned(raid->focusAdd)]) : nullptr;
                Unit* target = focus ? focus : boss;
                bool const canDamage = target && (duty->ranged
                    ? bot->GetDistance(target, true, DIST_CALC_COMBAT_REACH)
                        <= partypos::UsableCombatRange(bot, target, partypos::ROLE_RANGED)
                        && bot->IsWithinLOSInMap(target, true)
                    : bot->CanReachWithMeleeAttack(target));
                if (canDamage) return false;   // 在准备点也能输出，交给 DPS 状态机
            }
            dpsfsm::SuspendOffense(bot);
            return true;
        }
        if (boss && !KnockbackSafe(bot, *raid, boss, here))
        {
            Point const safe = Sidestep(bot, *raid, boss, here);
            if ((safe - here).squaredLength() > 1.f && Move(bot, *raid, *duty, safe))
            {
                {
                    std::lock_guard<std::mutex> lock(kbProbeMutex);
                    KnockbackProbe& st = kbProbeStates[bot->GetGUIDLow()];
                    st.avoidAt = WorldTimer::tickTime();
                    st.avoidHazards = uint32(raid->hazards.size());
                }
                if (ThrottleLog("kbavoid:" + std::to_string(bot->GetGUIDLow()), WorldTimer::tickTime(), 1500))
                    sLog.outError("[MAG-KB-AVOID] bot=%s from=%.1f,%.1f to=%.1f,%.1f hazards=%u",
                        bot->GetName(), here.x, here.y, safe.x, safe.y, uint32(raid->hazards.size()));
                return true;
            }
            if ((safe - here).squaredLength() <= 1.f
                && ThrottleLog("kbnosafe:" + std::to_string(bot->GetGUIDLow()), WorldTimer::tickTime(), 1500))
                sLog.outError("[MAG-KB-NOSAFE] bot=%s at=%.1f,%.1f hazards=%u", bot->GetName(), here.x, here.y,
                    uint32(raid->hazards.size()));
        }
        if (PrepareBoss(*raid, instance->GetData(DATA_CAGE_BREAK_REMAINING)))
        {
            if (duty->tank == 0)
            {
                Point const& seat = raid->bossPickup;
                if (SafeAt(bot, *raid, seat))
                    Settle(bot, *raid, *duty, seat, AliveCreature(bot, raid->boss));
                if (!raid->tankHasAdds[0])
                {
                    Select(ai, nullptr);
                    return true;
                }
                return false;
            }
            if (BossHealSlot(*raid, duty->guid) >= 0)
            {
                PositionBackline(bot, *raid, *duty, nullptr);
                return false;
            }
        }
        if (!boss && PositionInterrupter(bot, *raid, *duty)) return true;
        if (!boss && PositionRangedOutsideVolley(bot, *raid, *duty)) return true;
        if (duty->tank >= 0)
        {
            Creature* target = Focus(bot, *raid, *duty);
            if (!target)
            {
                if (boss && duty->cube >= 0)
                    Settle(bot, *raid, *duty, WaitingAt(bot, raid->cubes[unsigned(duty->cube)]));
                dpsfsm::SuspendOffense(bot);
                return true;
            }
            bool const holding = target == boss ? CanMoveBoss(*boss, *bot, duty->bossCarry) : target->GetVictim() == bot;
            if (duty->bossCarry && (target != boss || !holding))
            {
                bot->GetMotionMaster()->StopOwnedBotMovement(PositionOwner);
                duty->bossCarry = false;
            }
            if (!holding)
            {
                // 先接住指派目标，再回三角点。开场导魔者可能还没选中受害者，
                // 也可能已跟着另一个坦克走出嘲讽距离。
                auto tryTaunt = [&]() -> bool
                {
                    if (!bot->IsWithinDistInMap(target, 28.f) || !bot->IsWithinLOSInMap(target)) return false;
                    bool cast = false;
                    if (bot->getClass() == CLASS_PALADIN)
                    {
                        // TBC 真实语义也可对"正在被这只怪打"的友方放（转移其 attackers）；
                        // 先按本服口径对敌对目标直接放，失败再退到 victim。
                        cast = ai->CastSpell("righteous defense", target, nullptr, false);
                        if (!cast)
                        {
                            Unit* victim = target->GetVictim();
                            if (victim && victim != bot && victim->IsAlive() && bot->IsFriend(victim))
                                cast = ai->CastSpell("righteous defense", victim, nullptr, false);
                        }
                    }
                    else
                    {
                        char const* taunt = bot->getClass() == CLASS_WARRIOR ? "taunt"
                            : bot->getClass() == CLASS_DRUID ? "growl" : nullptr;
                        cast = taunt && ai->CastSpell(taunt, target, nullptr, false);
                    }
                    if (!cast) return false;
                    return true;
                };
                if (target->GetVictim() != bot && int32(now - duty->nextTaunt) >= 0
                    && bot->IsWithinDistInMap(target, 28.f) && bot->IsWithinLOSInMap(target))
                {
                    duty->nextTaunt = now + 2000;
                    if (tryTaunt()) return true;
                }
                if (bot->CanReachWithMeleeAttack(target) && bot->IsWithinLOSInMap(target, true))
                {
                    Hold(bot);
                    Select(ai, target, &*raid);
                }
                else
                {
                    Point const pickup = Position(target);
                    if (SafeAt(bot, *raid, pickup) && (!boss || KnockbackSafe(bot, *raid, boss, pickup)))
                        Move(bot, *raid, *duty, pickup, target);
                }
                return false;
            }
            if (target == boss)
            {
                Point const& goal = raid->bossSeat;
                if (!duty->bossCarry)
                    DEBUG_LOG("[MAG-BOSS-CARRY] bot=%s secured lead=%.0f seat=%.3f,%.3f,%.3f",
                        bot->GetName(), tanksplit::ThreatLead(*boss, *bot), goal.x, goal.y, goal.z);
                duty->bossCarry = true;
                if (SafeAt(bot, *raid, goal) && KnockbackSafe(bot, *raid, boss, goal)
                    && !partypos::ReachedPoint2d(bot, goal.x, goal.y, SeatTolerance)
                    && Move(bot, *raid, *duty, goal, boss, true))
                {
                    (void)dpsfsm::TickTankMovingInstants(ai, true);
                    return true;
                }
                Hold(bot);
                return false;
            }
            Point const goal = Triangle(bot, unsigned(duty->tank));
            if (bot->CanReachWithMeleeAttack(target) && bot->IsWithinLOSInMap(target, true))
                Select(ai, target, &*raid);
            if (partypos::ReachedPoint2d(bot, goal.x, goal.y, SeatTolerance))
            {
                for (ObjectGuid guid : raid->adds)
                    if (Creature* add = AliveCreature(bot, guid); add && add->GetVictim() == bot
                        && partypos::ReachedPoint2d(add, goal.x, goal.y, 8.f)
                        && ThrottleLog("addarrive:" + std::to_string(reinterpret_cast<std::uintptr_t>(add)), now, 600000))
                        sLog.outError("[MAG-ADD-PULL] tank=%d add=%u addPos=%.1f,%.1f triangle=%.1f,%.1f",
                            duty->tank, add->GetGUIDLow(), add->GetPositionX(), add->GetPositionY(), goal.x, goal.y);
            }
            // Let the targets follow naturally. A bossCarry hold would also
            // stop the raid from attacking the other channeler groups.
            if (SafeAt(bot, *raid, goal) && (!boss || KnockbackSafe(bot, *raid, boss, goal)))
                Settle(bot, *raid, *duty, goal, target);
        }
        else if (boss && duty->backlineSide >= 0)
        {
            if (PositionBackline(bot, *raid, *duty, boss)) return true;
        }
        else if (raid->focusGroup >= 0 && duty->healTank)
        {
            if (Player* tank = AssignedPatient(bot); tank && !bot->IsWithinDistInMap(tank, 26.f))
            {
                Point const contact = Position(tank);
                Point offset = here - contact;
                offset.z = 0;
                if (offset.length() > 1.f) Settle(bot, *raid, *duty, Ground(bot, contact + offset.direction() * 21.f));
            }
        }
        return false;
    }
}

namespace ai::encountercombat
{
    bool ChannelerPullReady(Player* bot, Unit* target) { return magtheridon::ReadyToPull(bot, target); }
    bool IsChanneler(Unit const* target) { return magtheridon::IsChanneler(target); }
    Player* ChannelerTank(Player* bot, Unit* target) { return magtheridon::AssignedTank(bot, target); }
    bool PrepareBanish(PlayerbotAI* ai, Unit* target, unsigned spell)
    {
        return magtheridon::PrepareAbyssalBanish(ai, target, spell);
    }
}
