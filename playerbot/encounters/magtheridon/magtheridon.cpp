#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/BotHazardEscape.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/EncounterReadyPlan.h"
#include "playerbot/EncounterStateStore.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/TankSplit.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "AI/BaseAI/CreatureAI.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/outland/hellfire_citadel/magtheridons_lair/magtheridons_lair.h"
#include "Chat/Chat.h"
#include "Combat/HostileRefManager.h"
#include "Entities/DynamicObject.h"
#include "Movement/BotKnockbackCollision.h"
#include "Server/WorldPacket.h"
#include "Spells/SpellAuras.h"
#include "Util/Timer.h"
#include <array>

namespace ai::magtheridon
{
    namespace
    {
        using Point = G3D::Vector3;
        constexpr uint32 Nova = 30616, Grasp = 30410, Cage = 30168, Exhaustion = 44032;
        constexpr uint32 Fire = 30757, DebrisWarning = 30632, DebrisDamage = 30631;
        constexpr uint32 Misdirection = 34477, QuakeKnockback = 30571;
        constexpr MovementOwner PositionOwner = MovementOwner::BossMechanic;
        constexpr unsigned CubeRouteFailureLimit = 2;
        constexpr uint32 HumanCubeGraceMs = 700;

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
            Point station;
            uint32 retryAt = 0;
            uint32 spline = 0;
            Point goal;
            unsigned approach = 0, failedApproaches = 0;
            uint32 hazardVersion = 0;
            uint32 coverUntil = 0, nextControl = 0;
            ObjectGuid controlling;
        };

        struct Cube
        {
            ObjectGuid guid;
            Point station;
            std::array<uint32, 2> users{};
            uint32 selected = 0, lastClick = 0;

            uint32 Partner(uint32 user) const { return users[users[0] == user ? 1 : 0]; }
        };

        struct Raid
        {
            ObjectGuid boss, door;
            std::array<ObjectGuid, 5> adds;
            std::array<Cube, 5> cubes;
            std::array<uint32, 3> tanks{};
            std::vector<Duty> duties;
            std::vector<hazard::Hazard> hazards;
            GuidVector abyssals, quakeTriggers;
            Point corner;
            float knockbackRange = 0.f;
            bool started = false, nova = false, window = false, caged = false;
            bool released = false, ended = false, doorWarning = false;
            unsigned round = 0;
            uint32 readAt = 0, hazardVersion = 0, novaAt = 0;
            uint32 novaRemaining = std::numeric_limits<uint32>::max();
            uint32 collapseHoldUntil = 0;
            bool collapseReady = false;
            std::array<bool, 3> tankHasAdds{};
            int focusAdd = -1;
            botmove::HazardEscapeBudget budget;
        };

        constexpr std::array<unsigned, 5> TankForAdd{0, 1, 1, 2, 2};
        constexpr std::array<unsigned, 3> FirstAdd{0, 1, 3};
        constexpr std::array<unsigned, 2> HunterAdd{2, 4};
        constexpr float CenterX = -16.683f, CenterY = 2.34519f;
        constexpr float TriangleRadius = 24.5f;
        enum class CubeAction { None, Waiting, Busy };

