#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>

namespace pvp_duel_control
{
    // Set only by the verified loopback native lab during a training duel.
    inline std::atomic<std::uint32_t> trainee{0};
    inline std::atomic<std::uint32_t> peer{0}; // second actor for a scripted parity run only

    // Only the scripted pair is observed. Map threads produce events while
    // the lab thread opens and closes a single bounded observation window.
    struct SpellDamage
    {
        std::uint32_t tick, source, target, spell, amount, absorbed, blocked;
        std::int32_t resisted;
        bool critical;
    };

    // Diagnostic inputs only, independent of thresholds and outcomes.
    struct Draw
    {
        std::uint32_t source, target, spell;
        char const* kind;
        int index, low, high;
        double value;
    };

    class DamageWindow
    {
        std::mutex mutex;
        std::vector<SpellDamage> events;
        std::vector<Draw> draws;
        bool drawsOverflow = false;
        bool active = false, overflow = false;
    public:
        void Begin()
        {
            std::lock_guard<std::mutex> guard(mutex);
            events.clear();
            draws.clear();
            drawsOverflow=false;
            overflow = false;
            active = true;
        }
        void Record(SpellDamage const& event)
        {
            std::lock_guard<std::mutex> guard(mutex);
            if (!active) return;
            if (events.size() >= 256) overflow = true;
            else events.push_back(event);
        }
        void Observe(Draw const& draw)
        {
            auto a=trainee.load(std::memory_order_relaxed), b=peer.load(std::memory_order_relaxed);
            if (!a || !b || !((draw.source==a && draw.target==b) || (draw.source==b && draw.target==a))) return;
            std::lock_guard<std::mutex> guard(mutex);
            if (!active) return;
            if (draws.size()>=512) drawsOverflow=true;
            else draws.push_back(draw);
        }
        bool Finish(std::vector<SpellDamage>& out, std::vector<Draw>& randomInputs, bool& complete)
        {
            std::lock_guard<std::mutex> guard(mutex);
            active = false;
            events.swap(out);
            draws.swap(randomInputs);
            complete=!drawsOverflow;
            return !overflow;
        }
    };
    inline DamageWindow damage;
}
