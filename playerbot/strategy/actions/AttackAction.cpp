#include "playerbot/EncounterCombat.h"
#include "playerbot/FrostRescue.h"
#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/BotCombatRank.h"

#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/DuelTargetValue.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/BehaviorAudit.h"
#include "AttackAction.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/strategy/TankSplit.h"
#include "MotionGenerators/MovementGenerator.h"
#include "Tools/Formulas.h"
#include "AI/BaseAI/CreatureAI.h"
#include "playerbot/LootObjectStack.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/generic/CombatStrategy.h"
#include "playerbot/strategy/values/ThreatValues.h"
#include "playerbot/CombatMovementState.h"
#include "playerbot/CombatControl.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/CreatureThreatRules.h"
#include "playerbot/BossBurstControl.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "Combat/ThreatManager.h"
#include "Spells/SpellMgr.h"
#include "playerbot/HunterMisdirection.h"
#include "Spells/SpellAuras.h"
#include "Spells/Spell.h"
#include "Spells/SpellTargets.h"
#include "Server/DBCStores.h"
#include "Globals/ObjectAccessor.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "playerbot/SpellTargetAdmission.h"
#include <map>
#include <cmath>
#include <limits>
#include <set>
#include <utility>
#include <tuple>
#include <vector>

using namespace ai;

bool AttackAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();

    Unit* target = ai::dpsfsm::ActiveEncounterFocusTarget(bot);
    if (!target)
        target = GetTarget();
    if (target && target->IsInWorld() && target->GetMapId() == bot->GetMapId())
    {
        return Attack(requester, target);
    }

    return false;
}

bool AttackMyTargetAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    if(requester)
    {
        const ObjectGuid guid = requester->GetSelectionGuid();
        if (guid)
        {
            if (AttackOrdered(requester, ai->GetUnit(guid)))
                return true;
        }
        else if (verbose)
        {
            ai->TellError(requester, "You have no target");
        }
    }

    return false;
}

bool AttackRTITargetAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    Unit* rtiTarget = ai->GetUnit(AI_VALUE(ObjectGuid, "rti target"));

    if (rtiTarget && rtiTarget->IsInWorld() && rtiTarget->GetMapId() == bot->GetMapId())
    {
        if (AttackOrdered(requester, rtiTarget))
            return true;
    }
    else
    {
        ai->TellError(requester, "I dont see my rti attack target");
    }

    return false;
}

bool AttackMyTargetAction::isUseful()
{
    return !ai->ContainsStrategy(STRATEGY_TYPE_HEAL) || ai->HasStrategy("offdps", BotState::BOT_STATE_COMBAT);
}

bool AttackRTITargetAction::isUseful()
{
    return !ai->ContainsStrategy(STRATEGY_TYPE_HEAL) || ai->HasStrategy("offdps", BotState::BOT_STATE_COMBAT);
}

bool AttackAction::AttackOrdered(Player* requester, Unit* target)
{
    if (!isPossible() || !target || !ai->IsSafe(target) || !bot->CanAttack(target))
        return false;

    return Attack(requester, target, true);
}

