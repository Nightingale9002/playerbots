// Controlled player/storage collaborators around production lifecycle bodies.
// Singleton.h and ObjectLifeTime.cpp are compiled from the core, without mocks.
#include "Policies/Singleton.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <list>
#include <map>
#include <string>

static int checks = 0, accesses = 0, accessesBeforeExit = 0, resets = 0;
static int destinationsCreated = 0, destinationsDeleted = 0;
static int pointsCreated = 0, pointsDeleted = 0, guardDepth = 0;
static bool accessorDestroyed = false, verifyReferences = false;

static void require(bool ok, const char* message)
{
    ++checks;
    if (!ok)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::_Exit(2);
    }
}

struct Player { const void* destination = nullptr; const void* point = nullptr; };
static Player players[2];

struct Destination
{
    Destination() { ++destinationsCreated; }
    ~Destination()
    {
        for (const auto& player : players)
            require(!verifyReferences || player.destination != this,
                    "destination freed before live target was revoked");
        ++destinationsDeleted;
    }
};

struct Point
{
    Point() { ++pointsCreated; }
    Point(const Point&) = delete;
    ~Point()
    {
        for (const auto& player : players)
            require(!verifyReferences || player.point != this,
                    "point freed before live target was revoked");
        ++pointsDeleted;
    }
};

template<class T> struct HashMapHolder
{
    using MapType = std::map<int, T*>;
    struct ReadGuard
    {
        explicit ReadGuard(int&) { ++guardDepth; }
        ~ReadGuard() { --guardDepth; }
    };
    static int& GetLock() { static int lock = 0; return lock; }
};

static HashMapHolder<Player>::MapType playerMap;
struct Accessor
{
    ~Accessor() { accessorDestroyed = true; }
    HashMapHolder<Player>::MapType& GetPlayers() { return playerMap; }
    void ExecuteOnAllPlayers(const std::function<void(Player*)>& callback)
    {
        HashMapHolder<Player>::ReadGuard guard(HashMapHolder<Player>::GetLock());
        for (const auto& entry : playerMap)
            callback(entry.second);
    }
};

static Accessor& GetAccessor()
{
    ++accesses;
    return MaNGOS::Singleton<Accessor>::Instance();
}
#define sObjectAccessor GetAccessor()

class TravelMgr
{
public:
    // INSERT_PRODUCTION_DESTRUCTOR
    void Clear();
    void LoadQuestTravelTable();
    void SetNullTravelTarget(Player* player) const
    {
        ++resets;
        player->destination = nullptr;
        player->point = nullptr;
    }
    void Seed()
    {
        destinationMap[1][1].push_back(new Destination());
        destinationMap[1][1].push_back(new Destination());
        pointsMap.try_emplace(1);
        fishPoints.emplace_back();
    }
    std::map<int, std::map<int, std::list<Destination*>>> destinationMap;
    std::map<int, Point> pointsMap;
    std::list<Point> fishPoints;
};
#define sTravelMgr MaNGOS::Singleton<TravelMgr>::Instance()

// INSERT_PRODUCTION_FUNCTIONS

// Register first so verification runs after both production singleton callbacks.
static void VerifyExit()
{
    require(accessorDestroyed, "accessor destructor was not executed");
    require(destinationsCreated == destinationsDeleted, "destination cleanup incomplete");
    require(pointsCreated == pointsDeleted, "point cleanup incomplete");
    require(guardDepth == 0, "player lock leaked");
    std::fprintf(stderr,
        "PASS checks=%d destinations=%d points=%d resets=%d accesses=%d before_exit=%d\n",
        checks, destinationsDeleted, pointsDeleted, resets, accesses, accessesBeforeExit);
}

int main(int argc, char** argv)
{
    require(argc == 2, "one scenario argument required");
    const std::string mode = argv[1];
    require(mode == "late-accessor" || mode == "early-accessor" || mode == "empty" ||
            mode == "runtime" || mode == "repeat", "unknown scenario");
    require(std::atexit(VerifyExit) == 0, "failed to register exit verification");
    playerMap.emplace(1, &players[0]);
    playerMap.emplace(2, &players[1]);
    if (mode == "early-accessor")
        GetAccessor();
    TravelMgr& travel = sTravelMgr;
    if (mode != "early-accessor")
        GetAccessor();

    if (mode == "runtime")
    {
        travel.pointsMap.try_emplace(1);
        travel.fishPoints.emplace_back();
        players[0].point = &travel.pointsMap.at(1);
        players[1].point = &travel.fishPoints.front();
        verifyReferences = true;
        travel.LoadQuestTravelTable();
        require(resets == 2, "runtime initialization must revoke both targets");
        require(pointsDeleted == 2 && travel.pointsMap.empty() && travel.fishPoints.empty(),
                "runtime initialization must clear old point storage");
        require(guardDepth == 0, "runtime initialization retained player lock");
    }
    if (mode != "empty")
        travel.Seed();
    if (mode == "runtime")
    {
        const int calls = accesses;
        travel.LoadQuestTravelTable();
        require(accesses == calls && resets == 2 && destinationsDeleted == 0,
                "nonempty destination guard must remain a no-op");
    }
    if (mode == "repeat")
    {
        travel.Clear();
        travel.Clear();
        require(destinationsDeleted == 2 && pointsDeleted == 2, "repeated Clear failed");
    }
    // Player logout is outside this fixture. Exit owns storage cleanup only.
    players[0] = {};
    players[1] = {};
    accessesBeforeExit = accesses;
    return 0; // Actual libc exit handlers run; no fake destruction flag/throw.
}
