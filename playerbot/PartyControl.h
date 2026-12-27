#pragma once
#include "playerbot/playerbot.h"
#include "Entities/Pet.h"
#include "Groups/Group.h"
#include "Spells/Spell.h"
#include "Util/Timer.h"
#include <map>
#include <mutex>
#include <tuple>

namespace ai { namespace partycontrol {
    struct ControlTask
    {
        ObjectGuid owner, target;
        uint32 spell = 0;
        char const* name = "";
    };

    constexpr uint32 GreaterEarthElemental = 15352;
    constexpr uint32 AngeredEarth = 36213;

    // The normal group lookup follows the charmer, which may be a hostile NPC.
    // Use the player's actual raid membership for rescue and damage protection.
    inline bool CharmedMember(Player const* bot, Unit const* target)
    {
        return bot && target && target != bot && target->IsPlayer() && target->HasCharmer()
            && bot->IsInGroup(target, false, true);
    }

    inline Unit* PartyAttackVictim(Player* bot, Unit* enemy)
    {
        if (!bot || !enemy || !enemy->IsAlive() || !enemy->IsInWorld() || !enemy->IsInMap(bot)
            || !enemy->IsInCombat() || !bot->CanAttack(enemy) || enemy->GetCombatManager().IsInEvadeMode())
            return nullptr;
        Unit* victim = enemy->GetVictim();
        if (!victim || !victim->IsAlive() || !victim->IsInWorld() || !victim->IsInMap(bot)) return nullptr;
        Player const* owner = victim->GetControllingPlayer();
        if (owner && !owner->IsBeingTeleported()
            && (owner == bot || (bot->GetGroup() && bot->GetGroup() == owner->GetGroup()))) return victim;
        return nullptr;
    }

    inline bool IsEarthElemental(Player* bot, Unit* caster)
    {
        return bot && bot->getClass() == CLASS_SHAMAN && caster && caster->GetEntry() == GreaterEarthElemental
            && caster->GetControllingPlayer() == bot;
    }

    enum Kind : uint32 { None = 0, StopsCast = 1, Root = 2 };

