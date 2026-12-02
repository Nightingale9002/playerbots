// Appended to the existing production-function test fixture. The native world,
// action registry and trigger clocks remain explicit controlled interfaces.
#include <chrono>
// Count only the measured scan; fixture construction/destruction is excluded.
#include <cstdlib>
#include <new>
#include <cstddef>
namespace allocation_probe {bool active=false;std::size_t calls=0;}
__attribute__((noinline)) void* operator new(std::size_t size){
    if(allocation_probe::active)++allocation_probe::calls;
    if(void* value=std::malloc(size?size:1))return value;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size){return ::operator new(size);}
__attribute__((noinline)) void operator delete(void* value)noexcept{std::free(value);}
void operator delete[](void* value)noexcept{::operator delete(value);}
void operator delete(void* value,std::size_t)noexcept{::operator delete(value);}
void operator delete[](void* value,std::size_t)noexcept{::operator delete(value);}
__attribute__((noinline)) void* operator new(std::size_t size,std::align_val_t alignment){
    if(allocation_probe::active)++allocation_probe::calls;
    std::size_t const align=static_cast<std::size_t>(alignment);
    if(void* value=std::aligned_alloc(align,((size?size:1)+align-1)/align*align))return value;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size,std::align_val_t alignment){return ::operator new(size,alignment);}
void operator delete(void* value,std::align_val_t)noexcept{std::free(value);}
void operator delete[](void* value,std::align_val_t alignment)noexcept{::operator delete(value,alignment);}
void operator delete(void* value,std::size_t,std::align_val_t alignment)noexcept{::operator delete(value,alignment);}
void operator delete[](void* value,std::size_t,std::align_val_t alignment)noexcept{::operator delete(value,alignment);}
int main() {
    constexpr unsigned iterations = 10000, repeats = 5;
    for (bool autonomous : {true, false}) {
        Fixture f;
        f.engine.strategies["default"] = std::make_unique<WorldPacketHandlerStrategy>();
        f.engine.strategies["ready check"] = std::make_unique<ReadyCheckStrategy>();
        for (unsigned n = 0; n < 180; ++n) {
            std::string name = "ordinary combat action " + std::to_string(n);
            f.action<CastSpellAction>(name, false);
            f.rule(name, name, 50, "ordinary combat strategy").active = false;
        }
        // Most handlers in the default packet strategy are not autonomous
        // maintenance. Their source is valid, but their trigger/action is not.
        for (unsigned n = 0; n < 30; ++n) {
            std::string name = "ordinary packet handler " + std::to_string(n);
            f.action(name, false);
            f.rule(name, name, 50, "default").active = false;
        }
        f.action("security check", false); f.action("check mail", false); f.action("ready check", false);
        Trigger& often = f.reactionRule("often", "security check", 50, true, "default");
        often.active = false;
        f.engine.triggers.push_back(new TriggerNode("often", "default", &often, "check mail", 50));
        f.reactionRule("timer", "ready check", 50, true, "ready check").active = false;
        for (unsigned n = 0; n < 24; ++n) {
            std::string name = "registered autonomous action " + std::to_string(n);
            f.action<CastSpellAction>(name, false);
            f.reactionRule(name, name, 50).active = false;
        }
        std::vector<double> timings;
        unsigned lookups = 0, strategies = 0, handled = 0;
        std::size_t allocations = 0;
        for (unsigned repeat = 0; repeat < repeats; ++repeat) {
            f.context.actionLookups = f.engine.strategyLookups = 0;
            allocation_probe::calls = 0; allocation_probe::active = true;
            auto const begin = std::chrono::steady_clock::now();
            for (unsigned tick = 0; tick < iterations; ++tick)
                handled += autonomous ? f.automatic() : f.support();
            allocation_probe::active = false; allocations = allocation_probe::calls;
            timings.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
            lookups = f.context.actionLookups;
            strategies = f.engine.strategyLookups;
        }
        std::sort(timings.begin(), timings.end());
        std::cout << "{\"phase\":\"" << (autonomous ? "autonomous" : "support")
            << "\",\"iterations\":" << iterations << ",\"repeats\":" << repeats
            << ",\"median_ms\":" << timings[repeats / 2]
            << ",\"action_lookups_per_tick\":" << double(lookups) / iterations
            << ",\"strategy_lookups_per_tick\":" << double(strategies) / iterations
            << ",\"heap_allocations_per_tick\":" << double(allocations) / iterations
            << ",\"handled\":" << handled << "}\n";
        assert(handled == 0);
    }
}