bool AttackAction::Attack(Player* requester, Unit* target, bool ordered)
{
    if (encountercombat::gauntlet::Travel(bot) == encountercombat::gauntlet::Ride::Riding)
        return false;

    if (Unit* focus = encountercombat::ForcedAttackTarget(bot)) target = focus;
    else if (!ordered)
    {
        Unit* focus = ai::dpsfsm::ActiveEncounterFocusTarget(bot);
        if (!focus) focus = ai::dpsfsm::ActivePriorityTarget(bot);
        if (focus) target = focus;
    }
    // Engine auto attacks must honor the same handoff as the tank FSM.
    if (!tanksplit::AllowsPullAttack(bot, target)) return false;
    PullStrategy* pull = ordered ? PullStrategy::Get(ai) : nullptr;
    bool const manualOpening = pull && pull->IsManualPullTarget(target);
    if (!PossibleAttackTargetsValue::AllowsDamageTarget(target, bot, manualOpening)) return false;
    MotionMaster &mm = *bot->GetMotionMaster();
	if (mm.GetCurrentMovementGeneratorType() == TAXI_MOTION_TYPE || (bot->IsFlying() && WorldPosition(bot).currentHeight() > 10.0f))
    {
        if (verbose)
        {
            ai->TellPlayerNoFacing(requester,BOT_TEXT("I cannot attack in flight"));
        }

        return false;
    }

    if (IsTargetValid(requester, target))
    {
        // A failed route action must leave recovery available without letting a
        // lower-priority automatic attack begin the fight before the same preparation.
        uint64 const admissionCall = ai->TracePullAdmission("attack-before-preparation", target);
        bool const preparationBlocked = ai::dpsfsm::WaitingForPreparation(ai, target);
        ai->TracePullAdmission("attack-preparation-blocked", target, int(preparationBlocked), admissionCall);
        if (preparationBlocked)
            return false;
        if (bot->IsMounted() && (ordered || sServerFacade.GetDistance2d(bot, target) < 40.0f || bot->IsFlying()))
        {
            ai->Unmount();
            
            if (bot->IsFlying())
            {
                return true;
            }
        }

        ObjectGuid guid = target->GetObjectGuid();
        bot->SetSelectionGuid(target->GetObjectGuid());

        Unit* oldTarget = ai->GetUnit(AI_VALUE(ObjectGuid, "current target"));
        if(oldTarget)
        {
            SET_AI_VALUE(ObjectGuid, "old target", oldTarget->GetObjectGuid());
        }

        behavoraudit::Note(bot, behavoraudit::Kind::Target, "attack-action", "attack", "");
        SET_AI_VALUE(ObjectGuid, "current target", target->GetObjectGuid());
        AI_VALUE(LootObjectStack*, "available loot")->Add(guid);

        WaitForAttackStrategy* strategy = WaitForAttackStrategy::Get(ai);
        bool isWaitingForAttack = false;
        Pet* pet = bot->GetPet();

        // [threat] DPS 仇恨门覆盖副本和大世界精英：
        //   非坦克 + 队里有活着的坦克 ⇒ 只打"坦克已经有仇恨的目标"或"正在攻击队友的目标"。
        //   放在这里是为了盖住**所有** AttackAction 派生动作（melee / attack anything / dps assist /
        //   attack least hp target / attack rti target ...）—— WaitForAttackMultiplier 的豁免名单
        //   会放过它们（见 CombatStrategy.cpp → WaitForAttackMultiplier::GetValue()）。
        //   这道门禁不依赖 AiPlayerbot.WaitForAttackTime / WaitForAttackThreatPercent 配置。
        if (IsWaitingForTankThreat(target))
        {
            isWaitingForAttack = true;
            // [2026-11-08 站长口径] 门禁命中要真的**停手**，但不能用 `AttackStop(false, true)`：
            //   ① 第二个参数会 `InterruptNonMeleeSpells()` 无差别打断读条 ⇒ 治疗/增益（例如
            //      惩戒骑自补、牧师的盾）会被砍掉，站长口径明令"不能打断治疗友方动作"；
            //   ② 它把 `m_attacking` 清空 ⇒ `GetVictim()` 变 nullptr，本函数后面的
            //      `isWaitingForAttack` 记账/宠物处置与状态机的仇恨门**都看不到这只目标**，
            //      引擎下一拍又按 `current target` 重新 `Attack()` ⇒ 打一下停一下。
            //   `SuspendOffense()` 只清挥砍状态（本体 + 宠物）、只打断**敌对**读条，目标保留。
            ai::dpsfsm::SuspendOffense(bot);
        }

        // [感知层 2026-10-19] "看着近其实过不去"不再硬追：mmap 明确判死路（PATHFIND_NOPATH）⇒ 不接这次攻击。
        //   值本身有三重限制（同图同实例 / 60 码内 / 约 2 秒缓存），超出范围一律返回可达，
        //   所以这条门禁只在"近处的目标确实没有可行路径"时生效，不会影响远处的正常赶路。
        //   放在这里（而不是 isUseful）是因为 current target 刚在几行前被设成本目标，值才对准它。
        if (ordered && oldTarget != target)
            context->GetValue<bool>("target reachable")->Reset();
        if (!AI_VALUE(bool, "target reachable"))
        {
            // [2026-10-24 诊断] "打不完的架"必须能看见：谁因为"够不着"拒绝攻击、目标在哪
            {
                static std::map<ObjectGuid, uint32> s_unreachLogAt;
                uint32 const nnow = WorldTimer::getMSTime();
                uint32& last = s_unreachLogAt[bot->GetObjectGuid()];
                if (!last || WorldTimer::getMSTimeDiff(last, nnow ? nnow : 1) >= 10000)
                {
                    last = nnow ? nnow : 1;
                    sLog.outError("[UNREACH] %s 放弃攻击 %s(entry=%u) self=(%.0f,%.0f) target=(%.0f,%.0f) dist=%.1f",
                        bot->GetName(), target->GetName(), target->GetEntry(),
                        bot->GetPositionX(), bot->GetPositionY(),
                        target->GetPositionX(), target->GetPositionY(), bot->GetDistance(target));
                }
            }
            // [2026-10-24 站长口径] 目标**已经在攻击范围内**就绝不允许"放弃攻击"：
            //   实测 540：全队锁着同一只 12% 血的军团士兵，伤害一直是 0（可达检查把它拦掉了）。
            //   规则：近战范围内 / 施法距离内 ⇒ 忽略"不可达"判定，照打。
            {
                bool const inMelee = bot->GetDistance(target) <= 8.0f;
                float const spellR = ai->GetRange("spell");
                bool const inSpell = spellR > 0.0f && bot->GetDistance(target) <= spellR;
                if (inMelee || inSpell)
                {
                    // 不放弃：继续走正常攻击流程
                    goto attack_proceed;
                }
            }

            // [2026-10-24 站长规矩] 诊断一律 outError（outDetail 会被日志级别过滤掉，等于没写）
            sLog.outError("[UNREACH] %s 放弃攻击 %s(entry=%u) self=(%.0f,%.0f) target=(%.0f,%.0f) dist=%.1f",
                bot->GetName(), target->GetName(), target->GetEntry(),
                bot->GetPositionX(), bot->GetPositionY(),
                target->GetPositionX(), target->GetPositionY(), bot->GetDistance(target));
            if (verbose)
                ai->TellPlayerNoFacing(requester, BOT_TEXT("The target can't be reached"));

            return false;
        }
    attack_proceed:

        if (strategy)
        {
            isWaitingForAttack = strategy->ShouldWait(ai) || isWaitingForAttack;
            if (pet)
            {
                UnitAI* creatureAI = ((Creature*)pet)->AI();
                if (creatureAI)
                {
                    // Don't send the pet to attack if the bot is waiting for attack
                    if (!isWaitingForAttack && (!ai->HasStrategy("stay", BotState::BOT_STATE_COMBAT) || AI_VALUE2(float, "distance", "current target") < ai->GetRange("spell")))
                    {
                        // Reset the pet state if no master
                        if (creatureAI->GetReactState() == REACT_PASSIVE && !ai->GetMaster())
                            creatureAI->SetReactState(REACT_DEFENSIVE);
                        else 
                            PetAttack(requester, target);
                    }
                    else
                    {
                        if (!isWaitingForAttack)
                            PetAttack(requester, target);
                        else
                        {
                            // [2026-11-08] 只在宠物**当前不是 passive** 时记录原状态。
                            //   等待的第二个 tick 当前已经是 passive；旧写法会用 passive
                            //   覆盖掉第一个 tick 记下的 defensive ⇒ PullEndAction 恢复成
                            //   永久被动。DPS 仇恨门自己的 SuspendOffense 也用同一套
                            //   "暂停-恢复"语义，两边都不许把 passive 当成原状态。
                            if (creatureAI->GetReactState() != REACT_PASSIVE)
                                strategy->SetPetReactState(creatureAI->GetReactState());
                            creatureAI->SetReactState(REACT_PASSIVE);

                            // Send pet action packet
                            const ObjectGuid& petGuid = pet->GetObjectGuid();
                            const uint8 flag = ACT_REACTION;
                            const uint32 spellId = REACT_PASSIVE;
                            const uint32 data = (flag << 24) | spellId;

                            WorldPacket packet(CMSG_PET_ACTION);
                            packet << petGuid;
                            packet << data;
                            packet << uint64(0);
                            bot->GetSession()->HandlePetAction(packet);
                            bot->PetSpellInitialize();
                        }
                    }
                }
            }
        }
        else
        {
            // [threat 2026-10-17] 没有"等坦克"策略时也不能让宠物去开"坦克还没仇恨"的怪
            if (!isWaitingForAttack)
                PetAttack(requester, target);
        }

        // [2026-11-19 站长口径·S2] 朝向锚点与 `PlayerbotAI::UpdateFaceTarget()` 一致：
        //   优先 victim（活着 + 在近战距离内 或 正在攻击我），没有可用 victim 才退回本次要打的目标。
        //   以前这里无条件朝 `target`（`current target`），坦克切目标就把背后的 boss 露出来。
        Unit* const faceVictim = bot->GetVictim();
        bool const victimUsable = faceVictim && faceVictim->IsAlive() && faceVictim->IsInWorld()
            && encountercombat::AllowsFacingTarget(bot, faceVictim)
            && (bot->CanReachWithMeleeAttack(faceVictim) || faceVictim->GetVictim() == bot);
        Unit* const faceAnchor = victimUsable ? faceVictim : target;
        if (ai->CanMove() && !sServerFacade.IsInFront(bot, faceAnchor, sPlayerbotAIConfig.sightDistance, CAST_ANGLE_IN_FRONT)
            && !ai::dpsfsm::KeepTankFacing(bot, faceAnchor))
        {
            sServerFacade.SetFacingTo(bot, faceAnchor);
            if (victimUsable && faceAnchor != target && ai->IsTank(bot))
            {
                // 只有"要打的目标 ≠ 正在打我的 victim"这一种才是旧的露背现场；每只 bot 每 5 秒一条。
                static thread_local std::map<uint32, uint32> s_attackFaceLogAt;   // 按地图线程隔离
                uint32 const rawNow = WorldTimer::getMSTime();
                uint32 const now = rawNow ? rawNow : 1;
                uint32& last = s_attackFaceLogAt[bot->GetGUIDLow()];
                if (!last || WorldTimer::getMSTimeDiff(last, now) >= 5000)
                {
                    last = now;
                    sLog.outError("[TANK-FACE] bot=%u anchor=victim victim=%u current=%u indist=%u src=attack",
                        bot->GetGUIDLow(), faceVictim->GetGUIDLow(), target->GetGUIDLow(),
                        bot->CanReachWithMeleeAttack(faceVictim) ? 1 : 0);
                }
            }
        }

        bool result = true;

        // Don't attack target if it is waiting for attack or in stealth
        if (!ai->HasStrategy("stealthed", BotState::BOT_STATE_COMBAT) && !isWaitingForAttack)
        {
            // Don't attack a target that has a high damage shield in melee
            if (!ai->IsRanged(bot) || (sServerFacade.GetDistance2d(bot, target) < 5.0f))
            {
                std::set<Aura*> alreadyDone;
                Unit::AuraList const& vDamageShields = target->GetAurasByType(SPELL_AURA_DAMAGE_SHIELD);
                for (Unit::AuraList::const_iterator i = vDamageShields.begin(); i != vDamageShields.end();)
                {
                    if (alreadyDone.find(*i) == alreadyDone.end())
                    {
                        alreadyDone.insert(*i);
                        uint32 damage = (*i)->GetModifier()->m_amount;

                        // If the damage shield does at least 10% of our max hp on each hit we do, we shouldn't attack
                        if (damage >= bot->GetMaxHealth() * 0.10f)
                        {
                            bot->AttackStop();
                            return false;
                        }

                        i = vDamageShields.begin();
                    }
                    else
                        ++i;
                }
            }

            ai->PlayAttackEmote(1);
            ai->TracePullAdmission("unit-attack-before", target, -1, admissionCall);
            bool const melee = !ai->IsRanged(bot) || sServerFacade.GetDistance2d(bot, target) < 5.0f;
            result = bot->Attack(target, melee) || (ordered && bot->GetVictim() == target);
            ai->TracePullAdmission("unit-attack-after", target, int(result), admissionCall);
        }

        if (result)
        {
            if (ordered)
                SET_AI_VALUE(ObjectGuid, "attack target", target->GetObjectGuid());

            // Force change combat state to have a faster reaction time
            ai->OnCombatStarted();
            if (ordered && !isWaitingForAttack && ai->CanMove() && !bot->IsMounted())
                ai->DoSpecificAction(ai->IsRanged(bot) ? "reach spell" : "reach melee", Event(), true);
        }

        return result;
    }

    return false;
}

// Shared DPS admission gate. Explicit (map, creature entry) database rules apply
// to normal mobs, elites and bosses, including outside instances. They take
// precedence over ordinary-mob/flare exemptions; tanks and healers stay exempt.
// Without an explicit rule, preserve the default instance tank-threat gate.
// A configured Nth tank must exist and establish threat; do not fall back to the
// main tank if it is absent. Configured percentage and global opening lead both
// apply. Returning true suspends offense while retaining the selected target.
bool AttackAction::UsesRankedTankCeiling(Unit* target, Player* bot)
{
    return encountercombat::RankedTankCeiling(target, bot);
}

bool AttackAction::IsEliteThreatTarget(Unit const* target)
{
    return target && target->GetTypeId() == TYPEID_UNIT && static_cast<Creature const*>(target)->IsElite();
}

namespace
{
    bool HasThreatTank(PlayerbotAI* ai, Player* bot)
    {
        Group* group = bot->GetGroup();
        if (!group) return false;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (member && member != bot && member->IsInWorld() && !member->IsBeingTeleported()
                && member->IsInMap(bot) && member->IsAlive() && ai->IsTank(member)) return true;
        }
        return false;
    }
}