        bool Eligible(Player const* player)
        {
            return player && player->IsInWorld() && !player->IsBeingTeleported()
                && player->GetMapId() == MapId && player->GetGroup() && player->GetMap()->GetInstanceData();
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

        Point BossCorner(Player* scope)
        {
            // Use the far wall beside the north-east column. Project in from
            // the actual wall so the tank's full body stays inside the room.
            Point point(32.f, 29.f, 1.8f);
            if (scope->GetMap()->GetHitPosition(CenterX, CenterY, 1.8f, point.x, point.y, point.z, 0.f))
            {
                Point const inward(CenterX - point.x, CenterY - point.y, 0.f);
                if (float const distance = inward.length(); distance > 1.5f)
                    point += inward * (1.5f / distance);
            }
            return Ground(scope, point);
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
            raid.corner = BossCorner(scope);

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
            for (unsigned i = 0; i < adds.size(); ++i) raid.adds[i] = adds[i].second;

            guids.clear();
            instance->GetGameObjectGuidVectorFromStorage(GO_MANTICRON_CUBE, guids, true);
            std::vector<std::pair<float, ObjectGuid>> distances;
            for (ObjectGuid guid : guids)
                if (GameObject* cube = scope->GetMap()->GetGameObject(guid))
                    distances.emplace_back((Position(cube) - raid.corner).squaredLength(), guid);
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
            std::sort(raid.duties.begin(), raid.duties.end(), [](Duty const& a, Duty const& b) { return a.guid < b.guid; });
            std::copy(tanks.begin(), tanks.begin() + raid.tanks.size(), raid.tanks.begin());
            for (unsigned i = 0; i < raid.tanks.size(); ++i)
            {
                Role(raid, tanks[i])->tank = int(i);
                Role(raid, healers[i])->healTank = tanks[i];
            }
            for (unsigned i = 0; i < HunterAdd.size(); ++i) Role(raid, hunters[i])->hunter = int(i);

            auto takeRanged = [&](Point const& point)
            {
                auto const it = std::min_element(ranged.begin(), ranged.end(), [&](uint32 a, uint32 b)
                {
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
                cube.users[0] = i < 2 ? healers[i + 1] : i == 2 ? takeRanged(cube.station) : tanks[i - 2];
                cube.users[1] = takeRanged(cube.station);
                // One near-cube healer per round, leaving the main tank
                // healer and the other side's healer free throughout.
                if (i == 1 || i == 4) std::swap(cube.users[0], cube.users[1]);
                for (uint32 guid : cube.users) Role(raid, guid)->cube = int(i);
            }

            // The inner pair are the two eastern cubes. Spread their backline
            // seats once at ready check, along the adjacent wall bands.
            std::array<Point, 5> seats;
            for (unsigned i = 0; i < seats.size(); ++i) seats[i] = raid.cubes[i].station;
            std::sort(seats.begin(), seats.end(), [](Point const& a, Point const& b) { return a.x > b.x; });
            unsigned index = 0;
            for (Duty& duty : raid.duties)
                if (duty.healer || duty.ranged)
                {
                    unsigned const side = index % 2, row = index / 2;
                    Point const base = seats[side];
                    float const inward = base.y > CenterY ? -1.f : 1.f;
                    Point anchor(base.x + 4.f - 4.f * float(row / 5), base.y + inward * 2.8f * float(row % 5), base.z);
                    if (duty.healTank == tanks[0])
                    {
                        Point const nearestSeat = seats[(seats[0] - raid.corner).squaredLength() < (seats[1] - raid.corner).squaredLength() ? 0 : 1];
                        anchor = {nearestSeat.x + 4.f, nearestSeat.y + 3.5f, nearestSeat.z};
                    }
                    duty.station = Ground(scope, anchor);
                    ++index;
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
            auto add = [&](WorldObject const& object, ObjectGuid source, uint32 spell, float radius,
                hazard::HazardKind kind = hazard::HazardKind::GroundAoe)
            {
                if (radius <= 0.f) return;
                hazard::Hazard zone;
                zone.kind = kind;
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
                        add(*warning, guid, DebrisWarning, debrisRadius, hazard::HazardKind::ScriptPoint);

            if (next.size() != raid.hazards.size() || !std::equal(next.begin(), next.end(), raid.hazards.begin(),
                [](hazard::Hazard const& a, hazard::Hazard const& b)
                { return a.source == b.source && a.x == b.x && a.y == b.y && a.z == b.z; }))
                ++raid.hazardVersion;
            raid.hazards = std::move(next);
        }

        Player* AvailableCubeUser(Player* scope, Raid const& raid, uint32 guid)
        {
            Player* player = Member(scope, guid);
            if (!player || !Inside(player, scope->GetMap()->GetGameObject(raid.door))
                || player->HasAura(Exhaustion) || player->HasAura(Grasp)
                || player->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL | UNIT_STAT_PROPELLED))
                return nullptr;
            Duty const* duty = Role(raid, guid);
            return duty && (duty->tank < 0 || !raid.tankHasAdds[unsigned(duty->tank)]) ? player : nullptr;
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
            raid.started = true;
            raid.readAt = now;
            raid.released = Released(scope);
            raid.focusAdd = -1;
            raid.tankHasAdds.fill(false);
            for (unsigned i = 0; i < raid.adds.size(); ++i)
                if (AliveCreature(scope, raid.adds[i]))
                {
                    if (raid.focusAdd < 0) raid.focusAdd = int(i);
                    raid.tankHasAdds[TankForAdd[i]] = true;
                }

            auto* instance = Instance(scope);
            ReadHazards(scope, *instance, raid);
            raid.abyssals.clear();
            instance->GetCreatureGuidVectorFromStorage(NPC_BURNING_ABYSSAL, raid.abyssals, true);
            if (!raid.released) return;
            Creature* boss = AliveCreature(scope, raid.boss);
            if (!boss) return;
            Spell const* channel = boss->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            bool const nova = channel && channel->m_spellInfo->Id == Nova && channel->getState() == SPELL_STATE_CHANNELING;
            if (nova && !raid.nova) raid.novaAt = now;
            if (raid.nova && !nova) ++raid.round;
            raid.nova = nova;
            raid.novaRemaining = std::numeric_limits<uint32>::max();
            uint32 remaining = 0;
            if (auto const* script = dynamic_cast<CreatureAI const*>(boss->AI()); script && script->GetSpellCastForecast(Nova, remaining))
                raid.novaRemaining = remaining;
            if (nova) raid.novaRemaining = 0;
            raid.caged = boss->HasAura(Cage);
            if (!raid.collapseReady && boss->GetHealthPercent() > 30.f && boss->GetHealthPercent() <= 32.f)
            {
                if (!raid.collapseHoldUntil) raid.collapseHoldUntil = now + 6000;
                auto const* door = scope->GetMap()->GetGameObject(raid.door);
                raid.collapseReady = int32(now - raid.collapseHoldUntil) >= 0
                    || std::all_of(raid.duties.begin(), raid.duties.end(), [&](Duty const& duty)
                    {
                        Player* member = Member(scope, duty.guid);
                        return !member || !Inside(member, door) || member->GetHealth() == member->GetMaxHealth();
                    });
            }
            bool const window = !raid.caged && raid.novaRemaining <= 18000;
            if (window && !raid.window)
                for (Duty& duty : raid.duties) duty.failedApproaches = 0;
            for (Cube& cube : raid.cubes)
            {
                if (!window)
                {
                    cube.selected = 0;
                    continue;
                }
                if (Player* user = scope->GetMap()->GetPlayer(instance->GetGuid(cube.guid.GetCounter()));
                    user && user->HasAura(Grasp)) continue;
                if (Player* selected = raid.window ? AvailableCubeUser(scope, raid, cube.selected) : nullptr)
                {
                    if (!raid.nova || !selected->isRealPlayer() || now - raid.novaAt < HumanCubeGraceMs) continue;
                    uint32 const partner = cube.Partner(cube.selected);
                    if (Player* backup = AvailableCubeUser(scope, raid, partner); backup && !backup->isRealPlayer()
                        && Role(raid, partner)->failedApproaches < CubeRouteFailureLimit)
                        cube.selected = partner;
                    continue;
                }
                unsigned const preferred = raid.round % 2;
                cube.selected = AvailableCubeUser(scope, raid, cube.users[preferred]) ? cube.users[preferred]
                    : AvailableCubeUser(scope, raid, cube.users[1 - preferred]) ? cube.users[1 - preferred] : 0;
            }
            raid.window = window;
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
                    || member->GetHealth() != member->GetMaxHealth())
                    return false;
                ++present;
            }
            return present == raid.duties.size();
        }

        Creature* AddFocus(Player* scope, Raid const& raid, unsigned tank)
        {
            Creature* first = nullptr;
            for (unsigned i = FirstAdd[tank]; i < raid.adds.size() && TankForAdd[i] == tank; ++i)
                if (Creature* add = AliveCreature(scope, raid.adds[i]))
                {
                    if (!first) first = add;
                    if (add->GetVictim() != scope) return add;
                }
            return first;
        }

        Creature* Focus(Player* scope, Raid const& raid, Duty const& duty)
        {
            if (duty.tank == 0 && raid.released) return AliveCreature(scope, raid.boss);
            if (duty.tank >= 0) return AddFocus(scope, raid, unsigned(duty.tank));
            return raid.focusAdd >= 0 ? AliveCreature(scope, raid.adds[unsigned(raid.focusAdd)]) : AliveCreature(scope, raid.boss);
        }

        void Select(PlayerbotAI* ai, Unit* target)
        {
            Player* bot = ai->GetBot();
            if (bot->GetVictim() != target)
            {
                dpsfsm::SuspendOffense(bot);
                if (target) bot->Attack(target, ai->IsMelee(bot));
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

        bool Move(Player* bot, Raid& raid, Duty& duty, Point const& goal, Unit* face = nullptr)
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
            if (!encounterposition::MoveToPoint(bot, {goal.x, goal.y, goal.z}, {}, face)) return false;
            duty.goal = goal;
            duty.hazardVersion = raid.hazardVersion;
            duty.spline = bot->movespline->GetId();
            return true;
        }

        bool Settle(Player* bot, Raid& raid, Duty& duty, Point const& goal, Creature* face = nullptr)
        {
            if ((Position(bot) - goal).squaredLength() <= 1.8f * 1.8f)
            {
                Hold(bot);
                return false;
            }
            return Move(bot, raid, duty, goal, face);
        }

        bool SafeAt(Player* bot, Raid const& raid, Point const& point)
        {
            // The zone snapshot is shared. Actor body width is applied by the
            // shared hazard collector when solving or admitting actual paths.
            for (hazard::Hazard const& hazard : raid.hazards)
                if (std::abs(point.z - hazard.z) <= 3.f
                    && std::hypot(point.x - hazard.x, point.y - hazard.y) <= hazard::Reach(hazard) + bot->GetObjectBoundingRadius())
                    return false;
            return true;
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
                    if ((delta - direction * std::min(along, reach)).squaredLength() < radius * radius) return false;
                }
                return true;
            };
            if (!checks(*boss)) return false;
            for (ObjectGuid guid : raid.quakeTriggers)
                if (Creature* trigger = AliveCreature(bot, guid);
                    trigger && trigger->HasAura(30657) && trigger->GetDistance2d(point.x, point.y) < 35.f && !checks(*trigger))
                    return false;
            return true;
        }

        Point Sidestep(Player* bot, Raid& raid, Creature* boss, Point const& from)
        {
            Point const source = Position(boss);
            float const angle = std::atan2(from.y - source.y, from.x - source.x);
            for (float distance : {3.f, 5.f, 8.f})
                for (float side : {1.f, -1.f})
                {
                    Point point(from.x - side * distance * std::sin(angle), from.y + side * distance * std::cos(angle), from.z);
                    if (partypos::TerrainOK(bot->GetMap(), from.z, point.x, point.y, point.z)
                        && SafeAt(bot, raid, point) && KnockbackSafe(bot, raid, boss, point))
                        return point;
                }
            return from;
        }

        CubeAction CubeTurn(PlayerbotAI* ai, Raid& raid, Duty& duty, Creature* boss)
        {
            if (duty.cube < 0 || !raid.window) return CubeAction::None;
            Player* bot = ai->GetBot();
            if (!AvailableCubeUser(bot, raid, duty.guid)) return CubeAction::None;
            Cube& cube = raid.cubes[unsigned(duty.cube)];
            GameObject* go = bot->GetMap()->GetGameObject(cube.guid);
            if (!go) return CubeAction::None;
            if (Player* user = bot->GetMap()->GetPlayer(Instance(bot)->GetGuid(go->GetGUIDLow())); user && user->HasAura(Grasp))
                return CubeAction::None;
            uint32 const now = WorldTimer::tickTime();
            Point const here = Position(bot);
            if (cube.selected != duty.guid)
            {
                Player* primary = Member(bot, cube.selected);
                if (!primary || !primary->isRealPlayer()) return CubeAction::None;
            }
            float const eta = (cube.station - here).length() / std::max(1.f, bot->GetSpeed(MOVE_RUN));
            if (!raid.nova && raid.novaRemaining > std::max(3500.f, eta * 1000.f + 4000.f)) return CubeAction::None;
            if (go->IsAtInteractDistance(bot) && SafeAt(bot, raid, here) && KnockbackSafe(bot, raid, boss, here))
            {
                duty.failedApproaches = 0;
                Hold(bot);
                if (!raid.nova) return CubeAction::Waiting;
                if (cube.selected != duty.guid || (cube.lastClick && now - cube.lastClick < 350)) return CubeAction::Busy;
                dpsfsm::SuspendOffense(bot);
                bot->InterruptNonMeleeSpells(false);
                WorldPacket use(CMSG_GAMEOBJ_USE, 8);
                use << go->GetObjectGuid();
                bot->GetSession()->HandleGameObjectUseOpcode(use);
                cube.lastClick = now;
                return CubeAction::Busy;
            }

            float const angle = std::atan2(CenterY - cube.station.y, CenterX - cube.station.x);
            static constexpr std::array<float, 8> Turns{0.f, 0.65f, -0.65f, 1.3f, -1.3f, 2.f, -2.f, 3.14f};
            for (unsigned offset = 0; offset < Turns.size(); ++offset)
            {
                unsigned const candidate = (duty.approach + offset) % Turns.size();
                float const direction = angle + Turns[candidate];
                Point goal(cube.station.x + 2.f * std::cos(direction), cube.station.y + 2.f * std::sin(direction), cube.station.z);
                if (!partypos::TerrainOK(bot->GetMap(), cube.station.z, goal.x, goal.y, goal.z)
                    || !go->IsAtInteractDistance(::Position(goal.x, goal.y, goal.z), go->GetInteractionDistance())
                    || !SafeAt(bot, raid, goal) || !KnockbackSafe(bot, raid, boss, goal)) continue;
                uint32 const retry = duty.retryAt;
                if (Move(bot, raid, duty, goal))
                {
                    duty.approach = candidate;
                    duty.failedApproaches = 0;
                }
                else if (duty.retryAt != retry)
                {
                    duty.approach = (candidate + 1) % Turns.size();
                    ++duty.failedApproaches;
                    if (duty.failedApproaches >= CubeRouteFailureLimit) break;
                }
                if (raid.nova) dpsfsm::SuspendOffense(bot);
                return CubeAction::Busy;
            }
            duty.failedApproaches = CubeRouteFailureLimit;
            if (cube.selected == duty.guid)
            {
                uint32 const partner = cube.Partner(duty.guid);
                if (AvailableCubeUser(bot, raid, partner) && Role(raid, partner)->failedApproaches < CubeRouteFailureLimit)
                    cube.selected = partner;
            }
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
            if (!bot->IsWithinDistInMap(add, 31.f) || bot->IsWithinDistInMap(add, 8.f) || !bot->IsWithinLOSInMap(add))
            {
                Settle(bot, raid, duty, goal, add);
                return true;
            }
            if (!raid.started) return false;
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
            if (!bot->HasInArc(add)) bot->SetFacingToObject(add);
            return ai->CastSpell("arcane shot", add, nullptr, false)
                || ai->CastSpell("distracting shot", add, nullptr, false);
        }

        bool ControlAbyssal(PlayerbotAI* ai, Raid& raid, Duty& duty)
        {
            Player* bot = ai->GetBot();
            uint32 const now = WorldTimer::tickTime();
            if (bot->getClass() != CLASS_WARLOCK || raid.abyssals.empty()
                || int32(now - duty.nextControl) < 0 || bot->IsNonMeleeSpellCasted(false, false, true)) return false;
            uint32 const spell = ai->GetAiObjectContext()->GetValue<uint32>("spell id", "banish")->Get();
            if (!spell) return false;
            Creature* target = AliveCreature(bot, duty.controlling);
            if (!target) duty.controlling.Clear();
            if (target && (target->HasAura(spell) || int32(duty.coverUntil - now) > 0)) return false;
            duty.nextControl = now + 500;
            for (ObjectGuid guid : raid.abyssals)
            {
                Creature* abyssal = AliveCreature(bot, guid);
                if (!abyssal || (target && abyssal != target) || abyssal->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL)
                    || !bot->IsWithinDistInMap(abyssal, 30.f) || !bot->IsWithinLOSInMap(abyssal)
                    || partycontrol::PendingLongControl(bot, bot, abyssal)) continue;
                bool const assigned = std::any_of(raid.duties.begin(), raid.duties.end(), [&](Duty const& warlock)
                { return warlock.guid != duty.guid && warlock.controlling == guid && Member(bot, warlock.guid); });
                if (assigned) continue;
                duty.controlling = guid;
                if (!ai->CastSpell(spell, abyssal, nullptr, false))
                {
                    duty.controlling.Clear();
                    continue;
                }
                duty.coverUntil = now + 2200;
                return true;
            }
            if (target) duty.controlling.Clear();
            return false;
        }

