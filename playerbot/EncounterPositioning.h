#pragma once
#include "Common.h"
#include "MotionGenerators/MovementOwnership.h"
#include "Movement/MoveSplineInitArgs.h"
#include "playerbot/BossPullGeometry.h"
#include <functional>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
class WorldObject;
class instance_zulaman;
namespace partypos { struct Slot; }
namespace ai::spread { struct Profile; }

namespace ai
{
    namespace encounterposition
    {
        // Short-lived candidate predicate for one offensive position search.
        using PositionFilter = std::function<bool(float, float, float)>;
        PositionFilter DpsKnockbackFilter(PlayerbotAI* ai, Unit* target);

        // Position ownership suppresses competing movement. Tick consumption
        // also pauses the rotation. Support actions can be admitted separately.
        struct Result
        {
            bool ownsPosition = false;
            bool consumesTick = false;
            bool allowsSupport = false;
            // A dedicated executor already moved or held this position.
            // Slot-only providers still need the shared movement executor.
            bool movementHandled = false;
        };

        struct FixedBossPoint
        {
            Unit* boss = nullptr;
            ai::spread::Point center, seat;
            float tolerance = ai::spread::BossCarryTolerance;
            float arrivalTolerance = 0.25f;
            bool requireThreatLead = true, steerHazards = false;
        };

        bool DriveBossToPoint(PlayerbotAI* ai, Player* bot, Unit* boss,
            ai::spread::Point const& seat, ai::spread::Profile const& profile,
            MovementOwner owner, uint32& moveAt, uint32& logAt, bool* reserved = nullptr,
            bool requireThreatLead = true, bool steerHazards = false);
        bool FixedBossPointPending(FixedBossPoint const& point);
        bool DriveBossToPoint(PlayerbotAI* ai, Player* bot, FixedBossPoint const& point,
            MovementOwner owner, uint32& moveAt, uint32& logAt);
        bool MoveToPoint(Player* bot, ai::spread::Point const& goal,
            std::function<bool(Movement::PointsArray const&)> const& pathAdmit,
            WorldObject* face = nullptr, float routeTolerance = 1.0f, bool backpedal = false,
            char const** failure = nullptr, ai::spread::RouteEnd end = ai::spread::RouteEnd::Exact,
            Unit* toward = nullptr, bool allowRecovery = true);
        bool MechanicFixedBossPoint(Player* bot, partypos::Slot const& seat, FixedBossPoint& out);
        bool SlotMayInterruptCast(PlayerbotAI* ai);
        void InterruptSlotCast(PlayerbotAI* ai, Player* bot);
        enum class SlotRoute { Default, Blocked, Ready };
        bool AdvanceActive(Player* bot);
        bool IsAdvanceSlot(Player* bot, partypos::Slot const& slot);
        SlotRoute PlanAdvance(Player* bot, partypos::Slot const& slot, bool rallying, Movement::PointsArray& path);
        SlotRoute CheckReturn(Player* bot);
        bool ExecuteSlotRoute(Player* bot, Movement::PointsArray const& path, float tolerance,
            Movement::PathOrigin origin);
        bool ExecuteSeatMove(PlayerbotAI* ai, Player* bot, MovementOwner owner, bool* reserved = nullptr);
        void EnsureMechanicProviders();
        bool TryEmergencyProtection(PlayerbotAI* ai);
        MovementOwner MechanicMovementOwner(Player* bot);
        void UpdateExplosionSlots(PlayerbotAI* ai);
        Result TickMechanic(PlayerbotAI* ai);
        Result TickBase(PlayerbotAI* ai, uint32& adjustAt, uint32& logAt);

        namespace mechanics
        {
            constexpr uint32 ZulAmanMapId = 568;
            inline constexpr float AkilzonStormArrival = 1.0f;

            struct ZulAmanFight
            {
                instance_zulaman* instance = nullptr;
                Creature* boss = nullptr;
            };

            bool MoveToPoint(Player* bot, ai::spread::Point const& goal,
                WorldObject* face, float routeTolerance = 1.0f, bool backpedal = false,
                char const** failure = nullptr, ai::spread::RouteEnd end = ai::spread::RouteEnd::Exact,
                Unit* toward = nullptr);
            void TraceMurmurMove(Player* bot, char const* reason);
            bool MurmurActive(Player* bot);
            Unit* PrinceTankWallTarget(Player* bot);
            bool SlotMovementHeld(Player* bot);
            struct SlotContext
            {
                explicit SlotContext(Player* bot);
                static constexpr float StormArrival = AkilzonStormArrival;
                Player* stormTarget = nullptr;
                bool storm = false;
                bool murmur = false;
                bool StormSlot(Player* bot, partypos::Slot& slot, char const** reason) const;
            private:
                ZulAmanFight fight;
            };
            ZulAmanFight FindZulAmanFight(Player* bot);
            Player* AkilzonStormTarget(Creature* boss);
            bool ZulAmanSlot(Player* bot, ZulAmanFight const& fight, partypos::Slot& out,
                char const** failure = nullptr);
            bool MurmurMayShareAuraHazard(Player* bot);
            void EnsureProviders();
        }
    }
}
