#pragma once
#include "playerbot/SpreadGeometry.h"
#include "playerbot/encounters/hydross/HydrossGrid.h"

namespace encountertactics
{
    struct TerrainGrid
    {
        unsigned map, entry;
        ai::spread::Point center, origin;
        float spacing, radius;
        ai::spread::Point const* points;
        std::size_t count;
    };

    // Only immutable coordinates belong here. Team, role and combat state stay
    // in the coordinator. A registered lattice owns its center independently of tank positions.
    inline TerrainGrid const* FindTerrainGrid(unsigned map, unsigned entry,
        float spacing, float radius)
    {
        static constexpr TerrainGrid grids[] = {
            {548, 21216, ai::hydross::terrain::Center, ai::hydross::terrain::Origin, 6.1f, 40.0f,
                ai::hydross::terrain::Points, sizeof(ai::hydross::terrain::Points) / sizeof(ai::spread::Point)}
        };
        for (auto const& grid : grids)
            if (grid.map == map && grid.entry == entry && grid.spacing == spacing && grid.radius == radius) return &grid;
        return nullptr;
    }
}