        int AddIndex(Raid const& raid, Unit const* target)
        {
            auto const match = std::find(raid.adds.begin(), raid.adds.end(), target->GetObjectGuid());
            return match == raid.adds.end() ? -1 : int(match - raid.adds.begin());
        }

        bool MayDamage(Player* bot, Raid& raid, Duty& duty, Unit* target, bool taunt, bool redirect)
        {
            if (target->GetEntry() == NPC_BURNING_ABYSSAL) return false;
            bool const boss = target->GetObjectGuid() == raid.boss;
            int const index = boss ? -1 : AddIndex(raid, target);
            if (!boss && index < 0) return false;
            if (!raid.started)
            {
                PullStrategy* pull = PullStrategy::Get(bot->GetPlayerbotAI());
                return index == 0 && duty.tank == 0 && pull && pull->IsManualPullTarget(target)
                    && (pull->IsPullPendingToStart() || pull->HasPullStarted()) && RaidInside(bot, raid);
            }
            if (!Inside(bot, bot->GetMap()->GetGameObject(raid.door))) return false;
            unsigned const owner = boss ? 0 : TankForAdd[unsigned(index)];
            if (duty.tank == int(owner)) return boss ? raid.released : owner != 0 || !raid.released;
            if (duty.tank >= 0 || taunt) return false;
            Player* tank = Member(bot, raid.tanks[owner]);
            if (redirect && !boss && duty.hunter >= 0 && HunterAdd[unsigned(duty.hunter)] == unsigned(index)
                && Redirecting(bot, tank)) return true;
            if (boss ? !raid.released || raid.focusAdd >= 0 : raid.focusAdd != index) return false;
            if (!tank || !tanksplit::HasSecuredMob(*target, *tank, tanksplit::ThreatLead(*target, *tank))) return false;
            return !boss || raid.collapseReady || target->GetHealthPercent() <= 30.f || target->GetHealthPercent() > 32.f;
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

    }