bool AttackAction::ShouldControlThreat(PlayerbotAI* ai, Player* bot, Unit* target, bool strictEliteArea)
{
    if (encountercombat::BypassesThreatControl(bot, target)) return false;
    if (!strictEliteArea && bot && bot->GetMapId() == 534 && hyjal::SafeRainShot(bot, target)) return false;
    if (!ai || !bot || !bot->IsInWorld()) return false;
    // A stale corpse/despawned selection must not hold the non-combat engine.
    if (target && (!target->IsInWorld() || !target->IsAlive() || !target->IsInMap(bot))) return false;
    if (auto const decision = encountercombat::ThreatFor(bot, target); decision.Applies())
        return decision.control;
    // Off-tank threat is owned by encounter duties. An assigned pull owner
    // or another tank holding the target does not create an off-tank duty.
    if (ai->IsTank(bot)) return false;
    // An assigned pickup tank can coexist with a threat-free damage window.
    if (!strictEliteArea && encountercombat::BurnWithoutThreatCap(bot, target)) return false;
    // Pickup ownership protects the pull. Once engaged, the explicit
    // ignore-threat flag also applies to an assigned target (direct hits only).
    if (encountergroup::HasAssignedOwner(bot, target))
    {
        if (encountergroup::IsOwner(bot, target)) return false;
        return strictEliteArea || !target || !target->IsInCombat()
            || !targetpolicy::IgnoresThreat(PossibleAttackTargetsValue::IgnoreModeOf(target));
    }
    if ((!target || !target->IsIgnoringMisdirection()) && RedirectingThreatToTank(bot)) return false;
    Map const* map = bot->GetMap();
    if (!map || (!map->IsDungeon() && !map->IsContinent())) return false;
    // Reuse the core's grey-level threshold instead of a second level formula.
    if (target && (target->GetTypeId() != TYPEID_UNIT ||
        (!strictEliteArea && MaNGOS::XP::IsTrivialLevelDifference(bot->GetLevel(), target->GetLevelForTarget(bot)))
        || (map->IsContinent() && !static_cast<Creature const*>(target)->IsElite()))) return false;
    if (!strictEliteArea && targetpolicy::IgnoresThreat(PossibleAttackTargetsValue::IgnoreModeOf(target))) return false;
    // [2026-12-11 站长口径] 治疗不再豁免：同样走 100% 停手 / 90% 继续。
    return HasThreatTank(ai, bot);
}

bool AttackAction::RedirectingThreatToTank(Player* bot)
{
    if (!bot || bot->getClass() != CLASS_HUNTER || !bot->HasAura(34477) || !bot->GetGroup())
        return false;
    Player* tank = dynamic_cast<Player*>(bot->getHostileRefManager().GetThreatRedirectionTarget());
    return tank && tank->IsAlive() && tank->GetGroup() == bot->GetGroup()
        && tank->IsInMap(bot) && (PlayerbotAI::IsTank(tank)
            || (tank->getClass()==CLASS_WARLOCK && encountercombat::SpecialHealingAnchor(bot)==tank));
}

float AttackAction::DamageThreat(Player* bot, Unit* target, SpellEntry const* spell, float damage, bool critical)
{
    float const invalid = std::numeric_limits<float>::quiet_NaN();
    if (!bot || !target || !std::isfinite(damage) || damage < 0.0f) return invalid;
    if (!damage || (spell && spell->HasAttribute(SPELL_ATTR_EX_NO_THREAT))) return 0.0f;
    float threat = damage * sSpellMgr.GetSpellThreatMultiplier(spell);
    if (!std::isfinite(threat) || threat < 0.0f) return invalid;
    if (!threat) return 0.0f;
    SpellSchoolMask const school = spell ? GetSpellSchoolMask(spell) : SPELL_SCHOOL_MASK_NORMAL;
    if (spell)
    {
        // CalcThreat's ordinary spell path uses finalUse=true and can consume a
        // finite modifier. Apply that same modifier without consuming it first.
        bot->ApplySpellMod(spell->Id, SPELLMOD_THREAT, threat, false);
        if (critical)
            threat *= bot->GetTotalAuraMultiplierByMiscMask(SPELL_AURA_MOD_CRITICAL_THREAT, school);
    }
    if (!std::isfinite(threat)) return invalid;
    return ThreatCalcHelper::CalcThreat(bot, target, threat, false, school, nullptr, false);
}

namespace
{
    bool IsThreatDamageEffect(SpellEntry const* spell, uint32 e)
    {
        return spell->Effect[e] == SPELL_EFFECT_SCHOOL_DAMAGE
            || spell->Effect[e] == SPELL_EFFECT_ENVIRONMENTAL_DAMAGE
            || spell->Effect[e] == SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL
            || spell->Effect[e] == SPELL_EFFECT_WEAPON_DAMAGE
            || spell->Effect[e] == SPELL_EFFECT_NORMALIZED_WEAPON_DMG
            || spell->Effect[e] == SPELL_EFFECT_WEAPON_PERCENT_DAMAGE
            || spell->Effect[e] == SPELL_EFFECT_HEALTH_LEECH
            || spell->Effect[e] == SPELL_EFFECT_POWER_BURN
            || spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_DAMAGE
            || spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_DAMAGE_PERCENT
            || spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_LEECH
            || spell->EffectApplyAuraName[e] == SPELL_AURA_POWER_BURN_MANA
            || spell->EffectApplyAuraName[e] == SPELL_AURA_PROC_TRIGGER_DAMAGE;
    }
}

bool AttackAction::IsDamageArea(SpellEntry const* spell)
{
    if (!spell) return false;
    // The same spell can be reached once as a single target trigger and again
    // through an area effect. Keep both states so traversal order cannot hide it.
    std::vector<std::pair<SpellEntry const*, bool>> pending{{spell, false}};
    std::set<std::pair<uint32, bool>> visited;
    for (size_t i = 0; i < pending.size(); ++i)
    {
        SpellEntry const* current = pending[i].first;
        bool const inheritedArea = pending[i].second;
        if (!current || !visited.insert({current->Id, inheritedArea}).second) continue;
        if (current->Id == dpsfsm::policy::kSeedLearnedSpell)
            pending.push_back({sServerFacade.LookupSpellInfo(dpsfsm::policy::kSeedExplosionSpell), false});
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
        {
            bool const area = inheritedArea || current->Effect[e] == SPELL_EFFECT_PERSISTENT_AREA_AURA
                || IsAreaEffectTarget(SpellTarget(current->EffectImplicitTargetA[e]))
                || IsAreaEffectTarget(SpellTarget(current->EffectImplicitTargetB[e]))
                || current->EffectChainTarget[e] > 1;
            if (area && IsThreatDamageEffect(current, e)) return true;
            if (current->EffectTriggerSpell[e])
                pending.push_back({sServerFacade.LookupSpellInfo(current->EffectTriggerSpell[e]), area});
        }
    }
    return false;
}

namespace
{
    bool IsUtilityBlizzard(SpellEntry const* spell)
    {
        return spell && (spell->Id == 10 || spell->Id == 42208);
    }

