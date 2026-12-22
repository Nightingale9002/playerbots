
#include "playerbot/playerbot.h"
#include "PaladinActions.h"
#include "PaladinAuraPolicy.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include <array>

using namespace ai;

namespace
{
    bool AllowTankImmunity(Player* bot)
    {
        // Tank immunity hands the boss to the party, even at critical HP.
        // Never use Divine Shield or TBC Divine Protection on a tank.
        return !PlayerbotAI::IsTank(bot);
    }

    bool HasOwnedBlessing(PlayerbotAI* ai, Unit* target, const std::vector<std::string>& blessings)
    {
        for (const std::string& blessing : blessings)
        {
            if (ai->HasMyAura(blessing, target) || ai->HasMyAura("greater " + blessing, target))
                return true;
        }

        return false;
    }
}

#ifdef MANGOSBOT_ONE
namespace
{
    enum Blessing : uint8 { Sanctuary, Salvation, Wisdom, Kings, Might, BlessingCount };
    struct BlessingSpells { char const* normal; char const* greater; };
    constexpr BlessingSpells blessingSpells[] = {
        { "blessing of sanctuary", "greater blessing of sanctuary" },
        { "blessing of salvation", "greater blessing of salvation" },
        { "blessing of wisdom", "greater blessing of wisdom" },
        { "blessing of kings", "greater blessing of kings" },
        { "blessing of might", "greater blessing of might" }
    };

    std::array<Blessing, 3> BlessingPriorities(PlayerbotAI* ai, Player* member)
    {
        bool const physical = member->getClass() == CLASS_HUNTER || ai->IsMelee(member);
        // Keep the fire tank's stamina between demon phases. Reapplying
        // Salvation from the same paladin would remove Kings.
        if (member->GetGroup() && leotheras::FireGearFor(member))
            return { Kings, Wisdom, Sanctuary };
        if (ai->IsTank(member) || encountergroup::PlannedTank(ai->GetBot(),member))
            return { Sanctuary, Kings, physical ? Might : Wisdom };
        if (ai->IsHeal(member))
        {
            // Bleed triage overlaps the human threat wipe.
            if (leotheras::InEncounterArea(member)) return { Salvation, Wisdom, Kings };
            return { Wisdom, Kings, BlessingCount };
        }
        return { Salvation, Kings, physical ? Might : Wisdom };
    }

    struct BlessingCaster
    {
        Player* player;
        std::array<float, BlessingCount> range;
    };

    bool CanBless(BlessingCaster const& caster, Player* member, Blessing blessing)
    {
        float const range = caster.range[blessing];
        return range > 0.0f && (caster.player == member
            || (caster.player->IsInMap(member) && caster.player->IsWithinLOSInMap(member)
                && caster.player->GetDistance(member, true, DIST_CALC_COMBAT_REACH) <= range));
    }

    struct BlessingAssignment
    {
        std::array<Player*, 3> casters{};
        int retained = -1;
    };

    // Each paladin can supply one blessing per recipient. Optimize the first,
    // second and third slots in that order, then preserve existing assignments.
    BlessingAssignment AssignBlessings(std::vector<BlessingCaster> const& casters, Player* member,
        std::array<Blessing, 3> const& priorities, std::array<ObjectGuid, 3> const& existing)
    {
        std::array<BlessingAssignment, 8> plans{};
        unsigned provided = 0;
        for (unsigned i = 0; i < priorities.size(); ++i)
            if (existing[i] && std::none_of(casters.begin(), casters.end(), [&](BlessingCaster const& caster)
                { return caster.player->GetObjectGuid() == existing[i] && CanBless(caster, member, priorities[i]); }))
                provided |= 4u >> i;
        plans[provided].retained = 0;
        for (auto const& caster : casters)
        {
            auto next = plans;
            std::array<bool, 3> usable{};
            for (unsigned i = 0; i < priorities.size(); ++i)
                usable[i] = priorities[i] != BlessingCount && CanBless(caster, member, priorities[i]);
            for (unsigned mask = 0; mask < plans.size(); ++mask)
            {
                if (plans[mask].retained < 0)
                    continue;
                for (unsigned i = 0; i < priorities.size(); ++i)
                {
                    unsigned const bit = 4u >> i;
                    if ((mask & bit) || !usable[i])
                        continue;
                    int const retained = plans[mask].retained + (existing[i] == caster.player->GetObjectGuid());
                    if (retained <= next[mask | bit].retained)
                        continue;
                    next[mask | bit] = plans[mask];
                    next[mask | bit].casters[i] = caster.player;
                    next[mask | bit].retained = retained;
                }
            }
            plans = next;
        }
        return *std::find_if(plans.rbegin(), plans.rend(), [](BlessingAssignment const& plan) { return plan.retained >= 0; });
    }
}