    bool Handles(Unit const* target)
    {
        if (!target || target->GetMapId() != MapId || target->GetTypeId() != TYPEID_UNIT) return false;
        uint32 const entry = target->GetEntry();
        return entry == NPC_MAGTHERIDON || entry == NPC_CHANNELER || entry == NPC_BURNING_ABYSSAL;
    }

    bool IgnoresFlee(Unit const* source)
    {
        return source && source->GetMapId() == MapId && source->GetTypeId() == TYPEID_UNIT
            && source->GetEntry() == NPC_BURNING_ABYSSAL;
    }

    void ReadyCheck(Player* leader, std::vector<encountergroup::ReadyMember> const& roster)
    {
        if (!Eligible(leader) || InProgress(leader)) return;
        Raid next;
        if (!BindActors(leader, next) || !BindRaid(leader, next, roster))
        {
            *Store().Get(Key(leader), WorldTimer::tickTime()) = {};
            Announce(leader, "马瑟里顿分工未锁定。请确认全员已进副本，至少三坦、至少三名治疗、六名远程和两名会误导的猎人。");
            return;
        }
        auto name = [&](uint32 guid) { return std::string(Member(leader, guid)->GetName()); };
        Announce(leader, "就位后进门补满再开怪。主坦 " + name(next.tanks[0]) + " 接门口导魔者，再接马瑟里顿。");
        for (unsigned i = 0; i < next.tanks.size(); ++i)
        {
            auto const tank = next.tanks[i];
            auto healer = std::find_if(next.duties.begin(), next.duties.end(), [tank](Duty const& duty) { return duty.healTank == tank; });
            std::string duty = std::to_string(i + 1) + "T " + name(tank) + "，治疗 " + name(healer->guid);
            if (i)
                for (Duty const& hunter : next.duties)
                    if (hunter.hunter == int(i - 1)) duty += "，误导 " + name(hunter.guid);
            Announce(leader, duty);
        }
        for (unsigned i = 0; i < next.cubes.size(); ++i)
        {
            Cube const& cube = next.cubes[i];
            Announce(leader, "距 Boss 墙角第" + std::to_string(i + 1) + "近魔方（"
                + std::to_string(int(std::lround(cube.station.x))) + "，" + std::to_string(int(std::lround(cube.station.y)))
                + "） " + name(cube.users[0]) + " / " + name(cube.users[1]) + "，按轮次交替引导。");
        }
        *Store().Get(Key(leader), WorldTimer::tickTime()) = std::move(next);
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
        return !raid->started && target->GetObjectGuid() == raid->adds[0]
            && bot->GetGUIDLow() == raid->tanks[0] && RaidInside(bot, *raid);
    }

