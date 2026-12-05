#pragma once
#include <list>

// Explicit grid API double for focused production-body tests. The small world
// fixture is enumerated here; native cell traversal is verified by core build.
using CreatureList = std::list<Creature*>;
namespace arenaqueryfixture
{
    inline unsigned visits = 0;
    inline float x = 0, y = 0, radius = 0;
    inline bool dontLoad = false;
}
namespace MaNGOS
{
    template<class Check> struct CreatureListSearcher
    {
        CreatureList& found;
        Check& check;
        CreatureListSearcher(CreatureList& found, Check& check) : found(found), check(check) {}
        void Visit(Creature* creature) { if (check(creature)) found.push_back(creature); }
    };
}
namespace Cell
{
    template<class Searcher> void VisitAllObjects(float x, float y, Map* map, Searcher& searcher,
        float radius, bool dontLoad)
    {
        ++arenaqueryfixture::visits;
        arenaqueryfixture::x = x;
        arenaqueryfixture::y = y;
        arenaqueryfixture::radius = radius;
        arenaqueryfixture::dontLoad = dontLoad;
        auto& store = map->GetObjectsStore();
        for (auto it = store.template begin<Creature>(); it != store.template end<Creature>(); ++it)
            searcher.Visit(it->second);
    }
}
