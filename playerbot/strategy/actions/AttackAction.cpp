#include "playerbot/GruulStrategy.h"

#include "playerbot/playerbot.h"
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
#include "playerbot/encounters/curator/curator.h"
#include "playerbot/BossBurstControl.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "Combat/ThreatManager.h"
#include "Spells/SpellMgr.h"
#include "Spells/SpellAuras.h"
#include "Spells/Spell.h"
#include "Spells/SpellTargets.h"
#include "Server/DBCStores.h"
#include "Globals/ObjectAccessor.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "playerbot/SpellTargetAdmission.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/nightbane/nightbane.h"
#include "playerbot/encounters/akilzon/akilzon.h"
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
    if (akilzon::GauntletRideOf(bot) == akilzon::GauntletRide::Riding)
        return false;

    if (Unit* focus = ai::curator::FocusTarget(bot)) target = focus;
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
            && kargath::AllowsTarget(bot, faceVictim)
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
    if (!target || target->GetTypeId() != TYPEID_UNIT) return false;
    if (target->GetMapId()==565 && target->GetEntry()==19044)
        return bot && target->CanReachWithMeleeAttack(bot);
    if (!curator::IsBoss(target))
        return creaturecombat::GetThreatRule(target->GetMapId(), target->GetEntry()).tankRank > 1;

    // Hateful Bolt targets the runner-up on Curator's threat list.
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!group) return false;
    unsigned tankCount = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (member && member->IsInWorld() && member->IsAlive() && !member->IsBeingTeleported()
            && member->IsInMap(target) && PlayerbotAI::IsTank(member) && ++tankCount == 2)
            return true;
    }
    return false;
}

bool AttackAction::IsEliteThreatTarget(Unit const* target)
{
    return target && target->GetTypeId() == TYPEID_UNIT && static_cast<Creature const*>(target)->IsElite();
}