    inline uint32 Effects(SpellEntry const* spell, uint8 mask = EFFECT_MASK_ALL)
    {
        if (!spell) return None;
        uint32 kind = spell->Mechanic == MECHANIC_BANISH ? StopsCast : None;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!(mask & (1 << i))) continue;
            if (spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST || spell->EffectMechanic[i] == MECHANIC_BANISH)
                kind |= StopsCast;
            if (!IsAuraApplyEffect(spell, SpellEffectIndex(i))) continue;
            switch (spell->EffectApplyAuraName[i])
            {
                case SPELL_AURA_MOD_CONFUSE: case SPELL_AURA_MOD_FEAR: case SPELL_AURA_MOD_STUN:
                case SPELL_AURA_MOD_CHARM: case SPELL_AURA_MOD_POSSESS:
                case SPELL_AURA_MOD_SILENCE: case SPELL_AURA_MOD_PACIFY_SILENCE:
                    kind |= StopsCast; break;
                case SPELL_AURA_MOD_ROOT: kind |= Root; break;
                default: break;
            }
        }
        return kind;
    }

    inline Spell* ActiveCast(Unit* unit)
    {
        if (!unit) return nullptr;
        for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
            if (Spell* cast = unit->GetCurrentSpell(type))
                if (cast->m_spellInfo && (cast->getState() == SPELL_STATE_CASTING
                    || cast->getState() == SPELL_STATE_CHANNELING)) return cast;
        return nullptr;
    }

    inline bool IsBreakableIncapacitation(SpellEntry const* spell)
    {
        if (!spell || !(spell->AuraInterruptFlags & AURA_INTERRUPT_FLAG_DAMAGE)) return false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (IsAuraApplyEffect(spell, SpellEffectIndex(i))
                && spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN) return true;
        return false;
    }

    // Long control removes an enemy from the kill queue. Instant stuns and
    // silences used as interrupts keep their separate, single-target rules.
    inline bool IsLongControl(SpellEntry const* spell)
    {
        if (!spell) return false;
        // Gouge/Repentance and freezing traps break on damage. Ordinary
        // stuns and roots do not remove an enemy from the damage pack.
        // Death Coil is a short rescue horror. Its own damage and the next
        // pack hit must not be vetoed by the long-control cast reservation.
        if (spell->SpellFamilyName==SPELLFAMILY_WARLOCK && sSpellMgr.GetFirstSpellInChain(spell->Id)==6789)
            return false;
        if (IsBreakableIncapacitation(spell)) return true;
        uint32 const mechanics = GetSpellMechanicMask(spell, EFFECT_MASK_ALL);
        for (uint32 mechanic : {MECHANIC_POLYMORPH, MECHANIC_SAPPED, MECHANIC_SLEEP,
            MECHANIC_FREEZE, MECHANIC_BANISH, MECHANIC_SHACKLE})
            if (mechanics & (1u << (mechanic - 1))) return true;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (IsAuraApplyEffect(spell, SpellEffectIndex(i)))
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_MOD_CONFUSE: case SPELL_AURA_MOD_FEAR:
                    case SPELL_AURA_MOD_CHARM: case SPELL_AURA_MOD_POSSESS: return true;
                    default: break;
                }
        return false;
    }

    // Per-effect admission keeps damage/slow effects separate from long control.
    inline bool IsLongControlEffect(SpellEntry const* spell, SpellEffectIndex effect)
    {
        if (!spell || !IsAuraApplyEffect(spell, effect)) return false;
        switch (spell->EffectApplyAuraName[effect])
        {
            case SPELL_AURA_MOD_ROOT: return false;
            case SPELL_AURA_MOD_STUN:
                if (spell->AuraInterruptFlags & AURA_INTERRUPT_FLAG_DAMAGE) return true;
                break;
            case SPELL_AURA_MOD_CONFUSE: case SPELL_AURA_MOD_FEAR:
            case SPELL_AURA_MOD_CHARM: case SPELL_AURA_MOD_POSSESS: return true;
            default: break;
        }
        uint32 const mechanics = GetSpellMechanicMask(spell, uint8(1u << effect));
        for (uint32 mechanic : {MECHANIC_POLYMORPH, MECHANIC_SAPPED, MECHANIC_SLEEP,
            MECHANIC_FREEZE, MECHANIC_BANISH, MECHANIC_SHACKLE})
            if (mechanics & (1u << (mechanic - 1))) return true;
        return false;
    }

    inline bool HasLongControl(Unit* target)
    {
        if (!target) return false;
        for (auto const& application : target->GetSpellAuraHolderMap())
            if (auto const* holder = application.second)
                if (!holder->IsDeleted() && IsLongControl(holder->GetSpellProto())) return true;
        return false;
    }

    // [2026-12-12 站长口径] 坦克只与适合原地隔离的长控保持距离。
    //   恐惧把怪赶走、击晕/迷乱（含被伤害打破的凿击类）会自己回到原位，都不该拖着整包怪换位。
    inline bool IsTankSeparationControl(SpellEntry const* spell)
    {
        if (!IsLongControl(spell)) return false;
        uint32 const mechanics = GetSpellMechanicMask(spell, EFFECT_MASK_ALL);
        uint32 const excluded = 1u << (MECHANIC_FEAR - 1)
            | 1u << (MECHANIC_BANISH - 1) | 1u << (MECHANIC_STUN - 1)
            | 1u << (MECHANIC_KNOCKOUT - 1) | 1u << (MECHANIC_DISORIENTED - 1)
            | 1u << (MECHANIC_HORROR - 1) | 1u << (MECHANIC_TURN - 1);
        if (mechanics & excluded) return false;
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
            if (IsAuraApplyEffect(spell, SpellEffectIndex(i)))
                switch (spell->EffectApplyAuraName[i])
                {
                    // Polymorph/Freeze/Shackle also use MOD_CONFUSE or MOD_STUN;
                    // their mechanics above keep them separated. Only a
                    // damage-breakable stun aura (Gouge shape) is excluded here.
                    case SPELL_AURA_MOD_FEAR: return false;
                    case SPELL_AURA_MOD_STUN:
                        if (spell->AuraInterruptFlags & AURA_INTERRUPT_FLAG_DAMAGE) return false;
                        break;
                    default: break;
                }
        return true;
    }

    inline bool HasTankSeparationControl(Unit* target)
    {
        if (!target) return false;
        for (auto const& application : target->GetSpellAuraHolderMap())
            if (auto const* holder = application.second)
                if (!holder->IsDeleted() && holder->GetAuraDuration() != 0
                    && IsTankSeparationControl(holder->GetSpellProto())) return true;
        return false;
    }

    struct ControlExecution
    {
        ObjectGuid owner;
        uint32 spell = 0;
        explicit operator bool() const { return owner && spell; }
    };

    namespace executiondetail
    {
        using Key = std::tuple<uint32, uint32, uint32, ObjectGuid>;
        struct State
        {
            ControlExecution execution;
            uint32 observed = 0;
            bool broken = false;
        };
        inline bool InGrace(State const& state, uint32 now)
        {
            return WorldTimer::getMSTimeDiff(state.observed, now) < 3000;
        }
        inline std::map<Key, State>& Records()
        {
            static std::map<Key, State> records;
            return records;
        }
        inline std::mutex& Mutex()
        {
            static std::mutex mutex;
            return mutex;
        }
        inline Key Scope(Player* owner, Unit* target)
        {
            return {owner->GetMapId(), owner->GetInstanceId(), owner->GetGroup()->GetId(), target->GetObjectGuid()};
        }
        inline bool Member(Player* member, Player* observer, Unit* target)
        {
            return member && member->GetGroup() == observer->GetGroup() && member->IsInWorld()
                && member->IsInMap(target) && !member->IsBeingTeleported();
        }
        inline bool NeedsRescue(Player* observer, Unit* target)
        {
            if (!target->IsInCombat() || target->IsCrowdControlled()) return false;
            Unit* victim = target->GetVictim();
            if (!victim || !victim->IsPlayer() || !victim->IsAlive()) return false;
            Player* player = static_cast<Player*>(victim);
            return Member(player, observer, target) && observer->IsFriend(player)
                && !PlayerbotAI::IsTank(player);
        }
        inline void Prune(uint32 now)
        {
            static uint32 lastPrune = 0;
            if (WorldTimer::getMSTimeDiff(lastPrune, now) < 1000) return;
            lastPrune = now;
            for (auto it = Records().begin(); it != Records().end();)
                if (WorldTimer::getMSTimeDiff(it->second.observed, now) > 120000) it = Records().erase(it);
                else ++it;
        }

        inline void Record(Unit* caster, SpellEntry const* spell, Unit* target, bool broken)
        {
            if (!caster || !target || !IsLongControl(spell) || !caster->IsAlive()
                || !caster->IsInWorld() || !target->IsAlive() || !target->IsInWorld()
                || !caster->IsInMap(target)) return;
            Unit* ownerUnit = caster->GetTypeId() == TYPEID_PLAYER ? caster : caster->GetOwner();
            Player* owner = ownerUnit && ownerUnit->GetTypeId() == TYPEID_PLAYER ? static_cast<Player*>(ownerUnit) : nullptr;
            if (!owner || !owner->GetGroup() || !owner->IsAlive() || !Member(owner, owner, target)) return;
            uint32 const now = WorldTimer::getMSTime();
            std::lock_guard<std::mutex> lock(Mutex());
            Prune(now);
            auto& record = Records()[Scope(owner, target)];
            record = {{owner->GetObjectGuid(), spell->Id}, now,
                broken || (record.broken && InGrace(record, now))};
        }
    }

    // Called only after the native spell start passed its strict cast check.
    // Planning and CanCastSpell probes never create an execution record.
    inline void RecordLongControlStart(Unit* caster, SpellEntry const* spell, Unit* target)
    {
        executiondetail::Record(caster, spell, target, false);
    }

    inline void RecordLongControlBreak(Unit* caster, SpellEntry const* spell, Unit* target)
    {
        executiondetail::Record(caster, spell, target, true);
    }

    inline ControlExecution ObserveLongControl(Player* observer, Unit* target, bool allowRescue = false)
    {
        if (!observer || !target || !observer->GetGroup() || !observer->IsInWorld()
            || !target->IsAlive() || !target->IsInWorld() || !observer->IsInMap(target)) return {};
        ControlExecution live;
        for (GroupReference* ref = observer->GetGroup()->GetFirstMember(); ref && !live; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!executiondetail::Member(member, observer, target) || !member->IsAlive()) continue;
            for (Unit* actor : {static_cast<Unit*>(member), static_cast<Unit*>(member->GetPet())})
                if (actor && actor->IsAlive() && actor->IsInWorld() && actor->IsInMap(target))
                    if (Spell* cast = ActiveCast(actor))
                        if (IsLongControl(cast->m_spellInfo)
                            && cast->m_targets.getUnitTargetGuid() == target->GetObjectGuid())
                        { live = {member->GetObjectGuid(), cast->m_spellInfo->Id}; break; }
        }
        // An applied aura stays effective when its controller dies. Prefer a
        // real replacement cast above so its living owner can take over.
        bool const casting = bool(live);
        if (!casting)
            for (auto const& application : target->GetSpellAuraHolderMap())
            {
                SpellAuraHolder const* holder = application.second;
                if (!holder || holder->IsDeleted() || holder->GetAuraDuration() == 0
                    || !IsLongControl(holder->GetSpellProto())) continue;
                // Member slots retain offline players; the applied aura remains
                // real even after its caster leaves the live reference list.
                if (observer->GetGroup()->IsMember(holder->GetCasterGuid()))
                { live = {holder->GetCasterGuid(), holder->GetId()}; break; }
                for (GroupReference* ref = observer->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                    if (Player* member = ref->getSource(); executiondetail::Member(member, observer, target))
                        if (holder->GetCasterGuid() == member->GetObjectGuid()
                            || (member->GetPet() && holder->GetCasterGuid() == member->GetPet()->GetObjectGuid()))
                        { live = {member->GetObjectGuid(), holder->GetId()}; break; }
                if (live) break;
            }
        uint32 const now = WorldTimer::getMSTime();
        std::lock_guard<std::mutex> lock(executiondetail::Mutex());
        executiondetail::Prune(now);
        auto const key = executiondetail::Scope(observer, target);
        if (live)
        {
            auto& record = executiondetail::Records()[key];
            record = {live, now, casting && record.broken && executiondetail::InGrace(record, now)};
            return live;
        }
        auto const found = executiondetail::Records().find(key);
        if (found == executiondetail::Records().end()) return {};
        // An early aura loss can send the enemy after a non-tank. Once there
        // is no live cast or aura, release it to the normal tank rescue.
        auto const& record = found->second;
        if (executiondetail::InGrace(record, now))
        {
            if (allowRescue && record.broken && executiondetail::NeedsRescue(observer, target))
                return {};
            for (GroupReference* ref = observer->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource(); executiondetail::Member(member, observer, target)
                    && member->IsAlive() && member->GetObjectGuid() == record.execution.owner)
                    return record.execution;
        }
        executiondetail::Records().erase(found);
        return {};
    }

    inline bool HasBanish(Unit* target)
    {
        if (!target) return false;
        for (auto const& application : target->GetSpellAuraHolderMap())
            if (SpellAuraHolder const* holder = application.second)
                if (!holder->IsDeleted() && holder->GetAuraDuration() != 0 && holder->HasMechanic(MECHANIC_BANISH)) return true;
        return false;
    }

    inline bool PendingLongControl(Player* bot, Unit* actor, Unit* target)
    {
        auto pending = [&](Unit* member)
        {
            if (!member || member == actor || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(target)) return false;
            Spell* cast = ActiveCast(member);
            return cast && IsLongControl(cast->m_spellInfo)
                && cast->m_targets.getUnitTargetGuid() == target->GetObjectGuid();
        };
        if (!bot || !target) return false;
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    if (pending(member) || pending(member->GetPet())) return true;
        }
        else if (pending(bot) || pending(bot->GetPet())) return true;
        return false;
    }

    // Read native spell/aura state rather than reserving failed attempts or a
    // fixed timeout. A control which cannot land before the enemy cast ends
    // must not prevent another party member's immediate interrupt.
    inline bool Pending(Player* bot, Unit* actor, Unit* target, uint32 kind)
    {
        if (!bot || !target || !kind) return false;
        if ((kind & StopsCast) && target->IsCrowdControlled()) return true;
        if ((kind & Root) && target->HasAuraType(SPELL_AURA_MOD_ROOT)) return true;
        auto pending = [&](Unit* member)
        {
            if (!member || member == actor || !member->IsAlive() || !member->IsInWorld()
                || !member->IsInMap(target)) return false;
            Spell* cast = ActiveCast(member);
            if (!cast || cast->m_targets.getUnitTargetGuid() != target->GetObjectGuid()
                || !(Effects(cast->m_spellInfo) & kind)) return false;
            if (kind & StopsCast)
                if (Spell* enemyCast = ActiveCast(target))
                    if (cast->GetCastedTime() >= enemyCast->GetCastedTime()) return false;
            return true;
        };
        auto memberPending = [&](Player* member)
        {
            return member && (pending(member) || pending(member->GetPet()));
        };
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (memberPending(ref->getSource())) return true;
        }
        else if (memberPending(bot)) return true;
        return false;
    }
} }