    // Static rank data, not live DPS: average each dice range, finish every tick
    // and follow deterministic triggers. Unknown damage cannot earn a HP share.
    double CompleteAreaDamage(SpellEntry const* spell, std::set<uint32>& path)
    {
        double const invalid = std::numeric_limits<double>::quiet_NaN();
        if (!spell || !path.insert(spell->Id).second) return invalid;
        double damage = 0.0;
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
        {
            bool const periodic = spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_DAMAGE
                || spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_LEECH;
            bool const periodicTrigger = spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_TRIGGER_SPELL;
            double repeats = 1.0;
            if (periodic || periodicTrigger)
            {
                int32 const duration = GetSpellDuration(spell);
                if (duration <= 0 || !spell->EffectAmplitude[e]) return invalid;
                repeats = duration / spell->EffectAmplitude[e];
                if (repeats < 1.0) return invalid;
            }
            if (IsThreatDamageEffect(spell, e))
            {
                // Weapon, percentage, mana-burn and proc damage need state not
                // present in SpellEntry; leave those casts at the full HP budget.
                if (!periodic && spell->Effect[e] != SPELL_EFFECT_SCHOOL_DAMAGE
                    && spell->Effect[e] != SPELL_EFFECT_ENVIRONMENTAL_DAMAGE
                    && spell->Effect[e] != SPELL_EFFECT_HEALTH_LEECH) return invalid;
                if (spell->EffectPointsPerComboPoint[e] != 0.0f) return invalid;
                double const dice = spell->EffectDieSides[e] == 0 || spell->EffectDieSides[e] == 1
                    ? double(spell->EffectBaseDice[e])
                    : (double(spell->EffectBaseDice[e]) + spell->EffectDieSides[e]) / 2.0;
                double const average = double(spell->EffectBasePoints[e]) + dice;
                if (!std::isfinite(average) || average <= 0.0) return invalid;
                damage += average * repeats;
            }
            if (spell->EffectTriggerSpell[e])
            {
                if (!periodicTrigger && spell->Effect[e] != SPELL_EFFECT_TRIGGER_SPELL) return invalid;
                damage += CompleteAreaDamage(sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[e]), path) * repeats;
            }
        }
        // The core Seed script selects this explosion; it is absent from the
        // DBC trigger fields. Count one explosion, never a recursive seed chain.
        if (sSpellMgr.GetFirstSpellInChain(spell->Id) == dpsfsm::policy::kSeedLearnedSpell)
            damage += CompleteAreaDamage(sServerFacade.LookupSpellInfo(dpsfsm::policy::kSeedExplosionSpell), path);
        path.erase(spell->Id);
        return damage;
    }

    bool IsWeaponDamageEffect(uint32 effect)
    {
        return effect == SPELL_EFFECT_WEAPON_DAMAGE || effect == SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL
            || effect == SPELL_EFFECT_NORMALIZED_WEAPON_DMG || effect == SPELL_EFFECT_WEAPON_PERCENT_DAMAGE;
    }

    int32 MaxWeaponSpellDamage(Player* bot, Unit* target, SpellEntry const* spell, WeaponAttackType attackType)
    {
        // EffectWeaponDmg groups the weapon effects into one hit.
        int32 fixed = 0;
        float weaponPercent = 1.0f;
        bool const ambush = spell->IsFitToFamily(SPELLFAMILY_ROGUE, uint64(0x00000200));
        for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            if (!IsWeaponDamageEffect(spell->Effect[i])) continue;
            int32 const points = bot->CalculateSpellEffectValue(target, spell, SpellEffectIndex(i), nullptr, true, false);
            if (spell->Effect[i] == SPELL_EFFECT_WEAPON_PERCENT_DAMAGE)
            {
                weaponPercent *= float(points) / 100.0f;
                fixed = int32(fixed * (ambush ? 2.5f : weaponPercent));
            }
            else fixed += points;
        }
        float minimum, maximum;
        bot->CalculateMinMaxDamage(attackType, IsSpellHaveEffect(spell, SPELL_EFFECT_NORMALIZED_WEAPON_DMG),
            minimum, maximum);
        float const weapon = std::max(minimum, maximum);
        UnitMods const mod = attackType == RANGED_ATTACK ? UNIT_MOD_DAMAGE_RANGED
            : attackType == OFF_ATTACK ? UNIT_MOD_DAMAGE_OFFHAND : UNIT_MOD_DAMAGE_MAINHAND;
        int32 result = int32(fixed * bot->GetModifierValue(mod, TOTAL_PCT))
            + int32((weapon != 0.0f ? weapon : 5.0f) * weaponPercent);
        if (spell->IsFitToFamily(SPELLFAMILY_ROGUE, uint64(0x600000000)))
        {
            if (target->HasAuraState(AURA_STATE_DEADLY_POISON)) return int32(result * 1.5f);
            for (auto const& aura : target->GetSpellAuraHolderMap())
                if (aura.second->GetSpellProto()->Dispel == DISPEL_POISON)
                    return int32(result * 1.5f);
        }
        return result;
    }

    double CompleteSpellThreat(Player* bot, Unit* target, SpellEntry const* spell,
        std::set<uint32>& path, unsigned seedExplosions, bool firstTickOnly = false)
    {
        double const invalid = std::numeric_limits<double>::quiet_NaN();
        if (!spell || !path.insert(spell->Id).second) return invalid;
        SpellThreatEntry const* fixed = sSpellMgr.GetSpellThreatEntry(spell->Id);
        double threat = 0.0;
        if (fixed && (fixed->threat || fixed->ap_bonus != 0.0f))
        {
            if (!firstTickOnly) return invalid;
            float extra = fixed->threat + fixed->ap_bonus * bot->GetTotalAttackPowerValue(GetWeaponAttackType(spell));
            bot->ApplySpellMod(spell->Id, SPELLMOD_THREAT, extra, false);
            threat = ThreatCalcHelper::CalcThreat(bot, target, std::max(0.0f, extra), false,
                GetSpellSchoolMask(spell), nullptr, false);
        }
        // Eviscerate and Rupture resolve all damage in effect 0. Their second
        // effect carries no scripted damage. Keep unknown dummy spells fail-closed.
        bool const finisher = firstTickOnly && bot && target && spell->Effect[1] == SPELL_EFFECT_DUMMY
            && !spell->EffectTriggerSpell[1] && !spell->Effect[2] && spell->SpellFamilyName == SPELLFAMILY_ROGUE
            && bot->GetComboPoints() && bot->GetComboTargetGuid() == target->GetObjectGuid();
        bool const eviscerate = finisher && spell->Effect[0] == SPELL_EFFECT_SCHOOL_DAMAGE
            && spell->IsFitToFamily(SPELLFAMILY_ROGUE, uint64(0x00020000));
        bool const rupture = finisher && spell->Effect[0] == SPELL_EFFECT_APPLY_AURA
            && spell->EffectApplyAuraName[0] == SPELL_AURA_PERIODIC_DAMAGE
            && spell->IsFitToFamily(SPELLFAMILY_ROGUE, uint64(0x00100000));
        bool const steadyShot = spell->Id == 34120 && spell->Effect[0] == SPELL_EFFECT_SCHOOL_DAMAGE
            && spell->Effect[1] == SPELL_EFFECT_DUMMY && !spell->EffectTriggerSpell[1];
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
        {
            // Steady Shot's second effect is metadata. EffectSchoolDMG applies
            // the entire hit in effect 0, including the conditional daze bonus.
            if (e == EFFECT_INDEX_1 && (steadyShot || eviscerate || rupture)) continue;
            // Script effects may add damage outside SpellEntry.
            if (spell->Effect[e] == SPELL_EFFECT_DUMMY || spell->Effect[e] == SPELL_EFFECT_SCRIPT_EFFECT) return invalid;
            bool const periodic = spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_DAMAGE
                || spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_LEECH;
            bool const periodicTrigger = spell->EffectApplyAuraName[e] == SPELL_AURA_PERIODIC_TRIGGER_SPELL;
            double repeats = 1.0;
            if (periodic || periodicTrigger)
            {
                int32 const duration = GetSpellDuration(spell);
                if (duration <= 0 || !spell->EffectAmplitude[e]) return invalid;
                double const ticks = duration / spell->EffectAmplitude[e];
                if (ticks < 1.0) return invalid;
                repeats = firstTickOnly ? 1.0 : ticks;
            }
            if (spell->Effect[e] == SPELL_EFFECT_THREAT || spell->Effect[e] == SPELL_EFFECT_THREAT_ALL) return invalid;
            if (IsThreatDamageEffect(spell, e) && !target->IsImmuneToSpellEffect(spell, SpellEffectIndex(e), false))
            {
                bool const weapon = firstTickOnly && IsWeaponDamageEffect(spell->Effect[e]);
                if (weapon)
                {
                    bool laterWeaponEffect = false;
                    for (uint32 next = e + 1; next < MAX_EFFECT_INDEX; ++next)
                        laterWeaponEffect |= IsWeaponDamageEffect(spell->Effect[next]);
                    if (laterWeaponEffect) continue;
                }
                if (!periodic && spell->Effect[e] != SPELL_EFFECT_SCHOOL_DAMAGE
                    && spell->Effect[e] != SPELL_EFFECT_ENVIRONMENTAL_DAMAGE
                    && spell->Effect[e] != SPELL_EFFECT_HEALTH_LEECH && !weapon) return invalid;
                SpellEffectIndex const effect = SpellEffectIndex(e);
                SpellSchoolMask const school = GetSpellSchoolMask(spell);
                WeaponAttackType const attackType = GetWeaponAttackType(spell);
                bool const meleeOrRanged = spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE
                    || spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED;
                if (weapon && !meleeOrRanged) return invalid;
                int32 base = weapon ? MaxWeaponSpellDamage(bot, target, spell, attackType)
                    : bot->CalculateSpellEffectValue(target, spell, effect, nullptr, true, false);
                // CalculateSpellEffectValue includes the DBC combo scaling. Add
                // only the AP and set terms from EffectSchoolDMG and SpellAuras.
                if (e == EFFECT_INDEX_0 && eviscerate)
                {
                    uint32 const combo = bot->GetComboPoints();
                    base += int32(bot->GetTotalAttackPowerValue(BASE_ATTACK) * combo * 0.03f);
                    if (bot->GetDummyAura(37169)) base += combo * 40;
                }
                if (e == EFFECT_INDEX_0 && rupture)
                    base += int32(bot->GetTotalAttackPowerValue(BASE_ATTACK) * std::min<uint32>(bot->GetComboPoints(), 3) / 100);
                if (steadyShot && e == EFFECT_INDEX_0)
                {
                    uint32 const speed = bot->GetAttackTime(RANGED_ATTACK);
                    if (!speed) return invalid;
                    // Bound the roll and allow for daze landing during the cast.
                    int32 const weaponMax = int32(bot->GetBaseWeaponDamage(RANGED_ATTACK, MAXDAMAGE));
                    base += base + int32(float(weaponMax) / speed * 2800.0f);
                }
                // EffectSchoolDMG applies Incinerate's Immolate bonus before spell power.
                if (spell->Effect[e] == SPELL_EFFECT_SCHOOL_DAMAGE && spell->SpellIconID == 2128
                    && spell->IsFitToFamily(SPELLFAMILY_WARLOCK, uint64(0x00004000000000))
                    && target->HasAuraState(AURA_STATE_CONFLAGRATE))
                    base += int32(base * 0.25f);
                DamageEffectType const damageType = periodic ? DOT : SPELL_DIRECT_DAMAGE;
                uint32 damage = uint32(std::max(0, base));
                if (firstTickOnly && meleeOrRanged)
                {
                    damage = bot->MeleeDamageBonusDone(target, damage, attackType, school, spell,
                        effect, damageType, 1, true, false);
                    damage = target->MeleeDamageBonusTaken(bot, damage, attackType, school, spell, effect, damageType);
                }
                else
                {
                    damage = bot->SpellDamageBonusDone(target, school, spell, effect, damage, damageType, 1, false);
                    damage = target->SpellDamageBonusTaken(bot, school, spell, effect, damage, damageType, 1, false);
                }
                auto const mitigated = [&](float amount)
                {
                    uint32 const rounded = uint32(amount);
                    return firstTickOnly && !periodic && (school & SPELL_SCHOOL_MASK_NORMAL)
                        ? Unit::CalcArmorReducedDamage(bot, target, float(rounded)) : float(rounded);
                };
                float worst = AttackAction::DamageThreat(bot, target, spell, mitigated(float(damage)), false);
                if (!periodic && !spell->HasAttribute(SPELL_ATTR_EX2_CANT_CRIT)
                    && !spell->HasAttribute(SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS))
                {
                    float const baseMultiplier = meleeOrRanged ? 2.0f : 1.5f;
                    float multiplier = baseMultiplier * (1.0f + 0.01f * (
                        bot->GetTotalAuraModifierByMiscMask(SPELL_AURA_MOD_CRIT_DAMAGE_BONUS, school)
                        + bot->GetTotalAuraModifierByMiscMask(SPELL_AURA_MOD_CRIT_PERCENT_VERSUS, target->GetCreatureTypeMask())));
                    float bonus = multiplier - 1.0f;
                    bot->ApplySpellMod(spell->Id, SPELLMOD_CRIT_DAMAGE_BONUS, bonus, false);
                    multiplier = std::max(1.0f, (bonus + 1.0f)
                        * target->GetCritTakenMultiplier(school, SpellDmgClass(spell->DmgClass), 0.0f, false));
                    float const critical = AttackAction::DamageThreat(bot, target, spell,
                        mitigated(float(damage) * multiplier), true);
                    if (!std::isfinite(critical)) return invalid;
                    worst = std::max(worst, critical);
                }
                if (!std::isfinite(worst) || worst < 0.0f) return invalid;
                threat += double(worst) * repeats;
            }
            if (spell->EffectTriggerSpell[e])
            {
                // Spell::EffectTriggerSpell skips Shadowfiend's placeholder.
                // OnSummon starts the pet attack, with no second caster hit.
                if (spell->Id == 34433 && spell->Effect[e] == SPELL_EFFECT_TRIGGER_SPELL
                    && spell->EffectTriggerSpell[e] == 41967) continue;
                if (!periodicTrigger && spell->Effect[e] != SPELL_EFFECT_TRIGGER_SPELL) return invalid;
                threat += CompleteSpellThreat(bot, target, sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[e]),
                    path, seedExplosions, firstTickOnly) * repeats;
            }
        }
        // Seed's script adds an explosion that is absent from DBC triggers.
        if (sSpellMgr.GetFirstSpellInChain(spell->Id) == dpsfsm::policy::kSeedLearnedSpell)
            threat += CompleteSpellThreat(bot, target, sServerFacade.LookupSpellInfo(dpsfsm::policy::kSeedExplosionSpell),
                path, seedExplosions, firstTickOnly)
                * seedExplosions;
        path.erase(spell->Id);
        return threat;
    }

    // SpellEvent remains on the caster until impact. Do not reserve a cast
    // still in preparation or count a processed target twice on multi-shots.
    double InFlightThreat(Player* bot, Unit* target)
    {
        double pending = 0.0;
        for (auto const& queued : bot->m_events.GetEvents())
        {
            auto* event = dynamic_cast<SpellEvent*>(queued.second);
            Spell* cast = event ? event->GetSpell() : nullptr;
            if (!cast || cast->getState() != SPELL_STATE_TRAVELING || cast->GetCaster() != bot) continue;
            for (auto const& hit : cast->GetTargetList())
            {
                if (hit.targetGUID != target->GetObjectGuid() || hit.processed
                    || hit.missCondition != SPELL_MISS_NONE || !hit.effectHitMask) continue;
                std::set<uint32> path;
                double const extra = CompleteSpellThreat(bot, target, cast->m_spellInfo, path, 1, true);
                if (std::isfinite(extra) && extra > 0.0) pending += extra;
                else if (hit.damage)
                    pending += AttackAction::DamageThreat(bot, target, cast->m_spellInfo, float(hit.damage), hit.isCrit);
                break;
            }
        }
        return pending;
    }

    bool AreaSpellContains(SpellEntry const* root, uint32 id)
    {
        std::vector<SpellEntry const*> pending{root};
        std::set<uint32> visited;
        for (size_t i = 0; i < pending.size(); ++i)
        {
            SpellEntry const* spell = pending[i];
            if (!spell || !visited.insert(spell->Id).second) continue;
            if (spell->Id == id) return true;
            if (sSpellMgr.GetFirstSpellInChain(spell->Id) == dpsfsm::policy::kSeedLearnedSpell)
                pending.push_back(sServerFacade.LookupSpellInfo(dpsfsm::policy::kSeedExplosionSpell));
            for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
                if (spell->EffectTriggerSpell[e])
                    pending.push_back(sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[e]));
        }
        return false;
    }
}

