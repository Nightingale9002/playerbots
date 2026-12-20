#pragma once
#include "playerbot/EncounterCreatureSearch.h"

#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "Groups/Group.h"
#include "Maps/Map.h"
#include "playerbot/EncounterSpreadPolicy.h"
#include "playerbot/SpreadGeometry.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/encounters/vexallus/vexallus.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "Spells/Spell.h"
#include "Database/DatabaseEnv.h"
#include "Util/Timer.h"
#include <map>
#include <mutex>
#include <string>
#include <vector>

// Encounter choices are database data. This cache returns values, never borrowed
// pointers, so refreshes cannot invalidate a caller's rule.
namespace encountertactics
{
    bool UsesDirectRangeRecovery(Player* bot, Unit* target);
    bool InRangeOfAnchor(Map* map, float x, float y, float z, ai::spread::Point const& anchor,
        float minimum, float maximum);

    struct FormationGeometry
    {
        struct Segment { ai::spread::Point start, end; };
        ai::spread::Point bossDestination, tankDestination;
        std::vector<ai::spread::Point> rangedAnchors;
        std::vector<Segment> meleeCorridors;
        std::vector<ai::spread::Point> healerTankAnchors;

        ai::spread::Point RangedGridCenter() const;
        float ClosestRangedAnchor(float x, float y) const;
        bool OutsideMeleeCorridors(float x, float y, float radius) const;
        bool InRangeOfAnchors(Map* map, float x, float y, float z, float minimum, float maximum) const;
        bool AllowsRangedPosition(Map* map, float x, float y, float z,
            float clearance, float minimum, float maximum) const;
    };
    FormationGeometry FormationFor(Player* member, Unit* boss);
    float FormationMeleeClearance(Player const* member, Unit const* boss);

    struct FocusDecision
    {
        bool ownsFocus = false;
        bool allowsPriorityPreempt = true;
        bool orderedPreemptOnly = false;
    };
    FocusDecision UpdateFocus(PlayerbotAI* ai);

