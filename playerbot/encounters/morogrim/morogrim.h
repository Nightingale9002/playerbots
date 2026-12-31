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
    struct TrapRunner
    {
        unsigned id;
        float eta[3];
    };

    inline void AssignTraps(unsigned (&owners)[3], bool const (&needed)[3],
        std::vector<TrapRunner> const& available)
    {
        // Keep runners already on the way, even when a grave victim returns.
        for (unsigned lane = 0; lane < 3; ++lane)
            if (!needed[lane] || std::none_of(available.begin(), available.end(),
                [&](TrapRunner const& r) { return r.id == owners[lane]; }))
                owners[lane] = 0;

        // The middle trap may only use a spare hunter.
        if (available.size() <= unsigned(needed[0]) + unsigned(needed[1])) owners[2] = 0;
        auto freeRunner = [&](TrapRunner const& r)
        {
            return r.id != owners[0] && r.id != owners[1] && r.id != owners[2];
        };
        if (needed[0] && needed[1] && !owners[0] && !owners[1] && available.size() == 1)
        {
            auto const& runner = available.front();
            owners[runner.eta[1] < runner.eta[0] ? 1 : 0] = runner.id;
            return;
        }
        if (needed[0] && needed[1] && !owners[0] && !owners[1] && available.size() >= 2)
        {
            // Minimize the later arrival, then total travel. Roster order breaks ties.
            float latest = 0, total = 0;
            unsigned pair[2]{};
            for (auto const& a : available)
                for (auto const& b : available)
                {
                    if (a.id == b.id || !freeRunner(a) || !freeRunner(b)) continue;
                    float const end = std::max(a.eta[0], b.eta[1]);
                    float const sum = a.eta[0] + b.eta[1];
                    if (pair[0] && (end > latest || (end == latest && sum >= total))) continue;
                    latest = end;
                    total = sum;
                    pair[0] = a.id;
                    pair[1] = b.id;
                }
            owners[0] = pair[0];
            owners[1] = pair[1];
        }
        for (unsigned lane = 0; lane < 3; ++lane)
        {
            if (!needed[lane] || owners[lane]) continue;
            TrapRunner const* best = nullptr;
            for (auto const& r : available)
                if (freeRunner(r) && (!best || r.eta[lane] < best->eta[lane])) best = &r;
            if (best) owners[lane] = best->id;
        }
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
