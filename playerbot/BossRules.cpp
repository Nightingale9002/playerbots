#include "playerbot/playerbot.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "playerbot/BossArena.h"
#include "playerbot/HazardModel.h"
#include "Database/DatabaseEnv.h"
#include "../../../../dep/json/json.hpp"
#include <deque>

namespace
{
    using namespace ai::spread;
    using Json = nlohmann::json;

    // These APIs return borrowed pointers. Keep the old lifetime contract and
    // load once per process, outside the movement/scoring loops.
    struct Policies
    {
        std::deque<std::string> strings;
        std::deque<std::vector<AbilitySpell>> spells;
        std::vector<AbilityRule> abilities;
        std::vector<CombatRule> combat;
        std::vector<PositionRule> positions;
        std::vector<HealingTargetRule> healing;
        std::vector<MovementLockRule> locks;
        std::vector<InterruptTimingRule> interrupts;
        std::map<std::pair<uint32,uint32>,bossarena::Arena> rooms;
        std::map<uint32,std::vector<castavoid::Rule>> casts;

        char const* Keep(Json const& value)
        {
            strings.push_back(value.get<std::string>());
            return strings.back().c_str();
        }

        void Add(std::string const& kind, uint32 map, uint32 entry, Json const& p)
        {
            if (kind == "ability")
            {
                spells.emplace_back();
                auto& list = spells.back();
                for (auto const& pair : p.at("spells"))
                    list.push_back({pair.at(0).get<uint32>(), pair.at(1).get<uint32>()});
                abilities.push_back({map, entry, p.at("owner").get<uint32>(), p.at("kinds").get<uint32>(),
                    list.data(), list.size(), Keep(p.at("avoid")), Keep(p.at("facing")),
                    p.at("degrees").get<float>(), Keep(p.at("handling"))});
            }
            else if (kind == "interrupt")
                interrupts.push_back({map, entry, p.at("spell").get<uint32>(), p.at("remaining_ms").get<uint32>(),
                    p.at("urgent").get<bool>()});
            else if (kind == "movement_lock")
                locks.push_back({map, entry, p.at("cast").get<uint32>(), p.at("aura").get<uint32>(), p.at("radius").get<float>()});
            else if (kind == "block_heal")
                healing.push_back({map, p.at("aura").get<uint32>()});
            else if (kind == "position")
                positions.push_back({map, entry, PositionMechanic(p.at("mechanic").get<uint8>()),
                    p.value("inner",0.f), p.value("inner_margin",0.f), p.value("boom_margin",0.f),
                    p.value("hysteresis",0.f), p.value("hold_ms",0u)});
            else if (kind == "combat")
            {
                std::optional<Point> point;
                if (p.count("backline"))
                {
                    auto const& xyz = p.at("backline");
                    point = Point{xyz.at(0).get<float>(), xyz.at(1).get<float>(), xyz.at(2).get<float>()};
                }
                combat.push_back({map, entry, p.at("ignore_threat").get<bool>(), point, p.at("priority_add").get<uint32>(),
                    p.at("radius").get<float>(), p.value("escape",0u), p.value("ranged",false),
                    p.value("ignored",0u), p.value("melee",0u)});
            }
            else if (kind == "room")
            {
                auto const& h = p.at("hold");
                auto const& b = p.at("bounds");
                rooms.emplace(std::make_pair(map,entry), bossarena::Arena{true, h.at(0).get<float>(), h.at(1).get<float>(),
                    h.at(2).get<float>(), h.at(3).get<float>(), true, nullptr, b.at(0).get<float>(),
                    b.at(1).get<float>(), b.at(2).get<float>(), b.at(3).get<float>()});
            }
            else if (kind == "cast")
                casts[map].push_back({p.at("spell").get<uint32>(), p.at("radius").get<float>(), p.at("cover").get<bool>()});
        }

        Policies()
        {
            auto rows = WorldDatabase.Query(
                "SELECT kind,map,entry,params FROM ai_playerbot_boss_rule WHERE enabled=1 "
                "AND kind IN ('ability','interrupt','movement_lock','block_heal','combat') "
                "UNION ALL SELECT kind,map,entry,params FROM ai_playerbot_boss_position "
                "WHERE enabled=1 AND kind IN ('room','position') "
                "UNION ALL SELECT kind,map,entry,params FROM ai_playerbot_boss_hazard WHERE enabled=1 AND kind='cast'");
            if (!rows)
            {
                sLog.outError("[BOSS] No encounter policies loaded");
                return;
            }
            do
            {
                Field* f = rows->Fetch();
                try
                {
                    Add(f[0].GetString(), f[1].GetUInt32(), f[2].GetUInt32(), Json::parse(f[3].GetString()));
                }
                catch (std::exception const& e)
                {
                    sLog.outError("[BOSS] Invalid %s map=%u entry=%u: %s", f[0].GetString(), f[1].GetUInt32(),
                        f[2].GetUInt32(), e.what());
                }
            } while (rows->NextRow());
        }
    };

    Policies const& EncounterPolicies()
    {
        static Policies const policies;
        return policies;
    }

    template<class T> T const* Data(std::vector<T> const& rules, size_t& count)
    {
        count = rules.size();
        return rules.data();
    }
}

namespace ai::spread
{
    AbilityRule const* AbilityRules(size_t& n) { return Data(EncounterPolicies().abilities,n); }
    CombatRule const* CombatRules(size_t& n) { return Data(EncounterPolicies().combat,n); }
    HealingTargetRule const* HealingTargetRules(size_t& n) { return Data(EncounterPolicies().healing,n); }
    MovementLockRule const* MovementLockRules(size_t& n) { return Data(EncounterPolicies().locks,n); }
    PositionRule const* PositionRules(size_t& n) { return Data(EncounterPolicies().positions,n); }
    InterruptTimingRule const* InterruptTimingRules(size_t& n) { return Data(EncounterPolicies().interrupts,n); }
}

std::optional<bossarena::Arena> bossarena::ConfiguredRoom(uint32 map, uint32 entry)
{
    auto const& rooms = EncounterPolicies().rooms;
    auto it = rooms.find({map,entry});
    if (it == rooms.end()) return std::nullopt;
    return it->second;
}

std::vector<castavoid::Rule> castavoid::ConfiguredCasts(uint32 map)
{
    auto const& casts = EncounterPolicies().casts;
    auto it = casts.find(map);
    return it == casts.end() ? std::vector<Rule>{} : it->second;
}