float AttackAction::AreaDamageWeight(SpellEntry const* spell)
{
    if (!spell || IsUtilityBlizzard(spell) || !IsDamageArea(spell)) return 0.0f;
    std::set<uint32> path;
    double const damage = CompleteAreaDamage(spell, path);
    int32 const duration = GetSpellDuration(spell);
    if (IsChanneledSpell(spell) && duration <= 0) return 0.0f;
    uint32 const occupied = IsChanneledSpell(spell) ? uint32(duration) : GetSpellCastTime(spell, nullptr);
    uint32 const time = std::max(occupied, spell->StartRecoveryTime);
    if (!time || !std::isfinite(damage) || damage <= 0.0) return 0.0f;
    double const weight = damage * IN_MILLISECONDS / time;
    return weight <= std::numeric_limits<float>::max() ? float(weight) : 0.0f;
}

bool AttackAction::AreaCastCanHit(Player* caster, Unit* target, Spell* cast)
{
    if (!caster || !target || !cast || !cast->m_spellInfo || !caster->IsInWorld() || !caster->IsAlive()
        || caster->IsBeingTeleported()
        || (cast->getState() != SPELL_STATE_CASTING && cast->getState() != SPELL_STATE_CHANNELING)
        || !target->IsInWorld() || !target->IsAlive() || !target->IsInMap(caster)
        || !caster->CanAttack(target) || target->GetCombatManager().IsInEvadeMode()) return false;
    SpellEntry const* root = cast->m_spellInfo;
    if (IsUtilityBlizzard(root) || !IsDamageArea(root)) return false;
    Unit* const primary = ObjectAccessor::GetUnit(*caster, cast->m_targets.getUnitTargetGuid());
    bool const seed = sSpellMgr.GetFirstSpellInChain(root->Id) == dpsfsm::policy::kSeedLearnedSpell;
    SpellEntry const* footprint = seed ? sServerFacade.LookupSpellInfo(dpsfsm::policy::kSeedExplosionSpell) : root;
    if (!footprint) return false;
    float radius = 0.0f;
    bool chain = false, source = false, destination = false;
    std::vector<SpellEntry const*> pending{footprint};
    std::set<uint32> visited;
    bool affects = false;
    for (size_t i = 0; i < pending.size(); ++i)
    {
        SpellEntry const* spell = pending[i];
        if (!spell || !visited.insert(spell->Id).second) continue;
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
        {
            radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[e])));
            chain |= spell->EffectChainTarget[e] > 1;
            for (uint32 implicit : {spell->EffectImplicitTargetA[e], spell->EffectImplicitTargetB[e]})
            {
                source |= implicit == TARGET_ENUM_UNITS_ENEMY_AOE_AT_SRC_LOC;
                destination |= implicit == TARGET_ENUM_UNITS_ENEMY_AOE_AT_DEST_LOC
                    || implicit == TARGET_ENUM_UNITS_ENEMY_AOE_AT_DYNOBJ_LOC
                    || implicit == TARGET_LOCATION_CHANNEL_TARGET_DEST;
            }
            if (IsThreatDamageEffect(spell, e) && spelladmission::CanAffect(caster, spell, target)
                && !target->IsImmuneToSpellEffect(spell, SpellEffectIndex(e), false)) affects = true;
            if (spell->EffectTriggerSpell[e]) pending.push_back(sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[e]));
        }
    }
    if (!affects) return false;
    float x = caster->GetPositionX(), y = caster->GetPositionY(), z = caster->GetPositionZ();
    if (seed || chain)
    {
        if (!primary || !primary->IsInMap(caster)) return false;
        float range = GetSpellMaxRange(sSpellRangeStore.LookupEntry(root->rangeIndex));
        caster->ApplySpellMod(root->Id, SPELLMOD_RANGE, range, false);
        if (range <= 0.0f || !caster->IsWithinDistInMap(primary, range)
            || !caster->IsWithinLOSInMap(primary, true)) return false;
        x = primary->GetPositionX(); y = primary->GetPositionY(); z = primary->GetPositionZ();
        if (chain) radius = SpellTargetMgr::GetJumpRadius(root->Id);
    }
    else if (destination && (cast->m_targets.m_targetMask & TARGET_FLAG_DEST_LOCATION))
        cast->m_targets.getDestination(x, y, z);
    else if (destination || !source) return false; // Unknown anchor cannot reduce another bot's budget.
    caster->ApplySpellMod(root->Id, SPELLMOD_RADIUS, radius, false);
    return radius > 0.0f && std::isfinite(radius)
        && std::sqrt(target->GetDistance(x, y, z, DIST_CALC_NONE)) <= radius + target->GetCombatReach()
        && (chain ? primary->IsWithinLOSInMap(target, true)
            : target->IsWithinLOS(x, y, z + caster->GetCollisionHeight(), true));
}

