// Appended to the existing production-function test fixture. The native world,
// action registry and trigger clocks remain explicit controlled interfaces.
#include <chrono>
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
        for (unsigned repeat = 0; repeat < repeats; ++repeat) {
            f.context.actionLookups = f.engine.strategyLookups = 0;
            auto const begin = std::chrono::steady_clock::now();
            for (unsigned tick = 0; tick < iterations; ++tick)
                handled += autonomous ? f.automatic() : f.support();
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
            << ",\"handled\":" << handled << "}\n";
        assert(handled == 0);
    }
}