std::vector<PaladinBlessingCast> ai::PlanPaladinBlessings(PlayerbotAI* ai)
{
    Player* bot = ai->GetBot();
    if (!bot->IsAlive() || !bot->IsInWorld())
        return {};
    std::vector<Player*> members{bot};
    if (Group* group = bot->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member != bot && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot))
                members.push_back(member);
        }
    std::sort(members.begin(), members.end(), [](Player* a, Player* b) { return a->GetGUIDLow() < b->GetGUIDLow(); });
    std::vector<BlessingCaster> casters;
    for (Player* member : members)
        if (PlayerbotAI* other = member->GetPlayerbotAI(); other && !other->IsRealPlayer() && member->getClass() == CLASS_PALADIN)
        {
            BlessingCaster caster{member, {}};
            bool const reagents = other->HasCheat(BotCheatMask::item) || member->HasItemCount(21177, 1);
            for (unsigned i = 0; i < BlessingCount; ++i)
            {
                float greaterRange = 0.0f;
                other->GetSpellRange(blessingSpells[i].normal, &caster.range[i]);
                if (reagents && other->GetSpellRange(blessingSpells[i].greater, &greaterRange))
                    caster.range[i] = std::max(caster.range[i], greaterRange);
            }
            casters.push_back(caster);
        }

    struct Recipient
    {
        Player* member;
        std::array<Blessing, 3> priorities;
        std::array<ObjectGuid, 3> existing{};
        BlessingAssignment plan;
    };
    std::vector<Recipient> recipients;
    for (Player* member : members)
    {
        Recipient entry{member, BlessingPriorities(ai, member), {}, {}};
        for (unsigned i = 0; i < entry.priorities.size(); ++i)
            if (entry.priorities[i] != BlessingCount)
            {
                auto const& spells = blessingSpells[entry.priorities[i]];
                Aura* aura = ai->GetAura(spells.greater, member);
                if (!aura)
                    aura = ai->GetAura(spells.normal, member);
                if (aura)
                    entry.existing[i] = aura->GetCasterGuid();
            }
        entry.plan = AssignBlessings(casters, member, entry.priorities, entry.existing);
        recipients.push_back(entry);
    }

    std::vector<PaladinBlessingCast> result;
    for (unsigned i = 0; i < 3; ++i)
        for (Recipient const& entry : recipients)
        {
            if (entry.plan.casters[i] != bot || entry.existing[i] == bot->GetObjectGuid()
                || paladinaura::HasBlessingOfProtection(entry.member))
                continue;
            Blessing const blessing = entry.priorities[i];
            // Greater blessings can replace this caster's blessing on every
            // member of the target's class, including other subgroups.
            bool const classAgrees = std::all_of(recipients.begin(), recipients.end(), [&](Recipient const& other)
            {
                if (other.member->getClass() != entry.member->getClass())
                    return true;
                if (paladinaura::HasBlessingOfProtection(other.member)) return false;
                for (unsigned j = 0; j < other.priorities.size(); ++j)
                    if (other.priorities[j] == blessing && other.plan.casters[j] == bot)
                        return true;
                return false;
            });
            result.push_back({entry.member, blessingSpells[blessing].normal,
                classAgrees ? blessingSpells[blessing].greater : nullptr});
        }
    return result;
}

bool AssignPaladinBlessingAction::isPossible()
{
    for (auto const& cast : PlanPaladinBlessings(ai))
    {
        recipient = cast.target;
        for (char const* name : { cast.greaterSpell, cast.spell })
            if (name && ai->CanCastSpell(name, recipient, 0))
            {
                SetSpellName(name, "spell id", true);
                if (CastSpellAction::isPossible())
                    return true;
            }
    }
    recipient = nullptr;
    return false;
}
#endif

bool CastDivineShieldAction::isUseful()
{
    return AllowTankImmunity(bot) && CastBuffSpellAction::isUseful();
}

bool CastDivineShieldAction::Execute(Event& event)
{
    return AllowTankImmunity(bot) && CastBuffSpellAction::Execute(event);
}