float AttackAction::AreaDamageShare(Player* bot, Unit* target, SpellEntry const* candidate)
{
    if (IsUtilityBlizzard(candidate)) return 0.0f;
    if (!bot || !target || !candidate) return 1.0f;
    // A triggered hit belongs to its own current root cast, rather than becoming
    // another skill group beside the channel that generated it.
    for (auto slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
        if (Spell* cast = bot->GetCurrentSpell(slot))
            if (cast->m_spellInfo && AreaSpellContains(cast->m_spellInfo, candidate->Id))
            { candidate = cast->m_spellInfo; break; }
    if (IsUtilityBlizzard(candidate)) return 0.0f;
    float const ownWeight = AreaDamageWeight(candidate);
    if (!(ownWeight > 0.0f)) return 1.0f;
    struct SkillGroup { double weights = 0.0; unsigned count = 0; };
    std::map<uint32, SkillGroup> groups;
    uint32 const ownRoot = sSpellMgr.GetFirstSpellInChain(candidate->Id);
    auto const add = [&](SpellEntry const* spell, float weight)
    {
        SkillGroup& group = groups[sSpellMgr.GetFirstSpellInChain(spell->Id)];
        group.weights += weight; ++group.count;
    };
    add(candidate, ownWeight); // The proposal counts exactly once, including before casting starts.
    SpellEntry const* const seedExplosion = sServerFacade.LookupSpellInfo(dpsfsm::policy::kSeedExplosionSpell);
    auto const seedCanHit = [&](Player* member)
    {
        if (!seedExplosion || !spelladmission::CanAffect(member, seedExplosion, target)) return false;
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
            if (IsThreatDamageEffect(seedExplosion, e)
                && !target->IsImmuneToSpellEffect(seedExplosion, SpellEffectIndex(e), false)) return true;
        return false;
    };
    if (Group* party = bot->GetGroup())
        for (GroupReference* ref = party->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || !member->IsInWorld() || !member->IsAlive()
                || member->IsBeingTeleported() || !member->IsInMap(target)
                || PlayerbotAI::IsTank(member) || PlayerbotAI::IsHeal(member)) continue;
            PlayerbotAI* ai = member->GetPlayerbotAI();
            if (!ai || !ai->HasStrategy("aoe", BotState::BOT_STATE_COMBAT)) continue;
            SpellEntry const* active = nullptr;
            float weight = 0.0f;
            for (auto slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
                if (Spell* cast = member->GetCurrentSpell(slot))
                    if (AreaCastCanHit(member, target, cast) && (weight = AreaDamageWeight(cast->m_spellInfo)) > 0.0f)
                    { active = cast->m_spellInfo; break; }
            // A completed Seed cast remains a real contributor while its aura
            // lives on this monster, without introducing reservations or intent.
            if (!active)
                for (auto const& item : target->GetSpellAuraHolderMap())
                {
                    SpellAuraHolder* aura = item.second;
                    SpellEntry const* spell = aura->GetSpellProto();
                    if (aura->GetCasterGuid() == member->GetObjectGuid()
                        && sSpellMgr.GetFirstSpellInChain(spell->Id) == dpsfsm::policy::kSeedLearnedSpell
                        && member->CanAttack(target) && spelladmission::CanAffect(member, spell, target) && seedCanHit(member)
                        && (weight = AreaDamageWeight(spell)) > 0.0f)
                    { active = spell; break; }
                }
            if (active) add(active, weight);
        }
    double total = 0.0;
    for (auto const& item : groups) total += item.second.weights / item.second.count;
    SkillGroup const& own = groups.at(ownRoot);
    double const share = (own.weights / own.count) / total / own.count;
    return float(share);
}

float AttackAction::AreaDamageThreat(Player* bot, Unit* target, SpellEntry const* spell, unsigned seedExplosions)
{
    if (!bot || !target || !spell || !seedExplosions) return std::numeric_limits<float>::quiet_NaN();
    // As in the existing HP proof, a finite reduction may expire between ticks.
    for (auto type : {SPELL_AURA_ADD_FLAT_MODIFIER, SPELL_AURA_ADD_PCT_MODIFIER})
        for (Aura* aura : bot->GetAurasByType(type))
        {
            SpellModifier* mod = aura->GetSpellModifier();
            if (mod && mod->op == SPELLMOD_THREAT && mod->isFinite) return std::numeric_limits<float>::quiet_NaN();
        }
    std::set<uint32> path;
    double const threat = CompleteSpellThreat(bot, target, spell, path, seedExplosions)
        * (spell->Id == dpsfsm::policy::kSeedExplosionSpell ? seedExplosions : 1u);
    return float(threat);
}

bool AttackAction::CanFinishWithinTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell)
{
    if (!ai || !bot || !target || !bot->IsInWorld() || !bot->IsAlive()
        || !target->IsInWorld() || !target->IsAlive() || !target->IsInMap(bot)
        || target->GetTypeId() != TYPEID_UNIT || !bot->CanAttack(target)
        || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)) return false;
    if (auto const pack = encountercombat::waves::PackThreat(bot, target); pack.Applies())
        return !pack.Holds();
    bool const damageArea=IsDamageArea(damageSpell);
    // Elite AOE safety never derives from another DPS's expected share of HP.
    if (IsEliteThreatTarget(target) && damageArea) return false;
    // A ranked/mechanic ceiling must exist even when the target is almost dead.
    if (creaturecombat::GetThreatRule(target->GetMapId(), target->GetEntry()).Enabled()
        || UsesRankedTankCeiling(target, bot)) return false;

    float const tank = ThreatValue::GetTankThreat(ai, target);
    float const mine = target->getThreatManager().getThreat(bot);
    double const room = ThreatCeiling(bot, tank) - mine - InFlightThreat(bot, target);
    uint32 const health = target->GetHealth();
    if (!health || !std::isfinite(tank) || !std::isfinite(mine)
        || tank <= 0.0f || mine < 0.0f || !(room > 0.0)) return false;

    // AOE uses an expected share of remaining HP; ordinary damage retains the
    // full HP bound. HP already includes critical damage, so do not multiply it
    // by critical damage again. This allocation is not a strict no-OT proof.
    double const assigned = double(health) * (damageArea
        ? AreaDamageShare(bot, target, damageSpell) : 1.0f);
    float damageBound = float(assigned);
    if (double(damageBound) < assigned)
        damageBound = std::nextafter(damageBound, std::numeric_limits<float>::infinity());
    float largest = damageSpell ? 0.0f : DamageThreat(bot, target, nullptr, damageBound);
    auto const fits = [&](float threat)
    {
        double const required=damageArea
            ?dpsfsm::policy::AreaThreatWithMargin(threat):double(threat);
        return std::isfinite(threat) && threat >= 0.0f && required <= room;
    };
    if (!fits(largest)) return false; // cheap rejection before reading the spellbook

    // A charge-limited reduction can disappear partway through the remaining
    // damage. This whole-HP proof must not treat it as a permanent coefficient.
    for (auto type : {SPELL_AURA_ADD_FLAT_MODIFIER, SPELL_AURA_ADD_PCT_MODIFIER})
        for (Aura* aura : bot->GetAurasByType(type))
        {
            SpellModifier* mod = aura->GetSpellModifier();
            if (mod && mod->op == SPELLMOD_THREAT && mod->isFinite) return false;
        }

    std::vector<uint32> pending;
    if (damageSpell)
        pending.push_back(damageSpell->Id);
    else
        for (auto const& learned : bot->GetSpellMap())
            if (learned.second.state != PLAYERSPELL_REMOVED && !learned.second.disabled)
                pending.push_back(learned.first);
    std::set<uint32> visited;
    for (size_t i = 0; i < pending.size(); ++i)
    {
        uint32 const id = pending[i];
        if (!visited.insert(id).second) continue;
        SpellEntry const* spell = damageSpell && id == damageSpell->Id
            ? damageSpell : sServerFacade.LookupSpellInfo(id);
        if (!spell) return false;
        // Seed's explosion is selected by its core script, not EffectTriggerSpell.
        if (id == dpsfsm::policy::kSeedLearnedSpell)
            pending.push_back(dpsfsm::policy::kSeedExplosionSpell);
        bool damage = false;
        bool extraThreatEffect = false;
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
        {
            if (spell->EffectTriggerSpell[e]) pending.push_back(spell->EffectTriggerSpell[e]);
            extraThreatEffect |= spell->Effect[e] == SPELL_EFFECT_THREAT
                || spell->Effect[e] == SPELL_EFFECT_THREAT_ALL;
            damage |= IsThreatDamageEffect(spell, e);
        }
        // A trigger-only parent can still add fixed threat before its child hits.
        SpellThreatEntry const* extra = sSpellMgr.GetSpellThreatEntry(id);
        if ((damage || damageSpell)
            && (extraThreatEffect || (extra && (extra->threat || extra->ap_bonus != 0.0f)))) return false;
        if (!damage) continue;
        if (spell->HasAttribute(SPELL_ATTR_EX_NO_THREAT)) continue;

        float offset = 0.0f;
        // A positive flat component can repeat per hit and is not bounded by
        // this damage-only model. A negative one is largest when applied once.
        bot->ApplySpellMod(id, SPELLMOD_THREAT, offset, false);
        if (!std::isfinite(offset) || offset > 0.0f) return false;
        float const normalThreat = DamageThreat(bot, target, spell, damageBound, false);
        float const criticalThreat = DamageThreat(bot, target, spell, damageBound, true);
        if (!fits(normalThreat) || !fits(criticalThreat)) return false;
        largest = std::max(largest, std::max(normalThreat, criticalThreat));
    }
    return fits(largest);
}

namespace
{
    bool CastThreatReachesCeiling(Player* bot, double current, double extra, double tank)
    {
        return tank <= 0.0 || current + extra >= AttackAction::ThreatCeiling(bot, tank);
    }

