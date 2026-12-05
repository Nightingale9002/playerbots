#include "../playerbot/MovementPlanningTick.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <thread>

int main()
{
    using namespace ai::movementplanning;
    Cadence first, second;
    assert(first.Begin(0,565,2));
    assert(!first.Begin(499,565,2));
    assert(first.Begin(500,565,2));
    assert(!first.Begin(999,565,2));
    assert(first.Begin(1000,565,2));
    assert(second.Begin(999,565,2)); // Every bot owns its own timer.
    assert(first.Begin(1001,565,3));
    assert(first.Begin(1002,568,3));
    Cadence wrap;
    assert(wrap.Begin(UINT32_MAX-100,565,2));
    assert(!wrap.Begin(398,565,2));
    assert(wrap.Begin(399,565,2));
    assert(Frame::Allowed());
    {
        Frame deferred(false);
        assert(!Frame::Allowed());
        { Frame nativeSkill(true); assert(Frame::Allowed()); }
        assert(!Frame::Allowed());
        bool otherThread=false;
        std::thread worker([&]{ otherThread=Frame::Allowed(); });
        worker.join();
        assert(otherThread);
    }
    assert(Frame::Allowed());
    Cadence migrated;
    std::thread a([&]{ assert(migrated.Begin(1000,565,2)); }); a.join();
    std::thread b([&]{ assert(!migrated.Begin(1100,565,2)); }); b.join();
    assert(migrated.Begin(1500,565,2));
    unsigned spells=0, plans=0;
    Cadence raidBot;
    for(unsigned now=0;now<1000;now+=10)
    {
        Frame frame(raidBot.Begin(now,565,2));
        ++spells;
        if(Frame::Allowed()) ++plans;
    }
    assert(spells==100 && plans==2);
    std::puts("PASS movement cadence boundaries, wraparound, bot/instance/worker isolation, native skill override; 100 decisions / 2 planning frames");
}
