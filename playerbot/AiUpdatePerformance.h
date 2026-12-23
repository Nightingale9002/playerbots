#pragma once

#include "Log/Log.h"
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#if defined(__linux__)
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace ai::updateperf
{
    enum class Stage { Prefix, Encounter, Mechanics, Survival, Decision, Fsm, Tail, Engine, Finish, Jump, Count };

    // Covers every UpdateAI return, including gates before DPSFSM's decision
    // counter starts. Only slow updates emit a single line, after measurement.
    class Scope
    {
        using Clock = std::chrono::steady_clock;
        inline static thread_local Scope* current = nullptr;
        inline static thread_local std::uint64_t sequence = 0;
        Scope* previous;
        std::uint32_t guid, map, instance;
        std::uint64_t id, cpuStart;
        Clock::time_point start = Clock::now(), last = start;
        Stage stage = Stage::Prefix;
        std::array<std::uint64_t, unsigned(Stage::Count)> times{};
        std::uint32_t positionRoutes = 0;

        static std::uint64_t CpuMicros()
        {
#if defined(CLOCK_THREAD_CPUTIME_ID)
            timespec time{};
            if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time) == 0)
                return std::uint64_t(time.tv_sec) * 1000000 + time.tv_nsec / 1000;
#endif
            return 0;
        }
        void Enter(Stage next, Clock::time_point now)
        {
            times[unsigned(stage)] += std::chrono::duration_cast<std::chrono::microseconds>(now-last).count();
            stage = next;
            last = now;
        }
    public:
        Scope(std::uint32_t botGuid, std::uint32_t mapId, std::uint32_t instanceId)
            : previous(current), guid(botGuid), map(mapId), instance(instanceId), id(++sequence), cpuStart(CpuMicros())
        { current = this; }
        Scope(Scope const&) = delete;
        Scope& operator=(Scope const&) = delete;
        ~Scope()
        {
            auto const end = Clock::now();
            Enter(Stage::Tail, end);
            current = previous;
            auto const total = std::chrono::duration_cast<std::chrono::microseconds>(end-start).count();
            if (total < 200000) return;
            std::uint64_t const cpuEnd = CpuMicros();
            unsigned tid = 0;
#if defined(__linux__)
            tid = static_cast<unsigned>(::syscall(SYS_gettid));
#endif
            sLog.outError("[BOT-AI-SLOW] guid=%u map=%u inst=%u update=%llu steady_us=%llu total_us=%llu cpu_us=%llu tid=%u "
                "prefix_us=%llu encounter_us=%llu mechanics_us=%llu survival_us=%llu decision_us=%llu fsm_us=%llu tail_us=%llu position_route_attempts=%u engine_us=%llu finish_us=%llu jump_us=%llu",
                guid, map, instance, (unsigned long long)id,
                (unsigned long long)std::chrono::duration_cast<std::chrono::microseconds>(start.time_since_epoch()).count(),
                (unsigned long long)total, (unsigned long long)(cpuStart && cpuEnd >= cpuStart ? cpuEnd-cpuStart : 0), tid,
                (unsigned long long)times[0], (unsigned long long)times[1], (unsigned long long)times[2],
                (unsigned long long)times[3], (unsigned long long)times[4], (unsigned long long)times[5],
                (unsigned long long)times[6], positionRoutes, (unsigned long long)times[7],
                (unsigned long long)times[8], (unsigned long long)times[9]);
        }
        static void Mark(Stage next) { if (current) current->Enter(next, Clock::now()); }
        // Charge nested work only to its own stage and restore the caller on every return.
        class Segment
        {
            Stage prior;
        public:
            explicit Segment(Stage next) : prior(current ? current->stage : Stage::Prefix) { Mark(next); }
            ~Segment() { Mark(prior); }
            Segment(Segment const&) = delete;
            Segment& operator=(Segment const&) = delete;
        };
        static void PositionRoute() { if (current) ++current->positionRoutes; }
    };
}