bool CastDivineProtectionAction::isUseful()
{
#ifdef MANGOSBOT_TWO
    return CastBuffSpellAction::isUseful(); // Wrath: damage reduction, not TBC immunity.
#else
    return AllowTankImmunity(bot) && CastBuffSpellAction::isUseful();
#endif
}

bool CastDivineProtectionAction::Execute(Event& event)
{
#ifdef MANGOSBOT_TWO
    return CastBuffSpellAction::Execute(event);
#else
    return AllowTankImmunity(bot) && CastBuffSpellAction::Execute(event);
#endif
}

bool ProtSealAction::Execute(Event& event)
{
    bool isEncounter = false;
    // Use seal of vengeance if on a boss, seal of righteousness otherwise, trash, world etc.
    std::list<ObjectGuid> v = context->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();
    for (std::list<ObjectGuid>::iterator i = v.begin(); i!=v.end(); i++)
    {
        Unit* unit = ai->GetUnit(*i);
        if (!unit || !sServerFacade.IsAlive(unit) || unit->IsPlayer())
            continue;

        if (sObjectMgr.IsEncounter(unit->GetEntry(), unit->GetMapId()))
        {
            isEncounter = true;
            break;
        }    
    }
    if (isEncounter && bot->HasSpell(AI_VALUE2(uint32, "spell id", "seal of vengeance")))
        SetSpellName("seal of vengeance");
    else
        SetSpellName("seal of righteousness");
    return CastBuffSpellAction::Execute(event);
}

bool CastPaladinAuraAction::Execute(Event& event)
{
    std::vector<std::string> altAuras;
    std::vector<std::string> haveAuras;
    altAuras.push_back("devotion aura");
    altAuras.push_back("retribution aura");
    altAuras.push_back("concentration aura");
    altAuras.push_back("sanctity aura");
    altAuras.push_back("shadow resistance aura");
    altAuras.push_back("fire resistance aura");
    altAuras.push_back("frost resistance aura");
    altAuras.push_back("crusader aura");

    for (auto aura : altAuras)
    {
        if (AI_VALUE2(uint32, "spell id", aura))
            haveAuras.push_back(aura);
    }

    if (haveAuras.empty())
    {
        return false;
    }

    for (auto aura : haveAuras)
    {
        if (!ai->HasAura(aura, bot))
        {
            uint32 spellDuration = sPlayerbotAIConfig.globalCoolDown;
            bool executed = ai->CastSpell(aura, bot, nullptr, false);
            if (executed)
            {
                SetDuration(1.0f);
            }

            return executed;
        }
    }

    return false;
}

Unit* CastBlessingAction::GetTarget()
{
    return bot;
}

bool CastBlessingAction::isPossible()
{
    Unit* target = GetTarget();
    if (target)
    {
        std::string blessing = GetBlessingForTarget(target);
        if (!blessing.empty())
        {
            SetSpellName(blessing);
            return CastSpellAction::isPossible();
        }
    }

    return false;
}

std::string CastBlessingAction::GetBlessingForTarget(Unit* target)
{
    std::string chosenBlessing = "";
    if (target)
    {
        std::vector<std::string> possibleBlessings = GetPossibleBlessingsForTarget(target);
        // Revalidate ownership at execution time so another action pass cannot
        // replace this paladin's active Wisdom/Salvation with a lower-priority
        // blessing such as Might.
        if (HasOwnedBlessing(ai, target, possibleBlessings))
            return chosenBlessing;

        for (const std::string& blessing : possibleBlessings)
        {
            const std::string greaterBlessing = "greater " + blessing;
            if (!ai->HasAura(blessing, target) && !ai->HasAura(greaterBlessing, target))
            {
                if ((greater && ai->CanCastSpell(greaterBlessing, target, 0, nullptr, true)) ||
                    (!greater && ai->CanCastSpell(blessing, target, 0, nullptr, true)))
                {
                    chosenBlessing = greater ? greaterBlessing : blessing;
                    break;
                }
            }
        }
    }

    return chosenBlessing;
}

std::vector<std::string> CastPveBlessingAction::GetPossibleBlessingsForTarget(Unit* target) const
{
    std::vector<std::string> blessings;
    if (target && target->IsPlayer())
    {
        Player* player = (Player*)target;
        if (ai->IsTank(player))
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of sanctuary", "blessing of kings", "blessing of wisdom", "blessing of light", "blessing of might"  };
            }
            else
            {
                blessings = { "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light", "blessing of wisdom" };
            }
        }
        else if (ai->IsHeal(player))
        {
            blessings = { "blessing of wisdom", "blessing of kings", "blessing of light", "blessing of sanctuary", "blessing of might" };
        }
        else
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of salvation", "blessing of might", "blessing of kings", "blessing of light", "blessing of wisdom", "blessing of sanctuary" };
            }
        }
    }

    return blessings;
}