    uint32 OpeningThreatLead(Unit* target)
    {
        if (target->GetTypeId() != TYPEID_UNIT)
            return sPlayerbotAIConfig.waitForAttackThreatLead;
        auto const* creature = static_cast<Creature const*>(target);
        if (ai::combatcontrol::IsImmuneToTaunt(target))
            return sPlayerbotAIConfig.waitForAttackThreatLeadImmune;
        if (ai::combatrank::IsWorldBoss(creature))
            return sPlayerbotAIConfig.waitForAttackThreatLeadBoss;
        return std::min(sPlayerbotAIConfig.waitForAttackThreatLead, creature->IsElite() ? 500u : 200u);
    }

    // 面积伤害的足迹半径：与 `AttackAction::AreaCastCanHit()` 同一套口径，
    // 取触发链上最大 EffectRadiusIndex（不含目标/落点判定，这里只用来圈范围）。
    float AreaFootprintRadius(SpellEntry const* root)
    {
        float radius = 0.0f;
        std::vector<SpellEntry const*> pending{root};
        std::set<uint32> visited;
        for (size_t i = 0; i < pending.size(); ++i)
        {
            SpellEntry const* spell = pending[i];
            if (!spell || !visited.insert(spell->Id).second) continue;
            for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
            {
                radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(spell->EffectRadiusIndex[e])));
                if (spell->EffectTriggerSpell[e])
                    pending.push_back(sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[e]));
            }
        }
        return radius;
    }

    bool VictimThreatWouldOverdraw(PlayerbotAI* ai, Player* bot, Unit* unit,
        SpellEntry const* spell, unsigned seedExplosions)
    {
        if (auto const pack = encountercombat::waves::PackThreat(bot, unit); pack.Applies())
            return pack.Holds();
        float const selfThreat = unit->getThreatManager().getThreat(bot);
        float const tankThreat = ThreatValue::GetTankThreat(ai, unit, 0);
        if (!(selfThreat > 0.0f) && !(tankThreat > 0.0f)) return false; // 没人接的怪不算 OT
        std::set<uint32> path;
        double const extra = CompleteSpellThreat(bot, unit, spell, path, seedExplosions, true)
            * (spell->Id == dpsfsm::policy::kSeedExplosionSpell ? seedExplosions : 1u);
        // 投影无法界定 ⇒ 保守按停手处理（沿用旧口径）。
        if (!std::isfinite(extra) || extra < 0.0f || !std::isfinite(selfThreat)) return true;
        double const projected=selfThreat + InFlightThreat(bot, unit);
        if (CastThreatReachesCeiling(bot, projected, extra, tankThreat))
        {
            if (PlayerbotAI::PullAdmissionTraceEnabled() && (spell->Id==dpsfsm::policy::kSeedLearnedSpell || spell->Id==dpsfsm::policy::kSeedExplosionSpell))
                sLog.outError("[SEED-HOLD] bot=%u spell=%u explosions=%u blocked=%u entry=%u own=%.1f extra=%.1f tank=%.1f",
                    bot->GetGUIDLow(),spell->Id,seedExplosions,unit->GetGUIDLow(),unit->GetEntry(),
                    projected,extra,double(tankThreat));
            return true;
        }
        return false;
    }

    // Check the caster's projected threat against the current tank of each enemy in the footprint.
    bool AreaThreatWouldOverdraw(PlayerbotAI* ai, Player* bot, Unit* primary,
        SpellEntry const* spell, unsigned seedExplosions)
    {
        if (!ai || !bot || !primary || !spell) return true;
        // [2026-12-11 站长口径] 坦克自己就是那条仇恨线：坦克的自身中心 AoE（奉献）用于拉怪/建仇恨，
        //   不能拿"自己的仇恨 vs 自己的仇恨"去判 OT —— 那样 selfThreat + extra >= tankThreat 恒成立，
        //   每一发都会被拒（云端实测 34 次 result=36，被 FsmCast 记成 SPELL_FAILED_IMMUNE）。
        //   坦克一律不做 primary 投影。
        if (ai->IsTank(bot)) return false;
        // WarlockSeedThreatSafe already enumerates the 27285 footprint.
        // 27243 is the direct aura (no radius), and collateral victims are
        // not new explosion centers. Project each victim independently.
        // Arcane Explosion already enumerates victims around the caster in
        // FsmAreaCanAffect. Do not center another blast on every victim.
        if (spell->Id==dpsfsm::policy::kSeedLearnedSpell || spell->Id==dpsfsm::policy::kSeedExplosionSpell
            || sSpellMgr.GetFirstSpellInChain(spell->Id)==1449
            // The caller already enumerates the real ground/chain footprint.
            // A hit on the edge of a wave is not another cast center.
            || encountercombat::waves::Collected(bot, primary))
            return VictimThreatWouldOverdraw(ai,bot,primary,spell,seedExplosions);
        float radius = AreaFootprintRadius(spell);
        if (!(radius > 0.0f) || !std::isfinite(radius)) return true;
        bot->ApplySpellMod(spell->Id, SPELLMOD_RADIUS, radius, false);
        float const search = radius + 5.0f;
        std::list<Unit*> found;
        MaNGOS::AnyUnitInObjectRangeCheck check(primary, search);
        MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(found, check);
        Cell::VisitAllObjects(primary, searcher, search);
        found.push_back(primary); // 地面 AOE 的中心没有实体目标时，至少检查主目标
        float const cx = primary->GetPositionX(), cy = primary->GetPositionY(), cz = primary->GetPositionZ();
        for (Unit* unit : found)
        {
            if (!unit || !unit->IsAlive() || !unit->IsInWorld() || !unit->IsInMap(bot)
                || !bot->CanAttack(unit) || unit->GetCombatManager().IsInEvadeMode()) continue;
            float const distance = std::sqrt(unit->GetDistance(cx, cy, cz, DIST_CALC_NONE));
            if (distance > radius + unit->GetCombatReach()) continue;
            bool affects = false;
            for (uint32 e = 0; e < MAX_EFFECT_INDEX && !affects; ++e)
                if (IsThreatDamageEffect(spell, e) && !unit->IsImmuneToSpellEffect(spell, SpellEffectIndex(e), false))
                    affects = spelladmission::CanAffect(bot, spell, unit);
            if (!affects) continue;
            if (!unit->IsWithinLOS(cx, cy, cz + bot->GetCollisionHeight(), true)) continue;
            if (VictimThreatWouldOverdraw(ai,bot,unit,spell,seedExplosions)) return true;
        }
        return false;
    }
}

bool AttackAction::CollectorHasLead(Player* collector, Unit* target)
{
    if (!collector || !collector->IsAlive() || target->GetVictim() != collector
        || !target->IsInCombat() || target->GetCombatManager().IsInEvadeMode()
        || target->HasAuraType(SPELL_AURA_MOD_TAUNT)) return false;
    float const threat = target->getThreatManager().getThreat(collector);
    return threat > 0.f && threat >= OpeningThreatLead(target);
}

bool AttackAction::HasTankThreatRoom(Player* bot, Unit* target, unsigned extra)
{
    if (!bot || !target || !bot->GetPlayerbotAI()) return false;
    double const tank = ThreatValue::GetTankThreat(bot->GetPlayerbotAI(), target);
    if (!std::isfinite(tank) || tank <= 0.0 || tank < OpeningThreatLead(target)) return false;
    if (!extra) return true;
    double const mine = target->getThreatManager().getThreat(bot);
    double const pending = InFlightThreat(bot, target);
    return std::isfinite(mine) && mine >= 0.0 && std::isfinite(pending) && pending >= 0.0
        && !CastThreatReachesCeiling(bot, mine + pending, extra, tank);
}

double AttackAction::ThreatMultiplier(Player* /*bot*/)
{
    return dpsfsm::policy::TankThreatMultiplier();
}

double AttackAction::ThreatCeiling(Player* bot, double tankThreat)
{
    return tankThreat * ThreatMultiplier(bot);
}

bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target)
{
    return WaitingForTankThreat(ai, bot, target, nullptr);
}