    bool AllowsAttack(Player* bot, Unit* target)
    {
        if (!Eligible(bot) || bot->isRealPlayer() || !Handles(target)) return true;
        auto raid = Find(bot);
        if (!raid || raid->ended || raid->boss.IsEmpty()) return InProgress(bot) && target->IsInCombat();
        Refresh(bot, *raid);
        Duty* duty = Role(*raid, bot->GetGUIDLow());
        return duty && !raid->ended && MayDamage(bot, *raid, *duty, target, false, false);
    }

    bool AllowsSpell(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell, uint8 mask)
    {
        if (!Eligible(bot) || bot->isRealPlayer() || !target || !spell) return true;
        if (spell->Id == Misdirection)
        {
            auto raid = Find(bot);
            Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
            return !duty || duty->hunter < 0 || target == Member(bot, raid->tanks[unsigned(duty->hunter) + 1]);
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
        return duty && !raid->ended && MayDamage(bot, *raid, *duty, target, taunt, caster == bot);
    }

    bool AssignedBanish(Player* bot, Unit* caster, Unit* target, SpellEntry const* spell)
    {
        if (!bot || bot != caster || !IgnoresFlee(target) || !spell || bot->IsFriend(target)
            || !target->IsAlive() || target->GetCombatManager().IsInEvadeMode()
            || sSpellMgr.GetFirstSpellInChain(spell->Id) != 710
            || targetpolicy::IgnoresAll(PossibleAttackTargetsValue::IgnoreModeOf(target))) return false;
        auto raid = Find(bot);
        Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
        return duty && duty->controlling == target->GetObjectGuid();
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

    Player* AssignedPatient(Player* bot)
    {
        auto raid = Find(bot);
        Duty* duty = raid && !raid->ended ? Role(*raid, bot->GetGUIDLow()) : nullptr;
        if (!duty || !duty->healTank) return nullptr;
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
        Creature* target = Focus(bot, *raid, *duty);
        Select(ai, target && MayDamage(bot, *raid, *duty, target, false, false) ? target : nullptr);
        return true;
    }

    bool Tick(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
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
            if (inside) return Redirect(ai, *raid, *duty);
            dpsfsm::SuspendOffense(bot);
            Point position = Position(door);
            position.x += 7.f;
            position.y += float(int(duty->guid % 5) - 2) * 1.2f;
            Move(bot, *raid, *duty, Ground(bot, position));
            return true;
        }

        Point const here = Position(bot);
        if (!SafeAt(bot, *raid, here))
        {
            if (bot->HasAura(Grasp)) bot->InterruptSpell(CURRENT_CHANNELED_SPELL);
            if (bot->movespline->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED)) return true;
            botmove::EscapeFromHazards(bot, botmove::RouteHazards(bot), raid->budget);
            return true;
        }
        if (bot->HasAura(Grasp))
        {
            Hold(bot);
            return true;
        }
        if (bot->movespline->IsFalling() || bot->hasUnitState(UNIT_STAT_PROPELLED)) return false;

        Creature* boss = raid->released ? AliveCreature(bot, raid->boss) : nullptr;
        CubeAction const cube = boss ? CubeTurn(ai, *raid, *duty, boss) : CubeAction::None;
        if (cube == CubeAction::Busy) return true;
        if (cube != CubeAction::Waiting && Redirect(ai, *raid, *duty)) return true;
        if (ControlAbyssal(ai, *raid, *duty)) return true;
        if (cube == CubeAction::Waiting) return false;
        if (boss && !KnockbackSafe(bot, *raid, boss, here))
        {
            Point const safe = Sidestep(bot, *raid, boss, here);
            if ((safe - here).squaredLength() > 1.f && Move(bot, *raid, *duty, safe)) return true;
        }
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
            if (target->GetVictim() != bot) return false;
            if (duty->tank > 0)
            {
                for (unsigned i = FirstAdd[unsigned(duty->tank)]; i < raid->adds.size() && TankForAdd[i] == unsigned(duty->tank); ++i)
                    if (Creature* add = AliveCreature(bot, raid->adds[i]); add && add->GetVictim() != bot) return false;
            }
            Point const goal = target == boss ? raid->corner : Triangle(bot, unsigned(duty->tank));
            if (SafeAt(bot, *raid, goal) && (!boss || KnockbackSafe(bot, *raid, boss, goal))
                && Settle(bot, *raid, *duty, goal, target))
            {
                auto& movement = combatmovement::StateOf(bot);
                movement.bossCarryUntil = WorldTimer::getMSTime() + 600;
                movement.bossCarryTarget = target->GetObjectGuid();
                movement.bossCarryCenter = {goal.x, goal.y, goal.z};
                (void)dpsfsm::TickTankMovingInstants(ai);
            }
        }
        else if (raid->focusAdd >= 0 && duty->healTank)
        {
            if (Player* tank = AssignedPatient(bot); tank && !bot->IsWithinDistInMap(tank, 26.f))
            {
                Point const contact = Position(tank);
                Point offset = here - contact;
                offset.z = 0;
                if (offset.length() > 1.f) Settle(bot, *raid, *duty, Ground(bot, contact + offset.direction() * 21.f));
            }
        }
        else if (boss && (duty->ranged || duty->healer) && raid->focusAdd < 0)
        {
            Point const& goal = duty->station;
            // Stay in attack/healing range while the boss is being brought to the wall.
            if (std::hypot(goal.x - boss->GetPositionX(), goal.y - boss->GetPositionY()) <= 37.f
                && SafeAt(bot, *raid, goal) && KnockbackSafe(bot, *raid, boss, goal))
                Settle(bot, *raid, *duty, goal);
            else if (duty->spline == bot->movespline->GetId()) bot->GetMotionMaster()->StopOwnedBotMovement(PositionOwner);
        }
        return false;
    }
}
