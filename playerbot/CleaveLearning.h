#pragma once

#include "Common.h"

class Player;
class Unit;
struct SpellEntry;
namespace hazard { struct Hazard; }

namespace ai::cleave
{
    // Load persisted death observations once, after spell templates are ready.
    void Load();
    bool IsCleaveSpell(SpellEntry const* spell);
    void ObserveCast(Unit* caster, SpellEntry const* spell);
    void ObserveDeath(Unit* killer, Unit* victim, SpellEntry const* spell);
    bool HasSources(uint32 map);
    // Enrich the public frontal hazard; HazardModel still checks the source and victim.
    bool ConeBlocks(Player* bot, Unit* enemy, float distance, float cosine);
    bool Apply(Player* bot, Unit* enemy, hazard::Hazard& out);
}
