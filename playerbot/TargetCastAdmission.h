#pragma once
#include <cstdint>

class Player;
class Unit;
struct SpellEntry;

namespace ai { namespace targetadmission {
    bool SpellHasPeriodicDamage(SpellEntry const* e);
    bool AllowsMaulgarTarget(Player* bot, Unit* caster, Unit* target);
    bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    bool MaintainingControlCast(Player* bot);
    bool RefreshesAssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    bool CanPrecastBanish(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    Player* Controller(Unit* caster);
    bool AllowsAttack(Unit* caster, Unit* target, bool* preserveTarget = nullptr);
    bool AllowsPetAutonomousAttack(Unit* caster, Unit* target);
    bool IsReservedOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    bool IsManualOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* primary);
    bool AllowsVexallusSpell(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, std::uint8_t mask);
    bool AllowsUtility(Player* bot, SpellEntry const* spell, Unit* target, std::uint8_t mask);
    bool AllowsPriorityControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, std::uint8_t mask);
    bool AllowsDispelTarget(Player* bot, SpellEntry const* spell, Unit* target, std::uint8_t mask);
    bool AllowsAoePrimary(Player*, SpellEntry const*, Unit*);
    bool IsEmergencyFear(SpellEntry const* spell);
    bool IsEmergencyStun(SpellEntry const* spell);
    bool AllowsEmergencyControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    bool UtilityOverridesDamageIgnore(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target,
        std::uint8_t mask);
    bool AllowsElementalRescue(Player* bot, Unit* caster, Unit* target);
    bool AllowsLongControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target,
        bool direct, bool assigned);
    bool Allows(Unit* caster, SpellEntry const* spell, Unit* target, std::uint8_t mask, bool direct, Unit* primary = nullptr);
} }
