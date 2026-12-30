#pragma once
#include <array>
#include <cstdint>
#include <initializer_list>

class Player;
class PlayerbotAI;
class Unit;

namespace ai::dpsfsm { enum class Spec; }
namespace ai::resources
{
    // For assigned ranged tanks that bypass the normal warlock rotation.
    bool TryTankLifeTap(PlayerbotAI* ai, Unit* enemy);

    // Urgent bypasses economy for normal attacks, never grants cooldown permission.
    enum class Window { Ordinary, Conserve, Urgent, Burn };
    enum class Role { Any, Tank, Healer, Damage };

    // Class distinguishes shared spec names (Holy, Restoration, Protection).
    // Encounter-specific jobs, e.g. an assigned guard, stay in encounter state.
    struct Actor
    {
        Role role;
        unsigned classId;
        dpsfsm::Spec spec;

        constexpr bool Matches(Role duty, unsigned cls = 0,
                               std::initializer_list<dpsfsm::Spec> specs = {}) const
        {
            if ((duty != Role::Any && role != duty) || (cls && classId != cls)) return false;
            if (!specs.size()) return true;
            for (auto candidate : specs)
                if (candidate == spec) return true;
            return false;
        }
    };

    struct Limits { float enter, leave; };

    // Owned by the bot, independent of focus, rotation state and damage counters.
    struct Budget
    {
        struct Sample { std::uint32_t at; float spent; };
        std::array<Sample, 16> history{};
        unsigned next = 0, count = 0;
        std::uint32_t last = 0, capacity = 0, previous = 0;
        float spent = 0, secondsLeft = -1;
        bool low = false;

        void Observe(std::uint32_t now, std::uint32_t mana, std::uint32_t maximum,
                     std::uint32_t reserve, Limits limits)
        {
            if (!maximum) { *this = {}; return; }
            if (maximum != capacity || (count && now - last > 15000))
                *this = {};
            capacity = maximum;
            float const usable = mana > reserve ? float(mana - reserve) : 0.f;
            if (!count || now - last >= 1000)
            {
                // Keep periodic regeneration in the net drain. A large single
                // restore changes usable mana immediately, not the assumed rate.
                if (count && (mana <= previous || mana - previous < maximum / 10))
                    spent += float(previous) - float(mana);
                last = now;
                previous = mana;
                history[next] = {now, spent};
                next = (next + 1) % history.size();
                if (count < history.size()) ++count;
                secondsLeft = -1;
                for (unsigned n = count; n > 1; --n)
                {
                    auto const& first = history[(next + history.size() - n) % history.size()];
                    auto const elapsed = now - first.at;
                    if (elapsed > 15000) continue;
                    if (elapsed >= 10000 && spent > first.spent)
                        secondsLeft = usable * (elapsed / 1000.f) / (spent - first.spent);
                    break;
                }
            }
            float const pct = usable * 100.f / maximum;
            low = pct < (low ? limits.leave : limits.enter)
                || (secondsLeft >= 0.f && secondsLeft < 45.f);
        }

        bool Save(Window window) const
        {
            return window == Window::Conserve || (window == Window::Ordinary && low);
        }
    };
}

namespace ai::encountercombat
{
    resources::Window ManaWindow(Player* bot, Unit* target, dpsfsm::Spec spec);
}
