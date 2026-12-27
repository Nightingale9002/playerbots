#pragma once
#include "playerbot/PartyControl.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Spells/SpellMgr.h"
#include "Spells/SpellTargets.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include <algorithm>
#include <cmath>
#include <list>
#include <vector>

namespace ai { namespace chaincc {
    // [2026-12-05 站长口径] 链式/群体伤害**只给"打了会破控"的目标让路**：
    //   变形、冰冻、定身、闷棍、凿击、束缚亡灵 —— 这些会被伤害解除；
    //   昏迷、恐惧这类伤害**不会**解除的控制不再拦。
    //   旧实现用 `IsCrowdControlled()`（含 UNIT_FLAG_STUNNED）+ partycontrol 的长控记账，
    //   把昏迷也算成"保护"，导致多重射击这种链式技能在昏迷目标上整场放不出来
    //   （2026-12-05 假人实测：`AllowCast → chaincc::Allows` 拦下全部多重，假人带 STUNNED 标记）。
    //   判定口径直接复用 `PossibleAttackTargetsValue::HasBreakableCC()`（同一条"伤害会打破"的清单），
    //   再补上定身（根须类，伤害有几率打破）——这是本次唯一保留的旧保护项。
    inline bool Controlled(Unit* unit, Unit* caster)
    {
        if (!unit || !caster) return false;
        Unit* owner = caster->GetSpellModOwner();
        Player* player = owner && owner->GetTypeId() == TYPEID_PLAYER
            ? static_cast<Player*>(owner) : nullptr;
        // Blade Flurry and Sweeping Strikes check this footprint again on
        // each proc. An ally may be charmed after the buff was activated.
        if (unit->IsPlayer() && PossibleAttackTargetsValue::ProtectBreakableCC(unit, player)) return true;
        if (player && PossibleAttackTargetsValue::HasBreakableCC(unit, player)) return true;
        return unit->HasAuraType(SPELL_AURA_MOD_ROOT);
    }

    inline bool MeleeExtraTargets(uint32 spellId)
    {
        switch (spellId)
        {
            // These self buffs select an extra enemy in the native proc handler;
            // they have no hostile chain-target metadata of their own.
            case 13877: case 33735: // Blade Flurry
            case 12328: case 18765: case 35429: // Sweeping Strikes
            case 22482: case 12723: case 26654: // Their copied attacks
                return true;
            default: return false;
        }
    }

    inline bool Allows(Unit* caster, SpellEntry const* spell, Unit* primary)
    {
        if (!caster || !spell || !caster->IsInWorld()) return true;
        if (MeleeExtraTargets(spell->Id))
        {
            std::list<Unit*> units;
            MaNGOS::AnyUnitInObjectRangeCheck check(caster, ATTACK_DISTANCE);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
            Cell::VisitAllObjects(caster, searcher, ATTACK_DISTANCE);
            for (Unit* unit : units)
                if (unit && unit != caster && unit->IsAlive() && unit->IsInWorld()
                    && unit->IsInMap(caster) && !caster->IsFriend(unit) && Controlled(unit, caster)
                    && caster->IsWithinDistInMap(unit, ATTACK_DISTANCE)
                    && caster->IsWithinLOSInMap(unit, true)) return false;
            return true;
        }
        if (!primary || primary == caster || !primary->IsAlive()
            || !primary->IsInWorld() || !primary->IsInMap(caster)) return true;

        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!IsSpellEffectDamage(*spell, SpellEffectIndex(i))
                || (spell->EffectImplicitTargetA[i] != TARGET_UNIT_ENEMY
                    && spell->EffectImplicitTargetB[i] != TARGET_UNIT_ENEMY)) continue;
            uint32 count = spell->EffectChainTarget[i];
            if (Player* owner = caster->GetSpellModOwner())
                owner->ApplySpellMod(spell->Id, SPELLMOD_JUMP_TARGETS, count, false);
            if (count <= 1) continue;
            if (!caster->IsFriend(primary) && Controlled(primary, caster)) return false;

            float const jump = SpellTargetMgr::GetJumpRadius(spell->Id);
            float minimum = 0.f, searchRange = 0.f;
            GetChainJumpRange(spell, SpellEffectIndex(i), minimum, searchRange);
            Unit* anchor = spell->HasAttribute(SPELL_ATTR_EX2_CHAIN_FROM_CASTER)
                || spell->HasAttribute(SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING) ? caster : primary;
            // Native hunter minimum-range pruning retains its first candidate.
            // Keep every possible relay here, including one inside that minimum.
            float cone = M_PI_F / 3.f;
            if (SpellCone const* data = sSpellCones.LookupEntry<SpellCone>(sSpellMgr.GetFirstSpellInChain(spell->Id)))
                cone = G3D::toRadians(data->coneAngle);
            float const scan = std::sqrt(caster->GetDistance(anchor, true, DIST_CALC_NONE)) + searchRange + 5.f;
            std::list<Unit*> units;
            MaNGOS::AnyUnitInObjectRangeCheck check(caster, scan);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(units, check);
            Cell::VisitAllObjects(caster, searcher, scan);
            units.remove_if([&](Unit* unit)
            {
                return !unit || unit == primary || unit == caster || !unit->IsAlive()
                    || !unit->IsInWorld() || !unit->IsInMap(caster) || caster->IsFriend(unit)
                    || !anchor->IsWithinDistInMap(unit, searchRange)
                    || (spell->HasAttribute(SPELL_ATTR_EX5_MELEE_CHAIN_TARGETING)
                        && !caster->HasInArc(unit, cone));
            });

            // Check every possible route within the native jump budget. A CC
            // unit need not win the nearest-target tie to prohibit the cast.
            std::vector<Unit*> frontier{primary};
            for (uint32 hop = 1; hop < count && !frontier.empty(); ++hop)
            {
                std::vector<Unit*> next;
                for (auto it = units.begin(); it != units.end();)
                {
                    Unit* unit = *it;
                    bool const reachable = std::any_of(frontier.begin(), frontier.end(), [&](Unit* from)
                    {
                        return from->GetDistance(unit, true, DIST_CALC_NONE) <= jump * jump
                            && (unit->IgnoreLosWhenCastingOnMe() || from->IsWithinLOSInMap(unit, true));
                    });
                    if (!reachable) { ++it; continue; }
                    // Other immunities must not hide a protected control.
                    // Active Banish is explicitly exempt from this guard.
                    if (Controlled(unit, caster)) return false;
                    if (caster->CanAttack(unit)) next.push_back(unit);
                    it = units.erase(it);
                }
                frontier.swap(next);
            }
        }
        return true;
    }
} }