    inline Creature* ManualFocus(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsInCombat() || !bot->GetMap() || !bot->GetGroup()) return nullptr;
        Unit* marked = bot->GetMap()->GetUnit(bot->GetGroup()->GetTargetIcon(7));
        if (!marked || marked->GetTypeId() != TYPEID_UNIT || !marked->IsAlive() || !marked->IsInWorld()
            || !marked->IsInMap(bot) || !bot->CanAttack(marked)
            || marked->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PLAYER)
            || !ai::PossibleAttackTargetsValue::AllowsTarget(marked, bot)
            || ai::PossibleAttackTargetsValue::IsImmuneToDamage(marked, bot)) return nullptr;
        return static_cast<Creature*>(marked);
    }

    inline bool IgnoresThreat(Unit* target)
    {
        if (!target) return false;
        if (ai::kaelthas::PhaseTwo(target)) return true;
        if (ai::delrissa::RandomThreat(target)) return true;
        if (ai::vexallus::EnergyThreatIrrelevant(target)) return true;
        // Zuljin resets threat on entering eagle form, then stays stunned at
        // the center while the vortices attack independently of boss threat.
        if (target->GetTypeId() == TYPEID_UNIT && target->GetEntry() == 23863
            && target->IsAlive() && target->IsInCombat() && target->HasAura(42606)) return true;
        size_t count = 0;
        auto const* rules = ai::spread::CombatRules(count);
        for (size_t i = 0; i < count; ++i)
            if (rules[i].mapId == target->GetMapId() && rules[i].ignoreThreat
                && (rules[i].entry == target->GetEntry() || rules[i].priorityAdd == target->GetEntry())) return true;
        return false;
    }

    inline bool AllowsHealingTarget(Unit const* target)
    {
        if (!target) return true;
        size_t count = 0;
        auto const* rules = ai::spread::HealingTargetRules(count);
        for (size_t i = 0; i < count; ++i)
            if (rules[i].mapId == target->GetMapId() && target->HasAura(rules[i].aura)) return false;
        return true;
    }

    inline bool InterruptWindowOpen(Unit* target)
    {
        if (!target) return false;
        for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
            if (Spell* spell = target->GetCurrentSpell(type))
            {
                // Admission covers the whole active cast. The interrupt planner
                // chooses a late firing time with the configured reaction margin.
                if (spell->getState() == SPELL_STATE_CHANNELING) return true;
                if (spell->getState() == SPELL_STATE_CASTING
                    && spell->GetCastedTime() > 0) return true;
            }
        return false;
    }

    inline bool InterruptAllowed(Unit* target)
    {
        if (!target) return true;
        // Blindeye's shield grants interrupt immunity. Break its native absorb
        // with damage, then spend the assigned interrupt on the exposed cast.
        if (target->GetMapId() == 565 && target->GetEntry() == 18836 && target->HasAura(33147)) return false;
        if (target->IsNonMeleeSpellCasted(false, false, true)
            && ai::targetpolicy::IgnoresInterrupt(ai::PossibleAttackTargetsValue::IgnoreModeOf(target))) return false;
        size_t count = 0;
        auto const* rules = ai::spread::InterruptTimingRules(count);
        for (CurrentSpellTypes type : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
            if (Spell* spell = target->GetCurrentSpell(type))
            {
                if (spell->getState() != SPELL_STATE_CASTING && spell->getState() != SPELL_STATE_CHANNELING)
                    continue;
                for (size_t i = 0; i < count; ++i)
                    if (rules[i].mapId == target->GetMapId() && rules[i].entry == target->GetEntry()
                        && rules[i].spell == spell->m_spellInfo->Id)
                        return spell->getState() == SPELL_STATE_CASTING
                            && (!rules[i].remainingMs || spell->GetCastedTime() <= rules[i].remainingMs);
            }
        return true;
    }

    struct Rule
    {
        float rangedBossDistance = 0.0f;
        float separation = 0.0f;
        bool preferWall = false;
        float healFloor = 0.0f;
        bool openingCooldowns = false;
        std::map<uint8, std::vector<std::string>> openingSpells;
        float subgroupRange = 0.0f;
    };

    inline Rule For(uint32 map, uint32 entry)
    {
        static std::mutex mutex;
        static std::map<std::pair<uint32, uint32>, Rule> rules;
        static uint32 checked = 0;
        static bool loaded = false;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const now = WorldTimer::getMSTime();
        if (!loaded || WorldTimer::getMSTimeDiff(checked, now) >= 5000)
        {
            loaded = true; checked = now;
            auto result = CharacterDatabase.Query(
                "SELECT t.map,t.boss_entry,t.ranged_boss_distance,t.separation,t.prefer_wall,t.heal_floor,t.opening_cooldowns,"
                "COALESCE(c.class,0),COALESCE(c.spell_name,''),COALESCE(c.priority,0) "
                "FROM ai_playerbot_encounter_tactics t LEFT JOIN ai_playerbot_encounter_cooldown c "
                "ON c.map=t.map AND c.boss_entry=t.boss_entry WHERE t.enabled=1 "
                "UNION ALL SELECT 0,0,0,0,0,0,0,0,'',0 ORDER BY 1,2,10 DESC,9");
            std::map<std::pair<uint32, uint32>, Rule> next;
            bool valid = bool(result);
            if (result)
                do
                {
                    Field* f = result->Fetch();
                    uint32 const mapId = f[0].GetUInt32(), boss = f[1].GetUInt32();
                    if (!mapId && !boss) continue;
                    Rule& r = next[{mapId, boss}];
                    r.rangedBossDistance = f[2].GetFloat(); r.separation = f[3].GetFloat();
                    uint32 const wall = f[4].GetUInt32(), opening = f[6].GetUInt32();
                    r.preferWall = wall != 0; r.healFloor = f[5].GetFloat(); r.openingCooldowns = opening != 0;
                    if (!boss || !(r.rangedBossDistance >= 0 && r.rangedBossDistance <= 35)
                        || !(r.separation >= 0 && r.separation <= 30)
                        || !(r.healFloor >= 0 && r.healFloor <= 90) || wall > 1 || opening > 1)
                    { valid = false; break; }
                    uint32 const cls = f[7].GetUInt32();
                    std::string const spell = f[8].GetCppString();
                    if (cls)
                    {
                        if (cls > 11 || cls == 6 || cls == 10 || spell.empty() || spell.size() > 64)
                        { valid = false; break; }
                        r.openingSpells[uint8(cls)].push_back(spell);
                    }
                } while (result->NextRow());
            if (valid) rules.swap(next);
        }
        auto it = rules.find({map, entry});
        Rule result = it == rules.end() ? Rule() : it->second;
        if (map == 565 && entry == 19044)
        {
            result.separation = 8.0f;
            result.subgroupRange = 35.0f;
        }
        return result;
    }

    // Actual engagement is required; merely selecting a boss must not spend CDs.
    inline Unit* Enemy(Player* bot, Rule* rule = nullptr)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsInCombat() || !bot->GetGroup()) return nullptr;
        auto accept = [&](Unit* enemy) -> bool
        {
            if (!enemy || enemy->GetTypeId() != TYPEID_UNIT || !enemy->IsAlive()
                || !enemy->IsInMap(bot) || !enemy->IsInCombat()) return false;
            Rule const r = For(bot->GetMapId(), enemy->GetEntry());
            if (!r.separation && !r.healFloor && !r.openingCooldowns) return false;
            if (rule) *rule = r;
            return true;
        };
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)) continue;
            if (accept(member->GetVictim())) return member->GetVictim();
            for (Unit* enemy : member->getAttackers()) if (accept(enemy)) return enemy;
        }
        return nullptr;
    }
}