std::vector<std::string> CastPvpBlessingAction::GetPossibleBlessingsForTarget(Unit* target) const
{
    std::vector<std::string> blessings;
    if (target && target->IsPlayer())
    {
        Player* player = (Player*)target;
        if (ai->IsTank(player))
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light" };
            }
            else
            {
                blessings = { "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light", "blessing of wisdom" };
            }
        }
        else if (ai->IsHeal(player))
        {
            blessings = { "blessing of wisdom", "blessing of kings", "blessing of light", "blessing of sanctuary", "blessing of might" };
        }
        else
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of might", "blessing of kings", "blessing of light", "blessing of wisdom", "blessing of sanctuary" };
            }
        }
    }

    return blessings;
}

std::vector<std::string> CastRaidBlessingAction::GetPossibleBlessingsForTarget(Unit* target) const
{
    std::vector<std::string> blessings;
    if (target && target->IsPlayer())
    {
        Player* player = (Player*)target;
        if (ai->IsTank(player))
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of sanctuary", "blessing of kings", "blessing of wisdom", "blessing of light", "blessing of might"  };
            }
            else
            {
                blessings = { "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light", "blessing of wisdom" };
            }
        }
        else if (ai->IsHeal(player))
        {
            blessings = { "blessing of wisdom", "blessing of kings", "blessing of light", "blessing of sanctuary", "blessing of might" };
        }
        else
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of salvation", "blessing of might", "blessing of kings", "blessing of light", "blessing of wisdom", "blessing of sanctuary" };
            }
        }
    }

    return blessings;
}

Unit* CastBlessingOnPartyAction::GetTarget()
{
    std::vector<std::string> altBlessings;
    std::vector<std::string> haveBlessings;
    altBlessings.push_back("blessing of might");
    altBlessings.push_back("blessing of wisdom");
    altBlessings.push_back("blessing of kings");
    altBlessings.push_back("blessing of sanctuary");
    altBlessings.push_back("blessing of salvation");
    altBlessings.push_back("blessing of light");

    for (auto blessing : altBlessings)
    {
        if (AI_VALUE2(uint32, "spell id", blessing))
        {
            haveBlessings.push_back(blessing);
            haveBlessings.push_back("greater " + blessing);
        }
    }

    if (haveBlessings.empty())
    {
        return nullptr;
    }

    std::string blessList = "";
    for (auto blessing : haveBlessings)
    {
        blessList += blessing;
        if (blessing != haveBlessings[haveBlessings.size() - 1])
        {
            blessList += ",";
        }
    }

    return ai->GetUnit(AI_VALUE2(ObjectGuid, "party member without my aura", blessList));
}

bool CastBlessingOnPartyAction::isPossible()
{
    Unit* target = GetTarget();
    if (target)
    {
        std::string blessing = GetBlessingForTarget(target);
        if (!blessing.empty())
        {
            SetSpellName(blessing);
            return CastSpellAction::isPossible();
        }
    }

    return false;
}

std::string CastBlessingOnPartyAction::GetBlessingForTarget(Unit* target)
{
    std::string chosenBlessing = "";
    if (target)
    {
        std::vector<std::string> possibleBlessings = GetPossibleBlessingsForTarget(target);
        // Multiple paladins may each contribute one blessing, but this
        // paladin must never overwrite its own active blessing when the
        // cached party target survives into the next action pass.
        if (HasOwnedBlessing(ai, target, possibleBlessings))
            return chosenBlessing;

        for (const std::string& blessing : possibleBlessings)
        {
            // Don't cast greater salvation on possible tank classes
            if (greater && blessing == "blessing of salvation" && target->IsPlayer())
            {
                const uint8 playerClass = ((Player*)target)->getClass();
#ifdef MANGOSBOT_TWO
                if (playerClass == CLASS_PALADIN || playerClass == CLASS_WARRIOR || playerClass == CLASS_DRUID || playerClass == CLASS_DEATH_KNIGHT)
#else
                if (playerClass == CLASS_PALADIN || playerClass == CLASS_WARRIOR || playerClass == CLASS_DRUID)
#endif
                {
                    break;
                }
            }

            const std::string greaterBlessing = "greater " + blessing;
            if (!ai->HasAura(blessing, target) && !ai->HasAura(greaterBlessing, target))
            {
                if ((greater && ai->CanCastSpell(greaterBlessing, target, 0, nullptr, true)) ||
                    (!greater && ai->CanCastSpell(blessing, target, 0, nullptr, true)))
                {
                    chosenBlessing = greater ? greaterBlessing : blessing;
                    break;
                }
            }
        }
    }

    return chosenBlessing;
}

