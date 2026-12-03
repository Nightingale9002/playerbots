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
        std::vector<encountergroup::ReadyMember> const&,std::uint64_t);
    void NativeSpellLaunched(Unit*,SpellEntry const*,Unit*);
    bool Tick(PlayerbotAI*);
    bool FormationReady(Player*);
    bool OwnsPosition(Player*);
    bool OwnsMisdirection(Player*);
    bool ThreatHold(Player*,Unit*,bool&,bool* control=nullptr);
    bool TankThreat(Player*,Unit*,unsigned,float&);
    bool AllowsTaunt(Player*,Unit*);
    Player* FullHealthPatient(Player*);
    float HealthGoal(Player*,Unit*);
    bool PreparingShatter(Player*);
    bool PreSilence(Player*);
}