namespace ai { namespace wizardofoz {
    constexpr uint32 MapId = 532;
    constexpr uint32 Dorothee = 17535, Strawman = 17543, Roar = 17546, Tinhead = 17547;

    inline bool Actor(uint32 entry)
    {
        return entry == Dorothee || entry == Strawman || entry == Roar || entry == Tinhead;
    }

    inline bool Member(Player* member, Player* bot)
    {
        return member && member->IsAlive() && member->IsInWorld() && !member->IsBeingTeleported()
            && member->IsInMap(bot) && member->GetGroup() == bot->GetGroup();
    }

    inline uint32 KnownSpell(Player* member, char const* name)
    {
        PlayerbotAI* ai = member ? member->GetPlayerbotAI() : nullptr;
        if (!ai) return 0;
        uint32 const id = ai->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
        return id && member->HasSpell(id) ? id : 0;
    }

    inline char const* FireSpell(Player* member)
    {
        switch (member->getClass())
        {
            case CLASS_MAGE: return "scorch";
            case CLASS_WARLOCK: return "searing pain";
            case CLASS_SHAMAN: return "flame shock";
            default: return nullptr;
        }
    }

    // Assignments depend on living party members and learned spells, never on
    // distance ordering, GCD or mana, so a temporary cooldown cannot create two owners.
    inline Player* FearOwner(Player* bot)
    {
        Player* owner = nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (Member(member, bot) && member->GetPlayerbotAI() && !PlayerbotAI::IsTank(member)
                && !PlayerbotAI::IsHeal(member) && member->getClass() == CLASS_WARLOCK
                && KnownSpell(member, "fear") && (!owner || member->GetGUIDLow() < owner->GetGUIDLow()))
                owner = member;
        }
        return owner;
    }

    inline Player* FireOwner(Player* bot)
    {
        Player* owner = nullptr;
        unsigned best = 100;
        Player* fear = FearOwner(bot);
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!Member(member, bot) || !member->GetPlayerbotAI()
                || PlayerbotAI::IsTank(member) || PlayerbotAI::IsHeal(member)) continue;
            char const* spell = FireSpell(member);
            if (!spell || !KnownSpell(member, spell)) continue;
            unsigned const rank = (member->getClass() == CLASS_MAGE ? 0u
                : member->getClass() == CLASS_WARLOCK ? 1u : 2u) + (member == fear ? 3u : 0u);
            if (!owner || rank < best || (rank == best && member->GetGUIDLow() < owner->GetGUIDLow()))
            { owner = member; best = rank; }
        }
        return owner;
    }

    struct Fight
    {
        std::vector<Creature*> actors;
        Creature* lion = nullptr;
        Creature* straw = nullptr;
        bool active = false;
    };

    inline Fight Inspect(Player* bot)
    {
        Fight fight;
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->GetMapId() != MapId
            || !bot->GetGroup() || !bot->GetMap()) return fight;
        auto& store = bot->GetMap()->GetObjectsStore();
        for (auto it = store.begin<Creature>(); it != store.end<Creature>(); ++it)
        {
            Creature* c = it->second;
            if (!c || !c->IsInWorld() || !c->IsAlive() || !Actor(c->GetEntry())
                || !c->IsInMap(bot) || !bot->IsWithinDistInMap(c, 80.0f)) continue;
            fight.actors.push_back(c);
            if (c->GetEntry() == Roar) fight.lion = c;
            if (c->GetEntry() == Strawman) fight.straw = c;
            if (!c->IsInCombat()) continue;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (Member(member, bot) && (c->GetVictim() == member
                    || c->getThreatManager().getThreat(member) > 0)) fight.active = true;
            }
        }
        return fight;
    }

    inline bool ControlLion(Player* bot, Fight const& fight)
    {
        if (!fight.active || !fight.lion || !FearOwner(bot)) return false;
        if (PossibleAttackTargetsValue::IsSkullMarked(fight.lion, bot)) return false;
        int const lionTier = PossibleAttackTargetsValue::ThreatTier(fight.lion, bot);
        // Include actors still in their introduction. The lion must not be
        // released just because the next higher-priority actor is not active yet.
        for (Creature* c : fight.actors)
            if (c != fight.lion && PossibleAttackTargetsValue::AllowsTarget(c, bot)
                && PossibleAttackTargetsValue::ThreatTier(c, bot) >= lionTier) return true;
        return false;
    }

    inline bool ReservedLion(Player* bot, Unit* target)
    {
        if (!bot || !target || target->GetMapId() != MapId || target->GetEntry() != Roar
            || !bot->GetGroup()) return false;
        Fight const fight = Inspect(bot);
        return fight.lion == target && ControlLion(bot, fight);
    }

    inline bool ReleaseLion(Player* bot, Unit* target)
    {
        if (!bot || !target || target->GetMapId() != MapId || target->GetEntry() != Roar
            || !bot->GetGroup()) return false;
        Fight const fight = Inspect(bot);
        return fight.active && fight.lion == target && !ControlLion(bot, fight);
    }

    inline bool AssignedFear(Player* bot, Unit* caster, SpellEntry const* spell, Unit* target)
    {
        return caster == bot && ReservedLion(bot, target) && FearOwner(bot) == bot
            && spell && spell->Id == KnownSpell(bot, "fear");
    }
} }