std::vector<std::string> CastPveBlessingOnPartyAction::GetPossibleBlessingsForTarget(Unit* target) const
{
    std::vector<std::string> blessings;
    if (target && target->IsPlayer())
    {
        Player* player = (Player*)target;
        if (ai->IsTank(player))
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of sanctuary", "blessing of kings", "blessing of wisdom", "blessing of light", "blessing of might"  };
            }
            else
            {
                blessings = { "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light", "blessing of wisdom" };
            }
        }
        else if (ai->IsHeal(player))
        {
            blessings = { "blessing of wisdom", "blessing of kings", "blessing of light", "blessing of sanctuary", "blessing of might" };
        }
        else if (ai->IsRanged(player))
        {
            if (player->getClass() == CLASS_HUNTER)
            {
                blessings = { "blessing of salvation", "blessing of wisdom", "blessing of kings", "blessing of might", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of salvation", "blessing of kings", "blessing of wisdom", "blessing of light", "blessing of sanctuary", "blessing of might" };
            }
        }
        else
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of salvation", "blessing of might", "blessing of kings", "blessing of light", "blessing of wisdom", "blessing of sanctuary" };
            }
        }
    }
    else
    {
        // Blessings for pets
        blessings = { "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
    }

    return blessings;
}

std::vector<std::string> CastPvpBlessingOnPartyAction::GetPossibleBlessingsForTarget(Unit* target) const
{
    std::vector<std::string> blessings;
    if (target && target->IsPlayer())
    {
        Player* player = (Player*)target;
        if (ai->IsTank(player))
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light" };
            }
            else
            {
                blessings = { "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light", "blessing of wisdom" };
            }
        }
        else if (ai->IsHeal(player))
        {
            blessings = { "blessing of wisdom", "blessing of kings", "blessing of light", "blessing of sanctuary", "blessing of might" };
        }
        else if (ai->IsRanged(player))
        {
            if (player->getClass() == CLASS_HUNTER)
            {
                blessings = { "blessing of wisdom", "blessing of kings", "blessing of might", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of kings", "blessing of wisdom", "blessing of light", "blessing of sanctuary", "blessing of might" };
            }
        }
        else
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of might", "blessing of kings", "blessing of light", "blessing of wisdom", "blessing of sanctuary" };
            }
        }
    }
    else
    {
        // Blessings for pets
        blessings = { "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
    }

    return blessings;
}

std::vector<std::string> CastRaidBlessingOnPartyAction::GetPossibleBlessingsForTarget(Unit* target) const
{
    std::vector<std::string> blessings;
    if (target && target->IsPlayer())
    {
        Player* player = (Player*)target;
        if (ai->IsTank(player))
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of sanctuary", "blessing of kings", "blessing of wisdom", "blessing of light", "blessing of might"  };
            }
            else
            {
                blessings = { "blessing of kings", "blessing of might", "blessing of sanctuary", "blessing of light", "blessing of wisdom" };
            }
        }
        else if (ai->IsHeal(player))
        {
            blessings = { "blessing of wisdom", "blessing of kings", "blessing of light", "blessing of sanctuary", "blessing of might" };
        }
        else if (ai->IsRanged(player))
        {
            if (player->getClass() == CLASS_HUNTER)
            {
                blessings = { "blessing of salvation", "blessing of wisdom", "blessing of kings", "blessing of might", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of salvation", "blessing of kings", "blessing of wisdom", "blessing of light", "blessing of sanctuary", "blessing of might" };
            }
        }
        else
        {
            if (player->getClass() == CLASS_PALADIN)
            {
                blessings = { "blessing of wisdom", "blessing of might", "blessing of kings", "blessing of light", "blessing of sanctuary" };
            }
            else
            {
                blessings = { "blessing of salvation", "blessing of might", "blessing of kings", "blessing of light", "blessing of wisdom", "blessing of sanctuary" };
            }
        }
    }
    else
    {
        // Blessings for pets
        blessings = { "blessing of might", "blessing of kings", "blessing of sanctuary", "blessing of light" };
    }

    return blessings;
}
