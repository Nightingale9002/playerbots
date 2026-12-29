#pragma once
#include <algorithm>
#include <memory>
#include <vector>

class Creature;
class Player;
class PlayerbotAI;
class Unit;
namespace ai::encountergroup { struct ReadyMember; }
namespace ai::encountercombat { struct ThreatDecision; }
namespace ai::morogrim
{
    constexpr unsigned Map = 548, Boss = 21213, Lurker = 21920;
    // Reserve both existing assignments before filling a vacancy. A returning
    // hunter cannot displace a substitute already running to the post.
    template<std::size_t N>
    inline void AssignTraps(unsigned (&owners)[N], bool const (&needed)[N],
        std::vector<unsigned> const& available)
    {
        for (unsigned lane = 0; lane < N; ++lane)
        {
            bool keep = false;
            if (needed[lane])
                for (unsigned id : available)
                    if (owners[lane] == id) { keep = true; break; }
            if (!keep) owners[lane] = 0;
        }
        for (unsigned lane = 0; lane < N; ++lane)
            if (needed[lane] && !owners[lane])
                for (unsigned id : available)
                    if (std::find(owners, owners + N, id) == owners + N) { owners[lane] = id; break; }
    }

    struct PackCount
    {
        unsigned middle = 0, held[2]{};
        bool Add(unsigned lane, bool atMiddle, bool nearTank)
        {
            if (atMiddle) ++middle;
            if (nearTank) ++held[lane];
            return middle >= 3 || held[lane] >= 3;
        }
    };

    struct State;
    std::shared_ptr<State> Bind(Creature* boss, unsigned mainTank, std::vector<encountergroup::ReadyMember> const& roster);
    bool ManagesSummon(Player* bot, Creature* enemy);
    bool NeedsPackSlow(Player* bot);
    Player* Owner(Player* bot, Unit* target);
    Creature* RecoveryBoss(Player* bot);
    Creature* LooseTarget(Player* bot);
    bool Collecting(Player* bot);
    bool RescueNova(Player* bot, Unit* target = nullptr);
    bool HoldConsecration(Player* bot);
    bool HealDuty(Player* bot, Player*& tank, bool& pressure, bool& dedicated);
uint32 WaveStart(Player* bot);
bool Engaged(Player* bot);
    bool UseMarkedHealRange(Player* bot, Unit* patient);
    encountercombat::ThreatDecision PackThreat(Player* bot, Unit* target);
bool Tick(PlayerbotAI* ai);
    Creature* DamageFocus(Player* bot, bool& areaReady);
    bool TankTargets(Player* bot, std::vector<Unit*>& targets);
}
namespace ai::encountergroup { std::shared_ptr<morogrim::State> TideState(Player* bot); }
