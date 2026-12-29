#pragma once
#include <memory>
#include <vector>
class Player;
class PlayerbotAI;
class Creature;
class Unit;
namespace hazard { struct Hazard; }
namespace ai::encountergroup { struct ReadyMember; }
namespace ai::resources { enum class Window; struct Actor; }
namespace ai::vashj
{
    constexpr unsigned MapId = 548, Boss = 21212;
    constexpr unsigned PanicPeriodic = 38257;
    constexpr unsigned Spores = 22207, ToxicSpores = 38575;
    void AppendRouteObstacles(Player* bot, std::vector<hazard::Hazard>& out);
    struct State;
    std::shared_ptr<State> Bind(Creature* boss, unsigned main, std::vector<encountergroup::ReadyMember> const& roster);
    bool Tick(PlayerbotAI* ai);
    bool OwnsPost(Player* bot);
    bool HealDuty(Player* bot, Player*& tank, bool& dedicated);
    Player* GroundingAnchor(Player* bot);
    Creature* RecoveryElite(Player* bot, bool& inPosition);
    bool ApproachRecoveryElite(Player* bot, Creature* elite);
    bool TankTargets(Player* bot, std::vector<Unit*>& out);
    bool HoldCharge(Player* bot, Unit* target);
    bool HoldBoss(Player* bot, Unit* enemy);
    bool SkipHealPrediction(Player* bot, Unit* enemy);
    resources::Window ManaWindow(Player* bot, Unit* target, resources::Actor const& actor);
    bool MaintainFocusDots(Player* bot, Unit* focus, Unit* other);
    bool HealDuringPickup(Player* bot, Unit* enemy);
    bool SnowCaster(Player* bot, Unit* target);
    bool FreeStriderDamage(Player* bot, Unit* target);
    bool IsElemental(Unit const* target);
    bool GuardingTainted(Player* bot, Unit const* target);
    bool GuardCorruption(Player* bot, Unit const* water);
    Creature* IncomingSnow(Player* mage,float x,float y,float z,float radius);
    bool AssignedBlizzardSlow(Player* bot, Unit const* enemy);
    bool BurnElites(Player* bot,Unit* target);
    Unit* NearbyElite(Player* bot,Unit* strider);
    Unit* Focus(Player* bot, bool melee);
    Player* Kiter(Player* bot);
    // Zero means the current assignment permits the stairs.
    float DeckLimit(Player* bot);
    bool InsideDeck(float limit,float x,float y);
    template<class Points> bool DeckPathAllowed(Player* bot,Points const& path)
    {
        float const limit=DeckLimit(bot);
        if (limit>0.f)
            for (auto const& point:path)
                if (!InsideDeck(limit,point.x,point.y)) return false;
        return true;
    }
    bool Shielded(Player* bot);
}
namespace ai::encountergroup { std::shared_ptr<vashj::State> VashjState(Player* bot); }
