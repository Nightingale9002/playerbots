
#include "playerbot/playerbot.h"
#include "CcTargetValue.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/Action.h"
#include "playerbot/strategy/values/RtiTargetValue.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "playerbot/DecisionWeights.h"
#include "playerbot/PartyControl.h"
#include <algorithm>
#include <cctype>

using namespace ai;

namespace
{
    std::string ControlSpellName(SpellEntry const* spell)
    {
        std::string name = spell->SpellName[0];
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return name;
    }
}

class FindTargetForCcStrategy : public FindTargetStrategy
{
public:
    FindTargetForCcStrategy(PlayerbotAI* ai, std::string spell, std::vector<uint32> spells = {}, bool automatic = false)
        : FindTargetStrategy(ai), spells(spells), automatic(automatic)
    {
        this->spell = spell;
        maxDistance = sPlayerbotAIConfig.sightDistance;
    }

public:
    virtual void CheckAttacker(Unit* creature, ThreatManager* threatManager)
    {
        Player* bot = ai->GetBot();

        AiObjectContext* context = ai->GetAiObjectContext();

        // Automatic CC belongs to priority 4/3; an explicit star authorizes any rank.
        if (!PossibleAttackTargetsValue::IsControlEligible(creature, bot))
            return;
        if (!PossibleAttackTargetsValue::CanStartCrowdControl(creature, bot)) return;
        if (partycontrol::Pending(bot, bot, creature, partycontrol::StopsCast)) return;

        bool const marked = AI_VALUE(ObjectGuid,"rti cc target") == creature->GetObjectGuid()
            || PossibleAttackTargetsValue::IsCcMarked(creature, bot);
        int32 const priority = PossibleAttackTargetsValue::PriorityRankOf(creature);
        // [2026-12-12 站长口径] `cc` 位只禁长控；击晕/定身仍可作为控制手段。
        bool const ignoresControl = targetpolicy::IgnoresControl(PossibleAttackTargetsValue::IgnoreModeOf(creature));
        bool allowsPeriodicDamage = spell == "fear" || spell == "banish";
        if (spells.empty())
        {
            if (!ai->CanCastSpell(spell, creature, true, nullptr, false, true))
                return;
        }
        else
        {
            bool canControl = false;
            for (uint32 id : spells)
            {
                SpellEntry const* info = sServerFacade.LookupSpellInfo(id);
                if (!info || !Spell::CheckTargetCreatureType(creature, info)
                    || creature->IsImmuneToSpell(info, false, EFFECT_MASK_ALL, bot))
                    continue;
                if (ignoresControl && partycontrol::IsLongControl(info))
                    continue;
                std::string const name = ControlSpellName(info);
                bool const allowsDamage = name == "fear" || name == "banish";
                if (!marked && creature->HasAuraType(SPELL_AURA_PERIODIC_DAMAGE) && !allowsDamage)
                    continue;
                SpellCastResult reason = SPELL_CAST_OK;
                Unit* castTarget = bot->getClass() == CLASS_HUNTER ? bot : creature;
                if (!ai->CanCastSpell(id, castTarget, EFFECT_MASK_ALL, true, nullptr, false, true, false, &reason)
                    && reason != SPELL_FAILED_OUT_OF_RANGE && reason != SPELL_FAILED_LINE_OF_SIGHT)
                    continue;
                canControl = true;
                allowsPeriodicDamage = allowsDamage;
                break;
            }
            if (!canControl)
                return;
        }
        if (!marked)
        {
            if (AI_VALUE(ObjectGuid,"current target") == creature->GetObjectGuid()
                || AI_VALUE(ObjectGuid,"rti target") == creature->GetObjectGuid())
                return;

            if (!bot->GetGroup())
                return;

            if (creature->HasAuraType(SPELL_AURA_PERIODIC_DAMAGE) && !allowsPeriodicDamage)
                return;

            // A missing or invalid RTI mark must not suppress other CC candidates.
            if (!automatic && !ai->HasStrategy("cc", BotState::BOT_STATE_COMBAT))
                return;
        }

        {
            // Priority 4 first, then 3. Within a rank retain marked targets
            // and the existing ordinary damage/distance comparison.
            float dps = 0.0f;
            Creature* ccCreature = dynamic_cast<Creature*>(creature);
            CreatureInfo const* info = ccCreature ? ccCreature->GetCreatureInfo() : nullptr;
            if (info)
            {
                float meleeDps = 0.0f;
                float rangedDps = 0.0f;
                if (info->MeleeBaseAttackTime > 0)
                    meleeDps = (info->MinMeleeDmg + info->MaxMeleeDmg) * 500.0f / float(info->MeleeBaseAttackTime);
                if (info->RangedBaseAttackTime > 0)
                    rangedDps = (info->MinRangedDmg + info->MaxRangedDmg) * 500.0f / float(info->RangedBaseAttackTime);
                dps = std::max(meleeDps, rangedDps);
            }

            // 没有近战/远程数据（纯法系）：用等级做保守估计，避免"读条最该被控的法系"永远排不上
            if (dps <= 0.01f)
                dps = float(creature->GetLevel()) * 1.5f;

            float score = dw::Get("cc.dps") * dps
                        + dw::Get("cc.distance") * bot->GetDistance(creature);

            if (!result || priority > bestPriority || (priority == bestPriority
                && ((marked && !bestMarked) || (marked == bestMarked && score > bestScore))))
            {
                result = creature;
                bestPriority = priority;
                bestMarked = marked;
                bestScore = score;
            }
        }
    }

private:
    std::string spell;
    std::vector<uint32> spells;
    bool automatic;
    float maxDistance;
    int32 bestPriority = -1;
    bool bestMarked = false;
    float bestScore = -1e18f;
};

