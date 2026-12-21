#pragma once

class Pet;
class Player;

namespace ai::hunterpet
{
    // Zero keeps the owner's normal pet selection.
    uint32 WindSerpentEntry(Player* owner);
    void PrepareWindSerpent(Pet* pet);
}
