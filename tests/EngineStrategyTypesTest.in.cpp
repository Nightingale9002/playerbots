// Production method bodies run with explicit strategy/context/Init doubles.
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>

@ENUM@
enum class BotState { BOT_STATE_COMBAT };

void Require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << std::endl;
        std::abort();
    }
}

struct Strategy
{
    std::string name;
    int types;
    std::function<void()> added, removed;
    std::atomic<unsigned> typeReads{0};
    Strategy(std::string name, int types) : name(name), types(types) {}
    std::string getName() { return name; }
    int GetType() { ++typeReads; return types; }
    void OnStrategyAdded(BotState) { if (added) added(); }
    void OnStrategyRemoved(BotState) { if (removed) removed(); }
};

struct AiObjectContext
{
    std::map<std::string, Strategy*> registry;
    std::map<std::string, std::set<std::string>> siblings;
    Strategy* GetStrategy(const std::string& name)
    {
        auto found = registry.find(name);
        return found == registry.end() ? nullptr : found->second;
    }
    std::set<std::string> GetSiblingStrategy(const std::string& name) { return siblings[name]; }
};

struct Engine
{
    explicit Engine(AiObjectContext& context) : aiObjectContext(&context) {}
    void addStrategy(const std::string& name);
    bool removeStrategy(const std::string& name, bool init = true);
    void removeAllStrategies();
    void UpdateStrategyTypes();
    bool ContainsStrategy(StrategyType type);
    void LogAction(const char*, ...) {}
    void Init() { ++inits; }
    AiObjectContext* aiObjectContext;
    std::map<std::string, Strategy*> strategies;
    std::recursive_mutex strategiesMutex;
    @ATOMIC@
    BotState state = BotState::BOT_STATE_COMBAT;
    bool initMode = true;
    unsigned inits = 0;
};

@FUNCTIONS@

// A reusable barrier ensures both engine locks are held before either query.
class Barrier
{
public:
    void Wait()
    {
        std::unique_lock<std::mutex> lock(mutex);
        unsigned const before = generation;
        if (++arrived == 2)
        {
            arrived = 0;
            ++generation;
            ready.notify_all();
        }
        else
            ready.wait(lock, [&] { return before != generation; });
    }
private:
    std::mutex mutex;
    std::condition_variable ready;
    unsigned arrived = 0, generation = 0;
};

int main()
{
    AiObjectContext context;
    Strategy tank("tank", STRATEGY_TYPE_TANK | STRATEGY_TYPE_MELEE);
    Strategy assist("assist", STRATEGY_TYPE_DPS | STRATEGY_TYPE_MELEE);
    Strategy healer("heal", STRATEGY_TYPE_HEAL | STRATEGY_TYPE_RANGED);
    context.registry = {{"tank", &tank}, {"assist", &assist}, {"heal", &healer}};
    Engine first(context), second(context);
    Require(!first.ContainsStrategy(STRATEGY_TYPE_TANK), "new engine is empty");
    tank.added = [&] { Require(first.ContainsStrategy(STRATEGY_TYPE_TANK), "add callback sees inserted role"); };
    tank.removed = [&] { Require(first.ContainsStrategy(STRATEGY_TYPE_TANK), "remove callback sees existing role"); };
    first.addStrategy("tank");
    tank.added = nullptr;
    first.addStrategy("assist");
    Require(first.ContainsStrategy(static_cast<StrategyType>(STRATEGY_TYPE_HEAL | STRATEGY_TYPE_TANK)),
        "combined query retains any-bit semantics");
    first.removeStrategy("tank", false);
    Require(!first.ContainsStrategy(STRATEGY_TYPE_TANK), "removed role is cleared without Init");
    Require(first.ContainsStrategy(STRATEGY_TYPE_MELEE), "removing tank retains shared melee bit");
    Require(!first.removeStrategy("missing"), "missing removal is harmless");
    first.addStrategy("missing");
    Require(first.ContainsStrategy(STRATEGY_TYPE_DPS), "missing addition preserves existing roles");
    context.siblings["heal"] = {"assist"};
    first.addStrategy("heal");
    Require(first.ContainsStrategy(STRATEGY_TYPE_HEAL) && !first.ContainsStrategy(STRATEGY_TYPE_DPS),
        "sibling replacement updates both removed and inserted roles");
    first.addStrategy("heal");
    Require(first.ContainsStrategy(STRATEGY_TYPE_HEAL), "same-name replacement republishes role");
    first.initMode = false;
    first.addStrategy("tank");
    Require(first.inits != 0, "normal mutation Init path was exercised");
    first.removeAllStrategies();
    Require(first.strategyTypes.load() == 0, "clear removes all published role bits");
    std::cout << "PASS: empty/add/remove/shared-bit/sibling/replace/callback/clear semantics" << std::endl;

    tank.removed = nullptr;
    context.siblings.clear();
    first.addStrategy("tank");
    second.addStrategy("tank");
    unsigned const beforeQueries = tank.typeReads.load();
    Barrier barrier;
    auto reciprocal = [&](Engine& own, Engine& other)
    {
        for (unsigned i = 0; i < 2000; ++i)
        {
            std::lock_guard<std::recursive_mutex> lock(own.strategiesMutex);
            barrier.Wait();
            Require(other.ContainsStrategy(STRATEGY_TYPE_TANK), "cross-engine query finds tank");
            barrier.Wait();
        }
    };
    std::thread left(reciprocal, std::ref(first), std::ref(second));
    std::thread right(reciprocal, std::ref(second), std::ref(first));
    left.join();
    right.join();
    Require(tank.typeReads.load() == beforeQueries, "queries never dereference Strategy objects");
    std::cout << "PASS: 4000 reciprocal role queries while both engine locks are held" << std::endl;

    std::atomic<bool> start{false}, done{false};
    std::atomic<unsigned> reads{0};
    std::thread writer([&]
    {
        while (!start.load()) std::this_thread::yield();
        for (unsigned i = 0; i < 10000; ++i)
        {
            first.addStrategy("tank");
            first.addStrategy("assist");
            first.removeStrategy("tank", false);
            first.removeAllStrategies();
        }
        done.store(true);
    });
    std::thread reader([&]
    {
        start.store(true);
        do
        {
            first.ContainsStrategy(STRATEGY_TYPE_TANK);
            first.ContainsStrategy(STRATEGY_TYPE_HEAL);
            ++reads;
        } while (!done.load());
    });
    writer.join();
    reader.join();
    Require(reads.load() != 0 && !first.ContainsStrategy(STRATEGY_TYPE_TANK), "concurrent clear is visible at join");
    std::cout << "PASS: 10000 add/remove/clear cycles concurrent with " << reads.load()
              << " role-query pairs; ASan/UBSan" << std::endl;
}