bool AttackAction::ShouldControlThreat(PlayerbotAI* ai, Player* bot, Unit* target, bool strictEliteArea)
{
    if (akilzon::GauntletBurstTarget(bot, target) || nightbane::IgnoresThreat(bot, target)
        || encountertactics::IgnoresThreat(target)
        || (target && target->GetMapId() == 532 && target->GetEntry() == 17248)) return false;
    if (!ai || !bot || !bot->IsInWorld()) return false;
    // A stale corpse/despawned selection must not hold the non-combat engine.
    if (target && (!target->IsInWorld() || !target->IsAlive() || !target->IsInMap(bot))) return false;
    bool gruulHold=false,gruulControl=false;
    if(gruul::ThreatHold(bot,target,gruulHold,&gruulControl))return gruulControl;
    // Off-tank threat is owned by encounter duties. An assigned pull owner
    // or another tank holding the target does not create an off-tank duty.
    if (ai->IsTank(bot)) return false;
    if (encountergroup::HasAssignedOwner(bot, target))
        return !encountergroup::IsOwner(bot, target);
    if ((!target || !target->IsIgnoringMisdirection()) && RedirectingThreatToTank(bot)) return false;
    Map const* map = bot->GetMap();
    if (!map || (!map->IsDungeon() && !map->IsContinent())) return false;
    // Reuse the core's grey-level threshold instead of a second level formula.
    if (target && (target->GetTypeId() != TYPEID_UNIT ||
        (!strictEliteArea && MaNGOS::XP::IsTrivialLevelDifference(bot->GetLevel(), target->GetLevelForTarget(bot)))
        || (map->IsContinent() && !static_cast<Creature const*>(target)->IsElite()))) return false;
    if (!strictEliteArea && curator::IsBoss(target)
        && curator::BurnPhase(bot, target)) return false;
    if (!strictEliteArea && targetpolicy::IgnoresThreat(PossibleAttackTargetsValue::IgnoreModeOf(target))) return false;
    // [2026-12-11 站长口径] 治疗不再豁免：同样走 100% 停手 / 90% 继续。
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

bool AttackAction::RedirectingThreatToTank(Player* bot)
{
    if (!bot || bot->getClass() != CLASS_HUNTER || !bot->HasAura(34477) || !bot->GetGroup())
        return false;
    Player* tank = dynamic_cast<Player*>(bot->getHostileRefManager().GetThreatRedirectionTarget());
    return tank && tank->IsAlive() && tank->GetGroup() == bot->GetGroup()
        && tank->IsInMap(bot) && PlayerbotAI::IsTank(tank);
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

    double CompleteAreaThreat(Player* bot, Unit* target, SpellEntry const* spell,
        std::set<uint32>& path, unsigned seedExplosions)
    {
        double const invalid = std::numeric_limits<double>::quiet_NaN();
        if (!spell || !path.insert(spell->Id).second) return invalid;
        SpellThreatEntry const* fixed = sSpellMgr.GetSpellThreatEntry(spell->Id);
        if (fixed && (fixed->threat || fixed->ap_bonus != 0.0f)) return invalid;
        double threat = 0.0;
        for (uint32 e = 0; e < MAX_EFFECT_INDEX; ++e)
        {
            // Script effects may add damage outside SpellEntry. This preview is
            // only used for damaging elite AOE, so ordinary control stays out.
            if (spell->Effect[e] == SPELL_EFFECT_DUMMY || spell->Effect[e] == SPELL_EFFECT_SCRIPT_EFFECT) return invalid;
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
            if (spell->Effect[e] == SPELL_EFFECT_THREAT || spell->Effect[e] == SPELL_EFFECT_THREAT_ALL) return invalid;
            if (IsThreatDamageEffect(spell, e) && !target->IsImmuneToSpellEffect(spell, SpellEffectIndex(e), false))
            {
                // Use the same core previews as FillExpectedDamage, retaining
                // maximum rolls and crits and every tick rather than a mean.
                // Weapon/proc/percentage/mana damage needs a different model.
                if (!periodic && spell->Effect[e] != SPELL_EFFECT_SCHOOL_DAMAGE
                    && spell->Effect[e] != SPELL_EFFECT_ENVIRONMENTAL_DAMAGE
                    && spell->Effect[e] != SPELL_EFFECT_HEALTH_LEECH) return invalid;
                SpellEffectIndex const effect = SpellEffectIndex(e);
                SpellSchoolMask const school = GetSpellSchoolMask(spell);
                int32 const base = bot->CalculateSpellEffectValue(target, spell, effect, nullptr, true, false);
                uint32 damage = bot->SpellDamageBonusDone(target, school, spell, effect,
                    uint32(std::max(0, base)), periodic ? DOT : SPELL_DIRECT_DAMAGE, 1, false);
                damage = target->SpellDamageBonusTaken(bot, school, spell, effect, damage,
                    periodic ? DOT : SPELL_DIRECT_DAMAGE, 1, false);
                float worst = AttackAction::DamageThreat(bot, target, spell, float(damage), false);
                if (!periodic && !spell->HasAttribute(SPELL_ATTR_EX2_CANT_CRIT)
                    && !spell->HasAttribute(SPELL_ATTR_EX3_IGNORE_CASTER_MODIFIERS))
                {
                    float const baseMultiplier = spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE
                        || spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED ? 2.0f : 1.5f;
                    float multiplier = baseMultiplier * (1.0f + 0.01f * (
                        bot->GetTotalAuraModifierByMiscMask(SPELL_AURA_MOD_CRIT_DAMAGE_BONUS, school)
                        + bot->GetTotalAuraModifierByMiscMask(SPELL_AURA_MOD_CRIT_PERCENT_VERSUS, target->GetCreatureTypeMask())));
                    float bonus = multiplier - 1.0f;
                    bot->ApplySpellMod(spell->Id, SPELLMOD_CRIT_DAMAGE_BONUS, bonus, false);
                    multiplier = std::max(1.0f, (bonus + 1.0f)
                        * target->GetCritTakenMultiplier(school, SpellDmgClass(spell->DmgClass), 0.0f, false));
                    float const critical = AttackAction::DamageThreat(bot, target, spell, float(damage) * multiplier, true);
                    if (!std::isfinite(critical)) return invalid;
                    worst = std::max(worst, critical);
                }
                if (!std::isfinite(worst) || worst < 0.0f) return invalid;
                threat += double(worst) * repeats;
            }
            if (spell->EffectTriggerSpell[e])
            {
                if (!periodicTrigger && spell->Effect[e] != SPELL_EFFECT_TRIGGER_SPELL) return invalid;
                threat += CompleteAreaThreat(bot, target, sServerFacade.LookupSpellInfo(spell->EffectTriggerSpell[e]), path, seedExplosions) * repeats;
            }
        }
        // Seed's script adds an explosion that is absent from DBC triggers.
        if (sSpellMgr.GetFirstSpellInChain(spell->Id) == dpsfsm::policy::kSeedLearnedSpell)
            threat += CompleteAreaThreat(bot, target, sServerFacade.LookupSpellInfo(dpsfsm::policy::kSeedExplosionSpell), path, seedExplosions)
                * seedExplosions;
        path.erase(spell->Id);
        return threat;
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
    double const threat = CompleteAreaThreat(bot, target, spell, path, seedExplosions)
        * (spell->Id == dpsfsm::policy::kSeedExplosionSpell ? seedExplosions : 1u);
    return float(threat);
}

bool AttackAction::CanFinishWithinTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell)
{
    if (!ai || !bot || !target || !bot->IsInWorld() || !bot->IsAlive()
        || !target->IsInWorld() || !target->IsAlive() || !target->IsInMap(bot)
        || target->GetTypeId() != TYPEID_UNIT || !bot->CanAttack(target)
        || PlayerbotAI::IsTank(bot) || PlayerbotAI::IsHeal(bot)) return false;
    bool const damageArea=IsDamageArea(damageSpell);
    // Elite AOE safety never derives from another DPS's expected share of HP.
    if (IsEliteThreatTarget(target) && damageArea) return false;
    // A ranked/mechanic ceiling must exist even when the target is almost dead.
    if (creaturecombat::GetThreatRule(target->GetMapId(), target->GetEntry()).Enabled()
        || UsesRankedTankCeiling(target, bot)) return false;

    float const tank = ThreatValue::GetTankThreat(ai, target, 1u);
    float const mine = target->getThreatManager().getThreat(bot);
    double const room = double(tank) - double(mine);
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

    // [2026-12-11 站长口径] 面积伤害按**面积内每一只怪**判 OT：
    //   任何一只的（它自己的当前仇恨 + 这一发按暴击算的预计仇恨）达到它自己坦克的 100%
    //   ⇒ 这一发不能放。`AreaDamageThreat()` 内部已经取"最大掷点 + 暴击"的最坏值。
    //   还没被任何人接的怪（自己 0、坦克也 0）不参与：那不是 OT，是"没人开怪"。
    bool AreaThreatWouldOverdraw(PlayerbotAI* ai, Player* bot, Unit* primary,
        SpellEntry const* spell, unsigned seedExplosions)
    {
        if (!ai || !bot || !primary || !spell) return true;
        // [2026-12-11 站长口径] 坦克自己就是那条仇恨线：坦克的自身中心 AoE（奉献）用于拉怪/建仇恨，
        //   不能拿"自己的仇恨 vs 自己的仇恨"去判 OT —— 那样 selfThreat + extra >= tankThreat 恒成立，
        //   每一发都会被拒（云端实测 34 次 result=36，被 FsmCast 记成 SPELL_FAILED_IMMUNE）。
        //   坦克一律不做 primary 投影。
        if (ai->IsTank(bot)) return false;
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
            float const selfThreat = unit->getThreatManager().getThreat(bot);
            float const tankThreat = ThreatValue::GetTankThreat(ai, unit, 0);
            if (!(selfThreat > 0.0f) && !(tankThreat > 0.0f)) continue; // 没人接的怪不算 OT
            float const extra = AttackAction::AreaDamageThreat(bot, unit, spell, seedExplosions);
            // 投影无法界定 ⇒ 保守按停手处理（沿用旧口径）。
            if (!std::isfinite(extra) || extra < 0.0f || !std::isfinite(selfThreat)) return true;
            if (!(tankThreat > 0.0f)) return true; // 只有自己有仇恨 ⇒ 放出去必然由自己顶住
            if (selfThreat + extra >= tankThreat) return true;
        }
        return false;
    }
}

bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target)
{
    return WaitingForTankThreat(ai, bot, target, nullptr);
}

bool AttackAction::WaitingForTankThreat(PlayerbotAI* ai, Player* bot, Unit* target, SpellEntry const* damageSpell, unsigned seedExplosions)
{
    // Kill a hatchling that escaped its collector immediately. Seed and every
    // other damage area retain their normal footprint/threat admission.
    if (!IsDamageArea(damageSpell) && janalai::LooseHatchling(bot, target)) return false;
    bool const eliteArea = IsEliteThreatTarget(target) && IsDamageArea(damageSpell);
    // [2026-12-10 站长口径] 1 级暴风雪是**减速工具**：精英也放行（不需要仇恨）。
    //   只有它自己的低伤害承担风险，不因为目标是精英就挡住减速覆盖。
    if (IsUtilityBlizzard(damageSpell)) return false;
    if (!target || !ShouldControlThreat(ai, bot, target, eliteArea))
        return false;

    creaturecombat::ThreatRule const threatRule = creaturecombat::GetThreatRule(target->GetMapId(), target->GetEntry());
    bool const hasThreatRule = threatRule.Enabled();


    bool gruulHold=false;
    if(gruul::ThreatHold(bot,target,gruulHold))return gruulHold;

    // [2026-12-11 站长口径] 治疗也纳入 100%/90% 仇恨门（不再整体豁免）。
    Group* group = bot->GetGroup();
    if (!group)
        return false;

    bool const assignedOwner = encountergroup::HasAssignedOwner(bot, target);
    Player* tank = encountergroup::Owner(bot, target);
    for (GroupReference* ref = assignedOwner ? nullptr : group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (member && member != bot && sServerFacade.IsAlive(member) && ai->IsTank(member))
        {
            tank = member;
            break;
        }
    }

    if (!tank)
        return assignedOwner;

    // [2026-11-23 站长口径] **点名目标的"未接战"豁免**：被点名（真人骷髅 / prio5）的怪
    //   如果根本还没进战斗，坦克仇恨必然是 0 ⇒ 老门会把它永久 hold 住，DPS 永远不转火。
    //   只豁免"没有任何人接战"（不在战斗且没有当前受害者）的目标；一旦它开始打人、
    //   或者身上有仇恨，立刻回到原有仇恨门（11-20 "优先级不越仇恨"的口径不破）。
    if (!eliteArea && PossibleAttackTargetsValue::IsOrderedFocus(target, bot)
        && !target->IsInCombat() && !target->getThreatManager().getCurrentVictim())
        return false;

    // Priority rank never bypasses threat; explicit no_threat_wait is handled by ShouldControlThreat.

    // ==========================================================================
    // [2026-12-11 站长口径] 仇恨门重做：**三个门槛分开**，全职业同一条线，
    //   不给任何单独 boss 加额外门限（`ai_playerbot_threat_rule` 的 tank_rank/dps_pct
    //   不再参与 DPS 准入；这里也不再按 boss 名次取基准）。
    //     ① 起手门槛：坦克没领先 `lead` ⇒ 不许开打；
    //        lead 阶梯不变：Lead → 世界 boss 1500 → 免嘲讽 3000 → 否则 min(Lead, 精英500/普通200)。
    //     ② 停手门槛：自己对坦克的仇恨 ≥ 100% ⇒ 停手（同一刻由 EmergencyFsm 触发消仇恨）；
    //     ③ 继续门槛：掉到 < 90% 才恢复输出；100%～90% 之间保持原状态（每目标锁存，防抖）。
    //   旧写法 `self*pct/100 >= tank` 把 pct 乘在**自己**身上，方向是反的
    //   （配 120 等于 83% 就停手），已废。
    // ==========================================================================
    {
        float const selfThreat = target->getThreatManager().getThreat(bot);
        float const tankThreat = ThreatValue::GetTankThreat(ai, target, 0);
        bool const damageArea = IsDamageArea(damageSpell);
        // [2026-12-02] Trash lead caps: ordinary 200, elite 500. Bosses and
        // taunt-immune or explicitly configured targets retain their configured lead.
        uint32 absLead = sPlayerbotAIConfig.waitForAttackThreatLead;
        if (target->GetTypeId() == TYPEID_UNIT)
        {
            Creature* tc = static_cast<Creature*>(target);
            // [2026-12-04] 副本自动推进废弃：不再用路线表判 boss，boss 走既有世界 boss 判定。
            if (tc->IsWorldBoss())
                absLead = sPlayerbotAIConfig.waitForAttackThreatLeadBoss;
            if (ai::combatcontrol::IsImmuneToTaunt(tc))
                absLead = sPlayerbotAIConfig.waitForAttackThreatLeadImmune;
            else if (!hasThreatRule && !tc->IsWorldBoss())
                absLead = std::min(absLead, tc->IsElite() ? 500u : 200u);
        }

        if (damageArea) absLead=uint32(std::ceil(dpsfsm::policy::AreaThreatWithMargin(absLead)));

        // ②③ 的百分比门槛：都**读配置**（`AiPlayerbot.WaitForAttackThreatHoldPercent` /
        //   `...ResumePercent`）。[2026-12-11 站长口径] 配置里写多少就按多少生效，
        //   代码不再硬编码 100，也不再无视配置文件。
        float const holdPct = float(sPlayerbotAIConfig.waitForAttackThreatHoldPercent
            ? sPlayerbotAIConfig.waitForAttackThreatHoldPercent : 100u);
        float const resumePct = float(sPlayerbotAIConfig.waitForAttackThreatResumePercent
            ? sPlayerbotAIConfig.waitForAttackThreatResumePercent : 100u);
        // 伤害面积先算"这一发打完会不会越线"的预计仇恨；起手/停手/继续都用同一份。
        float const extra = eliteArea ? AreaDamageThreat(bot, target, damageSpell, seedExplosions) : 0.0f;
        bool const projectedValid = !eliteArea
            || (std::isfinite(extra) && extra >= 0.0f && std::isfinite(selfThreat));
        // 面积伤害的预计仇恨无法界定 ⇒ 保守按停手处理（原语义，不放行）。
        if (eliteArea && !projectedValid)
            return true;
        float const line = eliteArea ? selfThreat + extra : selfThreat;

        ai::combatmovement::BotState& state=ai::combatmovement::StateOf(bot);
        if (!bot->IsInCombat() || state.threatMap != bot->GetMapId()
            || state.threatInstance != bot->GetInstanceId())
        {
            state.heldThreatTargets.clear();
            state.threatMap = bot->GetMapId();
            state.threatInstance = bot->GetInstanceId();
        }
        ObjectGuid const guid = target->GetObjectGuid();
        bool hold = false;

        if (eliteArea)
        {
            // [2026-12-11 站长口径] 面积伤害判据重做：
            //   ① 检查**面积内每一只怪**会不会 OT（不是只看主目标）；
            //   ② 阈值仍是 100%，恢复也用 100% —— 只要不会越过任何一只就放行（不再走 90% 迟滞）；
            //   ③ 起手仍要过 lead 阶梯（`absLead` 已按面积 ×1.1 留余量）。
            bool const overdraw = AreaThreatWouldOverdraw(ai, bot, target, damageSpell, seedExplosions);
            bool const openingHold = selfThreat <= 0.0f
                && dpsfsm::policy::TankThreatOpeningHolds(tankThreat, line, float(absLead));
            hold = overdraw || openingHold;
        }
        else
        {
            // ① 起手门槛：还没在这只怪身上产生过仇恨 ⇒ 坦克必须领先 lead。
            auto const held = state.heldThreatTargets.find(guid);
            if (selfThreat <= 0.0f)
            {
                if (held != state.heldThreatTargets.end()) state.heldThreatTargets.erase(held);
                return dpsfsm::policy::TankThreatOpeningHolds(tankThreat, line, float(absLead))
                    || dpsfsm::policy::TankThreatHoldLine(tankThreat, line, holdPct);
            }
            if (held != state.heldThreatTargets.end())
            {
                hold = !dpsfsm::policy::TankThreatResumeLine(tankThreat, line, resumePct);
                if (!hold) state.heldThreatTargets.erase(held);
            }
            else if ((hold = dpsfsm::policy::TankThreatHoldLine(tankThreat, line, holdPct)))
                state.heldThreatTargets.insert(guid);
        }

        // 收尾阀：剩余生命能压在坦克剩下的空间里 ⇒ 放行（不改锁存，下一 tick 重新判）。
        bool const finishAllowed = hold && !eliteArea && CanFinishWithinTankThreat(ai, bot, target,
            IsDamageArea(damageSpell) ? damageSpell : nullptr);
        if (finishAllowed) hold = false;

        if(hold)++state.threatHolds;
        uint32 const now=WorldTimer::getMSTime();
        if (finishAllowed && IsDamageArea(damageSpell) && PlayerbotAI::PullAdmissionTraceEnabled())
        {
            static thread_local std::map<std::tuple<uint32, uint32, uint32>, uint32> logged;
            uint32& previous = logged[std::make_tuple(bot->GetGUIDLow(), damageSpell->Id, target->GetGUIDLow())];
            if (!previous || WorldTimer::getMSTimeDiff(previous, now ? now : 1) >= 1000)
            {
                previous = now ? now : 1;
                sLog.outError("[AOE-HP-ALLOW] bot=%u spell=%u target=%u entry=%u hp=%u share=%.6f tank=%.3f self=%.3f room=%.3f",
                    bot->GetGUIDLow(), damageSpell->Id, target->GetGUIDLow(), target->GetEntry(), target->GetHealth(),
                    AreaDamageShare(bot, target, damageSpell), tankThreat, selfThreat, double(tankThreat) - selfThreat);
            }
        }
        bool const audit=std::getenv("BOT_KARA_AUDIT")!=nullptr;
        if((hold || audit) && (!state.threatLogAt
            || WorldTimer::getMSTimeDiff(state.threatLogAt,now?now:1)>=(audit?1000u:30000u)))
        {
            state.threatLogAt=now?now:1;
            sLog.outError("[THREAT-GATE] bot=%u entry=%u tank=%.3f self=%.3f lead=%u hold=%u latch=%u melee=%u elite_area=%u spell=%u extra=%.3f projected=%.3f",
                bot->GetGUIDLow(),target->GetEntry(),tankThreat,selfThreat,absLead,uint32(hold),uint32(state.heldThreatTargets.count(guid)),
                uint32(partypos::RoleOf(bot,target)==partypos::ROLE_MELEE),
                uint32(eliteArea),damageSpell?damageSpell->Id:0u,extra,line);
        }
        return hold;
    }

    // [2026-10-25 站长口径] 下面这段"受害者是队友 ⇒ 允许还手 / 坦克没仇恨 ⇒ 也允许"的旁路已删除：
    //   "坦克没有仇恨 DPS 就不该开始打"，判断统一在上面那道门里做。
    return false;
}

bool AttackAction::PetAttack(Player* requester, Unit* target)
{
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
    return ai->GetUnit(AI_VALUE(ObjectGuid, "duel target"));
}

bool AttackDuelOpponentAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    return Attack(requester, ai->GetUnit(AI_VALUE(ObjectGuid, "duel target")));
}