bool AttackAction::WaitingForCastThreat(Player* bot, Unit* target, SpellEntry const* spell)
{
    if (!bot || !target || !spell || !bot->CanAttack(target)) return false;
    if (misdirection::RedirectedShot(bot,target,spell)) return false;
    // A moving victim supplies the threat ceiling for alternating slow casters.
    // Keep rank-one Blizzard available even when direct damage must pause.
    if (!IsUtilityBlizzard(spell) && encountercombat::UseVictimThreatCeiling(bot,target))
        for (uint32 e=0;e<MAX_EFFECT_INDEX;++e)
            if (IsThreatDamageEffect(spell,e))
            {
                Unit* holder=target->GetVictim();
                if (!holder || holder==bot || !holder->IsAlive()) return true;
                std::set<uint32> path;
                double const extra=CompleteSpellThreat(bot,target,spell,path,1,true);
                double const own=target->getThreatManager().getThreat(bot)+InFlightThreat(bot,target);
                return !std::isfinite(extra) || extra<0.0 || !std::isfinite(own)
                    || CastThreatReachesCeiling(bot,own,extra,target->getThreatManager().getThreat(holder));
            }
    if (encountercombat::waves::ReleasedHatcher(bot, target)) return false;
    if (!IsUtilityBlizzard(spell))
        if (auto const pack = encountercombat::waves::PackThreat(bot, target); pack.Applies())
            return pack.Holds();
    PlayerbotAI* ai = bot->GetPlayerbotAI();
    if (!ai) return false;
    bool const immune = target->GetTypeId() == TYPEID_UNIT && ai::combatcontrol::IsImmuneToTaunt(target);
    if (immune)
    {
        // Totems reject taunt by subtype. An explicitly threat-free totem
        // has no pickup tank to supply the usual immune-boss ceiling.
        if (static_cast<Creature*>(target)->IsTotem()
            && targetpolicy::IgnoresThreat(PossibleAttackTargetsValue::IgnoreModeOf(target))) return false;
        // A designated caster tank supplies the ceiling for this enemy.
        // Comparing its next spell against its own threat blocks pickup.
        if (ai->IsTank(bot) || encountergroup::Owner(bot,target)==bot || !HasThreatTank(ai, bot)) return false;
    }
    else if (IsDamageArea(spell) || !ShouldControlThreat(ai, bot, target)
        || ai->IsInterruptableSpellCasting(target, spell->Id, EFFECT_MASK_ALL)) return false;
    if (!immune && PossibleAttackTargetsValue::IsOrderedFocus(target, bot)
        && !target->IsInCombat() && !target->getThreatManager().getCurrentVictim()) return false;
    if (auto const decision = encountercombat::ThreatFor(bot, target); decision.OverridesSpell(immune))
        return decision.Holds();
    // The immune-target forecast bypasses ShouldControlThreat. Respect
    // the same direct-hit flag after encounter holds, never for an AoE.
    if (immune && target->IsInCombat()
        && targetpolicy::IgnoresThreat(PossibleAttackTargetsValue::IgnoreModeOf(target))
        && !IsDamageArea(spell)) return false;

    std::set<uint32> path;
    double const extra = CompleteSpellThreat(bot, target, spell, path, 1, true);
    if (!std::isfinite(extra))
    {
        if (!immune) return false;
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
            if (IsThreatDamageEffect(spell, e) || spell->EffectTriggerSpell[e])
                return true;
        return false;
    }
    if (extra <= 0.0) return false;
    float const tank = ThreatValue::GetTankThreat(ai, target);
    float const self = target->getThreatManager().getThreat(bot);
    return tank < OpeningThreatLead(target) || CastThreatReachesCeiling(bot, self + InFlightThreat(bot, target), extra, tank);
}

bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell, unsigned seedExplosions)
{
    bool const eliteArea = IsEliteThreatTarget(target) && IsDamageArea(damageSpell);
    // [2026-12-10 站长口径] 1 级暴风雪是**减速工具**：精英也放行（不需要仇恨）。
    //   只有它自己的低伤害承担风险，不因为目标是精英就挡住减速覆盖。
    if (IsUtilityBlizzard(damageSpell)) return false;
    if (misdirection::RedirectedShot(bot,target,damageSpell)) return false;
    if (damageSpell && damageSpell->Id==122 && target && encountercombat::RescueNova(bot,target)) return false;
    if (target && frostrescue::GroupRoot(bot, damageSpell) && frostrescue::SafeHit(bot, damageSpell, target)
        && frostrescue::NeedsRoot(bot, damageSpell, target)) return false;
    if (auto const pack = encountercombat::waves::PackThreat(bot, target); pack.Applies())
        return pack.Holds();
    if (!target || !ShouldControlThreat(ai, bot, target, eliteArea))
        return false;

    if (auto const decision = encountercombat::ThreatFor(bot, target); decision.Applies())
        return decision.Holds();

    // Explicit focus on an unengaged mob keeps its normal pull behavior.
    if (!eliteArea && PossibleAttackTargetsValue::IsOrderedFocus(target, bot)
        && !target->IsInCombat() && !target->getThreatManager().getCurrentVictim()) return false;

    float const selfThreat = target->getThreatManager().getThreat(bot);
    float const tankThreat = ThreatValue::GetTankThreat(ai, target);
    // Final burn starts on the first positive tank threat with the body
    // targeting that tank. Keep the normal personal ceiling and AoE budget.
    bool const burning = encountercombat::WaiveOpeningLead(bot, target);
    uint32 const openingLead = burning ? 0u : OpeningThreatLead(target);
    double const ceiling = ThreatCeiling(bot, tankThreat);
    bool const hold = tankThreat <= 0.0f || tankThreat < openingLead || selfThreat >= ceiling
        || (!eliteArea && damageSpell && ((encountercombat::waves::IsHatchling(target) && encountercombat::waves::Active(bot))
                || encountercombat::waves::Collected(bot, target))
            && IsDamageArea(damageSpell) && VictimThreatWouldOverdraw(ai, bot, target, damageSpell, seedExplosions))
        || (eliteArea && AreaThreatWouldOverdraw(ai, bot, target, damageSpell, seedExplosions));

    auto& state = ai::combatmovement::StateOf(bot);
    if (hold) ++state.threatHolds;
    uint32 const now = WorldTimer::getMSTime();
    bool const audit = std::getenv("BOT_KARA_AUDIT") != nullptr;
    if ((hold || audit) && (!state.threatLogAt
        || WorldTimer::getMSTimeDiff(state.threatLogAt, now ? now : 1) >= (audit ? 1000u : 30000u)))
    {
        state.threatLogAt = now ? now : 1;
        sLog.outError("[THREAT-GATE] bot=%u entry=%u tank=%.3f self=%.3f ceiling=%.3f opening_lead=%u hold=%u elite_area=%u spell=%u",
            bot->GetGUIDLow(), target->GetEntry(), tankThreat, selfThreat, ceiling, openingLead, uint32(hold),
            uint32(eliteArea), damageSpell ? damageSpell->Id : 0u);
    }
    return hold;
}

bool AttackAction::PetAttack(Player* requester, Unit* target)
{
    if (encountercombat::RecallPet(bot,target)) return false;
    if (!PossibleAttackTargetsValue::AllowsTarget(target, bot)) return false;
    // If we're done waiting to attack and there's mobs to cc, we can't use defensive/aggressive
    // because non passive pets will ignore our cc
    // Therefore, we'll keep passive so we can only attack the current target specifically
    // In other words, pet only attacks what owner can attack
    Pet* pet = bot->GetPet();
    Unit* ccTarget = ai->GetUnit(AI_VALUE(ObjectGuid, "rti cc target"));
    if (pet && (!ccTarget || (ccTarget && target->GetObjectGuid() != ccTarget->GetObjectGuid())))
    {
        constexpr uint32 PET_IMP = 416;
        constexpr uint32 PHASE_SHIFT = 4511;
        if (!(bot->getClass() == CLASS_WARLOCK &&
            pet->AI() && pet->AI()->HasReactState(REACT_PASSIVE) &&
            pet->GetEntry() == PET_IMP && pet->HasAura(PHASE_SHIFT)))
        {
            // Send pet action packet
            const ObjectGuid& petGuid = pet->GetObjectGuid();
            const ObjectGuid& targetGuid = target->GetObjectGuid();
            const uint8 flag = ACT_COMMAND;
            const uint32 spellId = COMMAND_ATTACK;
            const uint32 command = (flag << 24) | spellId;

            WorldPacket data(CMSG_PET_ACTION);
            data << petGuid;
            data << command;
            data << targetGuid;
            bot->GetSession()->HandlePetAction(data);
        }

        return true;
    }

    return false;
    
}

bool AttackAction::IsTargetValid(Player* requester, Unit* target)
{
    if (!target)
    {
        if (verbose) 
        {
            ai->TellPlayerNoFacing(requester,BOT_TEXT("I have no target"));
        }

        return false;
    }
    else if (sServerFacade.IsFriendlyTo(bot, target))
    {
        if (verbose)
        {
            std::ostringstream msg;
            msg << target->GetName();
            msg << " is friendly to me";
            ai->TellPlayerNoFacing(requester, msg.str());
        }

        return false;
    }
    else if (sServerFacade.UnitIsDead(target))
    {
        if (verbose)
        {
            std::ostringstream msg;
            msg << target->GetName();
            msg << " is dead";
            ai->TellPlayerNoFacing(requester, msg.str());
        }

        return false;
    }
    else if (sServerFacade.GetDistance2d(bot, target) > sPlayerbotAIConfig.sightDistance)
    {
        if (verbose)
        {
            std::ostringstream msg;
            msg << target->GetName();
            msg << " is too far away";
            ai->TellPlayerNoFacing(requester, msg.str());
        }

        return false;
    }

    return true;
}

bool AttackDuelOpponentAction::isUseful()
{
    return DuelTargetValue::FindEngageableOpponent(bot, sPlayerbotAIConfig.sightDistance) != nullptr;
}

bool AttackDuelOpponentAction::Execute(Event&)
{
    // This is the core's live duel opponent, not a PvE pull target.
    auto* opponent = DuelTargetValue::FindEngageableOpponent(bot, sPlayerbotAIConfig.sightDistance);
    if (!opponent || !isPossible() || bot->IsNonMeleeSpellCasted(false))
        return false;

    if (bot->IsMounted())
    {
        ai->Unmount();
        if (bot->IsMounted())
            return false;
    }
    if (!bot->CanAttackNow(opponent))
        return false;

    bool const melee = !ai->IsRanged(bot);
    if (!bot->Attack(opponent, melee))
        return false;

    bot->SetSelectionGuid(opponent->GetObjectGuid());
    SET_AI_VALUE(ObjectGuid, "current target", opponent->GetObjectGuid());
    bot->SetInCombatWith(opponent);
    ai->OnCombatStarted();
    if (ai->CanMove())
        ai->DoSpecificAction(melee ? "reach melee" : "reach spell", Event(), true);
    return true;
}
