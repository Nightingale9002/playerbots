#pragma once
#include <cstdint>
class Player;
class PlayerbotAI;
class Unit;
struct SpellEntry;
namespace ai::encountergroup { struct ReadyDuties;struct ReadyMember; }
#include <vector>
namespace ai::gruul
{
    void Bind(Player*,Unit*,encountergroup::ReadyDuties const&,
        std::vector<encountergroup::ReadyMember> const&,std::uint64_t,bool stageEntrance);
    void NativeSpellLaunched(Unit*,SpellEntry const*,Unit*);
    bool EncounterInProgress(Player const*);
    bool WaitAtClosedGate(PlayerbotAI*);
    bool Tick(PlayerbotAI*);
    bool FormationReady(Player*);
    bool OwnsMisdirection(Player*);
}
