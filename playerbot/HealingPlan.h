#pragma once

#include "playerbot/EncounterStateStore.h"
#include <algorithm>
#include <map>
#include <vector>

namespace ai::healplan
{
    // Offers contain only targets that survived this healer's duty, range,
    // line-of-sight and triage checks. No Unit pointers outlive this tick.
    struct Patient
    {
        uint32 guid;
        float distance, hpPct;
    };

    struct Offer
    {
        uint32 at = 0;
        float mana = 0;
        std::vector<Patient> patients;
        uint32 yieldSince = 0;
    };

    struct Plan
    {
        std::map<uint32, Offer> offers;

        // Let a ready peer with substantially more mana cover one ordinary
        // deficit. Never wait indefinitely for an offer to turn into a cast.
        template<class Ready>
        void Balance(uint32 now, uint32 self, float mana, std::vector<Patient> const& needs,
            Ready ready, std::vector<uint32>& deferred)
        {
            constexpr uint32 validMs = 350;
            constexpr float manaGap = 20.f;
            auto& mine = offers[self];
            mine.at = now;
            mine.mana = mana;
            mine.patients = needs;
            for (auto it = offers.begin(); it != offers.end(); )
                if (now - it->second.at > validMs) it = offers.erase(it);
                else ++it;
            if (mine.yieldSince && now - mine.yieldSince >= validMs)
            {
                mine.yieldSince = 0;
                return;
            }
            std::vector<uint32> taken;
            for (auto const& need : needs)
            {
                if (need.hpPct>=100.f) break;
                uint32 best = 0;
                float bestMana = 0, bestDistance = 0;
                for (auto const& pair : offers)
                {
                    auto const& peer = pair.second;
                    if (peer.mana < mana + manaGap || peer.mana < bestMana
                        || std::find(taken.begin(), taken.end(), pair.first) != taken.end()) continue;
                    auto const hit = std::find_if(peer.patients.begin(), peer.patients.end(),
                        [&](Patient const& p) { return p.guid == need.guid; });
                    if (hit == peer.patients.end() || (peer.mana == bestMana && hit->distance >= bestDistance)
                        || !ready(pair.first, need.guid)) continue;
                    best = pair.first;
                    bestMana = peer.mana;
                    bestDistance = hit->distance;
                }
                if (best)
                {
                    taken.push_back(best);
                    deferred.push_back(need.guid);
                }
            }
            if (taken.empty()) mine.yieldSince = 0;
            else if (!mine.yieldSince) mine.yieldSince = now;
        }
    };
}
