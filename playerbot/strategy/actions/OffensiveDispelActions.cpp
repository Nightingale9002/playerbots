#include "playerbot/playerbot.h"
#include "OffensiveDispelActions.h"
#include "Spells/SpellAuras.h"
#include "playerbot/DecisionWeights.h"
#include "playerbot/PartyControl.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/values/PossibleAttackTargetsValue.h"
#include "AttackAction.h"

#include "playerbot/strategy/values/AttackersValue.h"

using namespace ai;

namespace
{
    // 职业 → 进攻驱散法术名（与各职业 ActionContext 里注册的名字一致）
    char const* DispelSpellForClass(uint8 cls)
    {
        switch (cls)
        {
            case CLASS_PRIEST: return "dispel magic";
            case CLASS_MAGE:   return "spellsteal";
            case CLASS_SHAMAN: return "purge";
            case CLASS_HUNTER: return "tranquilizing shot";
            default:           return nullptr;
        }
    }

    unsigned CountDispellableBuffs(Unit* unit, DispelType dispelType, bool mageSteal)
    {
        if (!unit || !unit->IsInWorld() || !unit->IsAlive())
            return 0;

        unsigned count = 0;
        for (auto const& entry : unit->GetSpellAuraHolderMap())
        {
            SpellAuraHolder* holder = entry.second;
            if (!holder)
                continue;

            SpellEntry const* spell = holder->GetSpellProto();
            if (!spell || spell->Dispel != dispelType)
                continue;

            if (!holder->IsPositive())
                continue;

            if (mageSteal && ai::mage::IsExcludedStealableMagicBuff(spell->Id))
                continue;

            ++count;
        }
        return count;
    }
}

Unit* ai::FindDispelEnemy(PlayerbotAI* ai, std::string& spellName, bool requireCastable)
{
    spellName.clear();
    if (!ai)
        return nullptr;

    Player* bot = ai->GetBot();
    if (!bot)
        return nullptr;

    char const* name = DispelSpellForClass(bot->getClass());
    if (!name)
        return nullptr;

    spellName = name;
    SpellEntry const* dispel = sServerFacade.LookupSpellInfo(
        ai->GetAiObjectContext()->GetValue<uint32>("spell id", spellName)->Get());
    if (!dispel)
        return nullptr;
    bool const hunter = bot->getClass() == CLASS_HUNTER;
    DispelType const dispelType = hunter ? DISPEL_ENRAGE : DISPEL_MAGIC;
    // 法师的 spellsteal 是随机偷一个正面魔法增益：带"野兽之形"的目标整体跳过。
    bool const mageSteal = bot->getClass() == CLASS_MAGE;

    // [2026-10-18] 只挑"正在打我们/我们在打"的敌人（possible attack targets 已过滤可达/可攻击/控制等）
    Value<std::list<ObjectGuid>>* value = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets");
    if (!value)
        return nullptr;

    std::list<ObjectGuid> targets = value->Get();

    // [决策参数化 2026-10-18] 进攻驱散目标打分：增益数量 + 读条 + 威胁等级 - 距离
    Unit* best = nullptr;
    float bestScore = -1e18f;
    for (std::list<ObjectGuid>::const_iterator i = targets.begin(); i != targets.end(); ++i)
    {
        Unit* unit = ai->GetUnit(*i);
        // Charmed allies have a dedicated rescue budget, not an enemy buff rotation.
        if (!unit || partycontrol::CharmedMember(bot, unit)
            || !targetadmission::AllowsDispelTarget(bot, dispel, unit, EFFECT_MASK_ALL))
            continue;
        unsigned const buffCount = CountDispellableBuffs(unit, dispelType, mageSteal);
        if (!buffCount)
            continue;

        // 站长要求（2026-11-19）：目标带"野兽之形"（33499/33949）时整体跳过，
        // 避免 spellsteal 在多个可偷 buff 里随机又偷到它。
        if (mageSteal && ai::mage::HasExcludedStealableMagicBuff(unit))
            continue;

        if (hunter && (!PossibleAttackTargetsValue::IsEngagedAttacker(unit, bot)
            || AttackAction::WaitingForTankThreat(ai, bot, unit)))
            continue;

        if (requireCastable && !ai->CanCastSpell(spellName, unit, EFFECT_MASK_ALL))
            continue;

        float score = dw::Get("dispel.buff_count") * float(buffCount)
                    + dw::Get("dispel.priority_rank") * float(PossibleAttackTargetsValue::PriorityRankOf(unit))
                    + dw::Get("dispel.distance") * bot->GetDistance(unit);
        if (unit->IsNonMeleeSpellCasted(true))
            score += dw::Get("dispel.casting");

        if (score > bestScore)
        {
            bestScore = score;
            best = unit;
        }
    }

    return best;
}

bool DispelEnemyAction::isPossible()
{
    std::string spellName;
    return ai::FindDispelEnemy(ai, spellName) != nullptr;
}

bool DispelEnemyAction::Execute(Event& event)
{
    std::string spellName;
    Unit* target = ai::FindDispelEnemy(ai, spellName, true);
    if (!target)
        return false;

    return ai->CastSpell(spellName, target);
}