bool CcTargetValue::HasCurrentControl()
{
    std::list<ObjectGuid> possible = AI_VALUE(std::list<ObjectGuid>,"possible targets no los");

    for (std::list<ObjectGuid>::iterator i = possible.begin(); i != possible.end(); ++i)
    {
        ObjectGuid guid = *i;
        Unit* add = ai->GetUnit(guid);
        if (!PossibleAttackTargetsValue::IsControlEligible(add, ai->GetBot()))
            continue;

        // [2026-10-18 站长口径] "bot 在副本中会优先击杀被控制的队友。这是错的。"
        //   被魅惑/精神控制的队友是敌对状态（IsSafe=false），但他**不是怪**：
        //   正确做法是把他当**控制目标**（控住等魅惑结束），而不是当伤害目标。
        Player* bot = ai->GetBot();
        bool const charmedTeammate = add->IsPlayer() && bot &&
            bot->IsInGroup(static_cast<Player*>(add)) && add->HasCharmer();

        if (!ai->IsSafe(add) && !charmedTeammate)
            continue;

        if (ai->HasMyAura(qualifier, add))
            return true;

        if (qualifier == "polymorph")
        {
            if (ai->HasMyAura("polymorph: pig", add))
                return true;
            if (ai->HasMyAura("polymorph: turtle", add))
                return true;
        }
    }

    return false;
}

ObjectGuid CcTargetValue::Calculate()
{
    if (HasCurrentControl())
        return ObjectGuid();

    FindTargetForCcStrategy strategy(ai, qualifier);
    Unit* target = FindTarget(&strategy);
    return target ? target->GetObjectGuid() : ObjectGuid();
}

Unit* CcTargetValue::SelectTarget(PlayerbotAI* ai, std::vector<uint32>& spells, Unit* markedTarget,
    std::vector<Unit*> const* candidates)
{
    CcTargetValue value(ai);
    std::vector<uint32> available;
    for (uint32 id : spells)
    {
        SpellEntry const* info = sServerFacade.LookupSpellInfo(id);
        if (!info)
            continue;
        value.Qualify(ControlSpellName(info));
        if (!value.HasCurrentControl())
            available.push_back(id);
    }
    spells.swap(available);
    if (spells.empty())
        return nullptr;

    FindTargetForCcStrategy strategy(ai, "", spells, candidates != nullptr);
    if (markedTarget)
        strategy.CheckAttacker(markedTarget, &sServerFacade.GetThreatManager(markedTarget));
    if (candidates)
    {
        for (Unit* target : *candidates)
            strategy.CheckAttacker(target, &sServerFacade.GetThreatManager(target));
        return strategy.GetResult();
    }
    return value.FindTarget(&strategy);
}