namespace ai { namespace operalovers {
    constexpr uint32 MapId = 532, Romulo = 17533, Julianne = 17534;
    constexpr float SwitchGap = 5.0f;

    inline bool Actor(Unit* unit)
    {
        return unit && unit->GetMapId() == MapId
            && (unit->GetEntry() == Romulo || unit->GetEntry() == Julianne);
    }

    inline bool Attackable(Creature* boss)
    {
        // Opera fake death deliberately keeps IsAlive() true and health at one.
        return boss && boss->IsInWorld() && boss->IsAlive() && boss->IsInCombat()
            && !boss->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_UNINTERACTIBLE | UNIT_FLAG_IMMUNE_TO_PLAYER);
    }

    inline bool SwitchToOther(float currentHealth, float otherHealth)
    {
        return otherHealth - currentHealth > SwitchGap;
    }

    // One sticky focus per party. Equal health, small fluctuations and the
    // exact five-point boundary preserve it. Fake death switches immediately.
    inline Creature* Focus(Player* bot)
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->GetMapId() != MapId
            || !bot->GetGroup() || !bot->GetMap()) return nullptr;
        Creature* romulo = nullptr;
        Creature* julianne = nullptr;
        bool engaged = false;
        auto& objects = bot->GetMap()->GetObjectsStore();
        for (auto it = objects.begin<Creature>(); it != objects.end<Creature>(); ++it)
        {
            Creature* boss = it->second;
            if (!Actor(boss) || !boss->IsAlive() || !boss->IsInWorld()
                || !boss->IsInMap(bot) || !bot->IsWithinDistInMap(boss, 100.0f)) continue;
            if (boss->GetEntry() == Romulo) romulo = boss;
            else julianne = boss;
            if (!boss->IsInCombat()) continue;
            for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (member && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                    && (boss->GetVictim() == member || boss->getThreatManager().getThreat(member) > 0))
                    engaged = true;
            }
        }
        struct State
        {
            uint32 instance = 0;
            ObjectGuid focus;
        };
        static std::mutex mutex;
        static std::map<uint32, State> states;
        std::lock_guard<std::mutex> lock(mutex);
        uint32 const group = bot->GetGroup()->GetId();
        if (!engaged || (!Attackable(romulo) && !Attackable(julianne)))
        { states.erase(group); return nullptr; }
        State& state = states[group];
        if (state.instance != bot->GetInstanceId()) state = State();
        state.instance = bot->GetInstanceId();
        if (Creature* marked = encountertactics::ManualFocus(bot))
        {
            state.focus = marked->GetObjectGuid();
            return marked;
        }
        Creature* current = romulo && state.focus == romulo->GetObjectGuid() ? romulo
            : julianne && state.focus == julianne->GetObjectGuid() ? julianne : nullptr;
        if (!Attackable(current))
        {
            current = !Attackable(romulo) ? julianne : !Attackable(julianne) ? romulo
                : romulo->GetHealthPercent() > julianne->GetHealthPercent() ? romulo : julianne;
        }
        else
        {
            Creature* other = current == romulo ? julianne : romulo;
            if (Attackable(other) && SwitchToOther(current->GetHealthPercent(), other->GetHealthPercent()))
                current = other;
        }
        state.focus = current->GetObjectGuid();
        return current;
    }

    inline bool AllowsDamage(Player* bot, Unit* target)
    {
        if (!Actor(target)) return true;
        Creature* focus = Focus(bot);
        if (!focus || target == focus) return true;
        if (encountertactics::ManualFocus(bot)) return false;
        // Tanks keep their own boss and their normal threat duties. Stop their
        // damage only when it would widen a gap already beyond five points.
        return PlayerbotAI::IsTank(bot)
            && !SwitchToOther(target->GetHealthPercent(), focus->GetHealthPercent());
    }
} }
