#pragma once
#include <cstdint>
#include <optional>

class Player;
class Unit;
struct SpellEntry;

namespace ai { namespace targetadmission {
    bool SpellHasPeriodicDamage(SpellEntry const* e);
    bool AllowsEncounterAttack(Player* bot, Unit* caster, Unit* target);
    bool AllowsIdleAttack(Player* bot, Unit* target);
    bool AssignedFear(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);

    // One native effect target. Only a populated decision bypasses later checks.
    struct EncounterSpell
    {
        Player* bot;
        Unit* caster;
        SpellEntry const* spell;
        Unit* target;
        std::uint8_t mask;
        bool direct;

        bool AllowsStart() const;
        std::optional<bool> Opening() const;
        bool AllowsAssignedDispel() const;
        bool AllowsDirectEffects() const;
        bool AllowsHostileEffect(bool damage, bool taunt) const;
        bool AllowsPickup(bool damage, bool taunt) const;
        bool AllowsRole(bool damage, bool taunt, bool assignedControl) const;
        std::optional<bool> PriorityTarget() const;
        std::optional<bool> ReservedTarget(bool damage) const;
        bool DamageHeld() const;
    };

    bool AssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    bool MaintainingControlCast(Player* bot);
    bool RefreshesAssignedControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    bool CanPrecastBanish(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    Player* Controller(Unit* caster);
    bool AllowsAttack(Unit* caster, Unit* target, bool* preserveTarget = nullptr);
    bool AllowsPetAutonomousAttack(Unit* caster, Unit* target);
    bool AllowsOpeningBounce(Player* bot, Unit* primary, Unit* target);
    bool AllowsOpeningChain(Player* bot, Unit* primary, SpellEntry const* spell);
    bool AllowsConsecrationHit(Player* bot, Unit* target);
    bool IsReservedOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
    bool IsManualOpening(Player* bot, Unit* caster, SpellEntry const* spell, Unit* primary);
    bool AllowsDirectSpell(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, std::uint8_t mask);
    bool AllowsUtility(Player* bot, SpellEntry const* spell, Unit* target, std::uint8_t mask);
    bool AllowsPriorityControl(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target, std::uint8_t mask);
    bool CharmDispelTarget(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target);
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
