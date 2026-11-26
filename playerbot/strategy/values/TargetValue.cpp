
#include "playerbot/playerbot.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/PartyControl.h"
#include "playerbot/InterruptAllocation.h"
#include "playerbot/TargetCastAdmission.h"
#include "TargetValue.h"

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "RtiTargetValue.h"
#include "PossibleAttackTargetsValue.h"
#include "Entities/Unit.h"
#include "LastMovementValue.h"
#include "playerbot/strategy/values/Formations.h"

#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"

using namespace ai;

Unit* TargetValue::FindTarget(FindTargetStrategy* strategy)
{
    std::list<ObjectGuid> attackers = ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("attackers")->Get();
    for (std::list<ObjectGuid>::iterator i = attackers.begin(); i != attackers.end(); ++i)
    {
        Unit* unit = ai->GetUnit(*i);
        if (!unit)
            continue;

        ThreatManager &threatManager = sServerFacade.GetThreatManager(unit);
        strategy->CheckAttacker(unit, &threatManager);
    }

    return strategy->GetResult();
}

bool FindNonCcTargetStrategy::IsCcTarget(Unit* attacker)
{
    if (!PossibleAttackTargetsValue::IsControlEligible(attacker, ai->GetBot())) return false;
    if (PossibleAttackTargetsValue::IsCcMarked(attacker, ai->GetBot()))
        return PossibleAttackTargetsValue::ProtectStar(attacker, ai->GetBot());
    Group* group = ai->GetBot()->GetGroup();
    if (group)
    {
        Group::MemberSlotList const& groupSlot = group->GetMemberSlots();
        for (Group::member_citerator itr = groupSlot.begin(); itr != groupSlot.end(); itr++)
        {
            Player *player = sObjectMgr.GetPlayer(itr->guid);
            if (!player || !sServerFacade.IsAlive(player) || !ai->IsSafe(player))
                continue;

            if (player->GetPlayerbotAI())
            {
                if (PAI_VALUE(ObjectGuid,"rti cc target") == attacker->GetObjectGuid())
                    return true;

                std::string rti = PAI_VALUE(std::string,"rti cc");
                int index = RtiTargetValue::GetRtiIndex(rti);
                if (index != -1 && (index != RtiTargetValue::GetRtiIndex("skull") || player->IsInCombat()))
                {
                    uint64 guid = group->GetTargetIcon(index);
                    if (guid && attacker->GetObjectGuid() == ObjectGuid(guid))
                        return true;
                }
            }
        }
    }

    return false;
}

void FindTargetStrategy::GetPlayerCount(Unit* creature, int* tankCount, int* dpsCount)
{
    Player* bot = ai->GetBot();
    if (tankCountCache.find(creature) != tankCountCache.end())
    {
        *tankCount = tankCountCache[creature];
        *dpsCount = dpsCountCache[creature];
        return;
    }

    *tankCount = 0;
    *dpsCount = 0;

    Unit::AttackerSet attackers(creature->getAttackers());
    for (std::set<Unit*>::const_iterator i = attackers.begin(); i != attackers.end(); i++)
    {
        Unit* attacker = *i;
        if (!attacker || !sServerFacade.IsAlive(attacker) || attacker == bot)
            continue;

        Player* player = dynamic_cast<Player*>(attacker);
        if (!player)
            continue;

        if (ai->IsTank(player))
            (*tankCount)++;
        else
            (*dpsCount)++;
    }

    tankCountCache[creature] = *tankCount;
    dpsCountCache[creature] = *dpsCount;
}

TravelTarget* LeaderTravelTargetValue::Calculate()
{
    TravelTarget* target = AI_VALUE(TravelTarget*, "travel target");

    Player* player = ai->GetGroupMaster();
    if (!player || player == bot || !player->GetPlayerbotAI() || !ai->IsSafe(player))
        return target;

    if (bot->GetGroup() && !ai->IsGroupLeader())
        if (!(ai->HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) ||
            ai->HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)) &&
            !ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT) &&
            !ai->HasStrategy("guard", BotState::BOT_STATE_NON_COMBAT))
            return target;

     TravelTarget* leaderTarget = PAI_VALUE(TravelTarget*, "travel target");

     if (!leaderTarget)
         return target;

     return leaderTarget;
}

WorldPosition LastLongMoveValue::Calculate()
{
    LastMovement& lastMove = *context->GetValue<LastMovement&>("last movement");

    if (lastMove.lastPath.empty())
        return WorldPosition();

    return lastMove.lastPath.getBack();
}

WorldPosition HomeBindValue::Calculate()
{
    float x, y, z;
    uint32 mapId;
    bot->GetHomebindLocation(x, y, z, mapId);
    return WorldPosition(mapId, x, y, z, 0.0);
}

std::string RpgTargetValue::Format()
{
    return chat->formatGuidPosition(value, bot);
}

std::string HomeBindValue::Format()
{
    WorldPosition pos = this->Calculate();
    return chat->formatWorldPosition(pos);
}

void PullTargetValue::Set(ObjectGuid unitGuid)
{
    guid = unitGuid;
}

ObjectGuid PullTargetValue::Get()
{   
    return guid;
}

ObjectGuid FollowTargetValue::Calculate()
{
    Unit* followTarget = ai->GetFollowTarget();

    return followTarget ? followTarget->GetObjectGuid() : ObjectGuid();
}

ObjectGuid ClosestAttackerTargetingMeTargetValue::Calculate()
{
    Unit* result = nullptr;
    float closest = 9999.0f;

    const std::list<ObjectGuid>& attackers = AI_VALUE(std::list<ObjectGuid>, "attackers targeting me");
    for (const ObjectGuid& attackerGuid : attackers)
    {
        Unit* attacker = ai->GetUnit(attackerGuid);
        if (attacker)
        {
            const float distance = bot->GetDistance(attacker, true, DIST_CALC_COMBAT_REACH);
            if (distance < closest)
            {
                closest = distance;
                result = attacker;
            }
        }
    }

    return result ? result->GetObjectGuid() : ObjectGuid();
}

std::list<ObjectGuid> FriendlyManualTargetsValue::Get()
{
    value.remove_if([&](const ObjectGuid& playerGuid)
    {
        Unit* player = ai->GetUnit(playerGuid);
        if (ai->IsSafe(player))
        {
            if (bot->IsInGroup(player))
            {
                return false;
            }
        }

        return true;
    });

    return value;
}

std::list<ObjectGuid> FriendlyManualTargetsValue::LazyGet()
{
    return Get();
}

GuidPosition ClosestEntryValue::Calculate()
{
    // Implement the logic to calculate the closest entry target
    WorldPosition botPos(bot);

    if (!Qualified::isValidNumberString(qualifier))
        return GuidPosition();

    int32 entry = stoi(qualifier);

    if (entry > 0)
    {
        std::vector<CreatureDataPair const*> creatures = botPos.getCreaturesNear(0.0f, entry);

        float minDistance = std::numeric_limits<float>::max();
        GuidPosition closestTarget;

        for (auto& creature : creatures)
        {
            GuidPosition target(creature);
            float distance = botPos.sqDistance2d(target);
            if (distance < minDistance)
            {
                minDistance = distance;
                closestTarget = target;
            }
        }

        return closestTarget;
    }
    else
    {
        std::vector<GameObjectDataPair const*> gameObjects = botPos.getGameObjectsNear(0.0f, -entry);
        float minDistance = std::numeric_limits<float>::max();
        GuidPosition closestTarget;
        for (auto& gameObject : gameObjects)
        {
            GuidPosition target(gameObject);
            float distance = botPos.sqDistance2d(target);
            if (distance < minDistance)
            {
                minDistance = distance;
                closestTarget = target;
            }
        }
        return closestTarget;
    }

    return GuidPosition();
}

// ===========================================================================
// [BOSS 战策略值 2026-10-19] `enemy casting target` / `enemy casting interruptible target`
//   （见 TargetValue.h 顶部同一段注释）
// ===========================================================================

namespace
{
    // 一个候选是否算"在读条的敌人"：敌对 + 活着 + 正在施放**非近战**法术（+ 可选可打断 + 可选法术过滤）
    static bool IsEnemyCastingCandidate(PlayerbotAI* ai, Player* bot, Unit* unit, bool interruptibleOnly, uint32 spellFilter)
    {
        if (!unit || unit == bot || !unit->IsInWorld() || !unit->IsAlive())
            return false;

        if (unit->GetMapId() != bot->GetMapId())
            return false;

        if (!ai->IsSafe(unit) || !sServerFacade.IsHostileTo(unit, bot))
            return false;

        // IsNonMeleeSpellCasted = 正在施放/引导非近战法术（近战平砍/自动射击不算）
        if (!unit->IsNonMeleeSpellCasted(true))
            return false;

        if (interruptibleOnly && (!unit->IsInterruptible() || !encountertactics::InterruptWindowOpen(unit)
            || !encountertactics::InterruptAllowed(unit)
            || ai::partycontrol::Pending(bot, bot, unit, ai::partycontrol::StopsCast)))
            return false;

        if (spellFilter)
        {
            Spell* spell = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!spell)
                spell = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL);

            if (!spell || !spell->m_spellInfo || spell->m_spellInfo->Id != spellFilter)
                return false;
        }

        return true;
    }

    // [2026-10-18 站长口径] 观测"怪在读治疗/控制条"（dev/193）：
    //   打断扫描覆盖所有视野内的敌对施法者，比只靠 ThreatTier 被调到的时机更全，
    //   观测计数才攒得起来（ ThreatTier 里也会观测，两处去重由 ObservePriorityCast 保证）。
    static void ObservePriorityCastOf(Unit* unit)
    {
        if (!unit || !unit->IsNonMeleeSpellCasted(true))
            return;

        if (Spell* spell = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL))
            if (spell->m_spellInfo)
                PossibleAttackTargetsValue::ObservePriorityCast(unit, spell->m_spellInfo->Id);

        if (Spell* spell = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
            if (spell->m_spellInfo)
                PossibleAttackTargetsValue::ObservePriorityCast(unit, spell->m_spellInfo->Id);
    }
}

ObjectGuid EnemyCastingTargetValue::Calculate()
{
    Player* bot = ai->GetBot();
    if (!bot)
        return ObjectGuid();

    float range = 30.0f;
    uint32 spellFilter = 0;

    // 限定词解析：空限定词 ⇒ 全部走默认；非法 token 直接忽略（不崩、不误解）
    if (!getQualifier().empty())
    {
        std::vector<std::string> tokens = Qualified::getMultiQualifiers(getQualifier(), ",");
        for (std::vector<std::string>::const_iterator i = tokens.begin(); i != tokens.end(); ++i)
        {
            if (i->empty())
                continue;

            // 裸数字 = 半径（写起来最短：`enemy casting target::25`）
            if (Qualified::isValidNumberString(*i))
            {
                range = (float)atof(i->c_str());
                continue;
            }

            std::vector<std::string> parts = Qualified::getMultiQualifiers(*i, "::");
            if (parts.size() != 2 || !Qualified::isValidNumberString(parts[1]))
                continue;

            if (parts[0] == "dist" || parts[0] == "distance")
                range = (float)atof(parts[1].c_str());
            else if (parts[0] == "spellid")
                spellFilter = (uint32)atoi(parts[1].c_str());
        }
    }

    if (range <= 0.0f || range > sPlayerbotAIConfig.sightDistance)
        return ObjectGuid();

    // 1) current target 优先（最热路径；命中就不进范围扫描）
    Unit* currentTarget = nullptr;
    if (Value<ObjectGuid>* currentTargetValue = ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target"))
        currentTarget = ai->GetUnit(currentTargetValue->Get());

    if (!interruptibleOnly && IsEnemyCastingCandidate(ai, bot, currentTarget, interruptibleOnly, spellFilter) &&
        sServerFacade.GetDistance2d(bot, currentTarget) <= range)
    {
        ObservePriorityCastOf(currentTarget);
        return currentTarget->GetObjectGuid();
    }

    // 2) 范围扫描：AnyUnfriendlyUnitInObjectRangeCheck 自带"敌对 + 射程内 + 有 LOS + 忽略图腾"，
    //    Cell::VisitAllObjects 只访问与 range 相交的格子（不是全图扫描）。
    std::list<Unit*> units;
    MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(bot, range);
    MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(units, check);
    // 注意 `Cell` 是**全局**命名空间里的 struct（Grids/Cell.h），不在 MaNGOS 里
    Cell::VisitAllObjects((const WorldObject*)bot, searcher, range);
    if (currentTarget && std::find(units.begin(), units.end(), currentTarget) == units.end())
        units.push_back(currentTarget);

    Unit* best = nullptr;
    float bestDistance = 0.0f;
    int32 bestPriority = -1;
    for (std::list<Unit*>::iterator i = units.begin(); i != units.end(); ++i)
    {
        Unit* unit = *i;
        if (!IsEnemyCastingCandidate(ai, bot, unit, interruptibleOnly, spellFilter))
            continue;

        ObservePriorityCastOf(unit);

        float distance = sServerFacade.GetDistance2d(bot, unit);
        if (distance > range)
            continue;

        int32 const priority = interruptibleOnly ? PossibleAttackTargetsValue::PriorityRankOf(unit) : 0;
        if (!best || priority > bestPriority || (priority == bestPriority && distance < bestDistance))
        {
            best = unit;
            bestDistance = distance;
            bestPriority = priority;
        }
    }

    return best ? best->GetObjectGuid() : ObjectGuid();
}

namespace ai { namespace interrupts {
    std::vector<char const*> SpellNames(Player* bot)
    {
        std::vector<char const*> names;
        switch (bot->getClass())
        {
            case CLASS_WARRIOR: names = {"pummel", "shield bash", "concussion blow", "intercept"}; break;
            case CLASS_ROGUE: names = {"kick", "kidney shot"}; break;
            case CLASS_MAGE: names = {"counterspell"}; break;
            case CLASS_SHAMAN: names = {"earth shock"}; break;
            case CLASS_PALADIN: names = {"hammer of justice"}; break;
            case CLASS_DRUID: names = {"bash", "feral charge"}; break;
            case CLASS_WARLOCK: names = {"spell lock", "shadowfury"}; break;
            default: break;
        }
        names.push_back("arcane torrent");
        return names;
    }

    bool IsInterruptSpell(Player* bot, uint32 spell)
    {
        for (char const* name : SpellNames(bot))
            if (uint32 const id = bot->GetPlayerbotAI()->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get())
                if (id == spell) return true;
        return false;
    }

    static bool Enemy(PlayerbotAI* ai, Unit* target)
    {
        Player* bot = ai->GetBot();
        return target && target->IsAlive() && target->IsInWorld() && target->IsInMap(bot)
            && ai->IsSafe(target) && bot->CanAttack(target)
            && partypos::EngagedByParty(bot, target)
            && !target->IsCrowdControlled() && !target->HasBreakableByDamageCrowdControlAura()
            && !targetpolicy::IgnoresAll(PossibleAttackTargetsValue::IgnoreModeOf(target));
    }

    static uint8 StopMask(Unit* caster, Unit* target, SpellEntry const* spell, bool execute)
    {
        uint8 mask = 0;
        for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
        {
            bool const stun = spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                && spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN;
            bool const interrupt = spell->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST
                || (spell->Effect[i] == SPELL_EFFECT_APPLY_AURA
                    && (spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE
                        || spell->EffectApplyAuraName[i] == SPELL_AURA_MOD_PACIFY_SILENCE));
            if ((stun || (interrupt && (!execute || target->IsInterruptible())))
                && !target->IsImmuneToSpell(spell, false, uint8(1 << i), caster)
                && !target->IsImmuneToSpellEffect(spell, SpellEffectIndex(i), false)) mask |= 1 << i;
        }
        return mask;
    }

    static bool Ready(Player* bot, Unit* target, uint32 id, bool execute)
    {
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        SpellEntry const* info = sServerFacade.LookupSpellInfo(id);
        Pet* pet = bot->GetPet();
        Unit* caster = bot->HasSpell(id) ? static_cast<Unit*>(bot)
            : pet && pet->HasSpell(id) ? static_cast<Unit*>(pet) : nullptr;
        if (!id || !info || !caster || !caster->IsAlive() || !caster->IsInWorld() || !caster->IsInMap(target)
            || !caster->IsSpellReady(id)
            || caster->IsNonMeleeSpellCasted(false, false, true)
            || bot->IsMounted() || !caster->IsWithinLOSInMap(target, true)) return false;
        uint8 const mask = StopMask(caster, target, info, execute);
        if (!mask || GetSpellCastTime(info, caster) != 0) return false;
        // CheckCast is a probe, not SpellStart/CheckBotTargets. In particular an
        // idle, previously observed caster can still require a reserved cooldown.
        Spell probe(caster, info, false);
        probe.m_targets.setUnitTarget(target);
        SpellCastResult const result = probe.CheckCast(true);
        if (result != SPELL_CAST_OK)
        {
            if (result != SPELL_FAILED_NOT_INFRONT && result != SPELL_FAILED_UNIT_NOT_INFRONT) return false;
            // A charge's root/path checks run after facing in CheckCast. Do not
            // count it until the complete native probe succeeds.
            for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                if (info->Effect[i] == SPELL_EFFECT_CHARGE) return false;
            SpellCastResult const range = probe.CheckRange(true);
            uint32 param = 0;
            if ((range != SPELL_CAST_OK && range != SPELL_FAILED_UNIT_NOT_INFRONT)
                || probe.CheckItems() != SPELL_CAST_OK || probe.CheckPower(true) != SPELL_CAST_OK
                || probe.CheckCasterAuras(param) != SPELL_CAST_OK) return false;
        }
        if (!dpsfsm::CanStartDamageArea(bot, info, target)) return false;
        return !execute || (ai->IsInterruptableSpellCasting(target, id, mask)
            && targetadmission::Allows(caster, info, target, EFFECT_MASK_ALL, true));
    }

    Decision Select(PlayerbotAI* ai)
    {
        // Another member's tick flag may describe its previous AI update.
        // Team capacity is native state; only gate the calling actor's budget.
        if (ai->SkillIssuedThisTick()) return {};
        Player* bot = ai->GetBot();
        std::vector<Player*> actors;
        auto addActor = [&](Player* member)
        {
            if (member && member->GetPlayerbotAI() && !member->isRealPlayer()
                && member->IsAlive() && member->IsInWorld() && member->IsInMap(bot)
                && !member->IsBeingTeleported()) actors.push_back(member);
        };
        if (Group* group = bot->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next()) addActor(ref->getSource());
        else addActor(bot);
        std::sort(actors.begin(), actors.end(), [](Player* a, Player* b) { return a->GetObjectGuid() < b->GetObjectGuid(); });
        if (actors.empty()) return {};

        Player* anchor = actors.front();
        auto* value = dynamic_cast<EnemyCastingTargetValue*>(anchor->GetPlayerbotAI()->GetAiObjectContext()
            ->GetValue<ObjectGuid>("enemy casting interruptible target"));
        if (!value) return {};
        Memory& memory = value->InterruptMemory();
        if (memory.map != bot->GetMapId() || memory.instance != bot->GetInstanceId())
        {
            memory.casters.clear();
            memory.healers.clear();
            memory.map = bot->GetMapId();
            memory.instance = bot->GetInstanceId();
        }
        // Every surviving member retains the observation. Losing the lowest
        // GUID member must not silently release the party's last interrupt.
        for (Player* actor : actors)
            if (auto* other = dynamic_cast<EnemyCastingTargetValue*>(actor->GetPlayerbotAI()->GetAiObjectContext()
                ->GetValue<ObjectGuid>("enemy casting interruptible target")))
            {
                Memory const& known = other->InterruptMemory();
                if (known.map == memory.map && known.instance == memory.instance)
                {
                    memory.casters.insert(known.casters.begin(), known.casters.end());
                    memory.healers.insert(known.healers.begin(), known.healers.end());
                }
            }

        std::vector<Unit*> enemies;
        for (Player* actor : actors)
        {
            std::list<Unit*> nearby;
            MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck check(actor, sPlayerbotAIConfig.sightDistance);
            MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(nearby, check);
            Cell::VisitAllObjects(static_cast<WorldObject const*>(actor), searcher, sPlayerbotAIConfig.sightDistance);
            for (Unit* enemy : nearby)
                if (Enemy(ai, enemy) && std::find(enemies.begin(), enemies.end(), enemy) == enemies.end())
                {
                    enemies.push_back(enemy);
                    ObservePriorityCastOf(enemy);
                    if (enemy->IsNonMeleeSpellCasted(true) && enemy->IsInterruptible())
                        memory.casters.insert(enemy->GetObjectGuid());
                    if (PossibleAttackTargetsValue::IsHealerCaster(enemy)) memory.healers.insert(enemy->GetObjectGuid());
                }
        }
        // Combat/native control state releases the reserve; no synthetic timeout
        // keeps a dead, controlled or departed enemy consuming an interrupter.
        for (auto it = memory.casters.begin(); it != memory.casters.end(); )
        {
            Unit* enemy = anchor->GetMap()->GetUnit(*it);
            if (!Enemy(ai, enemy)) it = memory.casters.erase(it);
            else ++it;
        }
        for (auto it = memory.healers.begin(); it != memory.healers.end(); )
        {
            Unit* enemy = anchor->GetMap()->GetUnit(*it);
            if (!Enemy(ai, enemy)) it = memory.healers.erase(it);
            else ++it;
        }
        for (Player* actor : actors)
            if (auto* other = dynamic_cast<EnemyCastingTargetValue*>(actor->GetPlayerbotAI()->GetAiObjectContext()
                ->GetValue<ObjectGuid>("enemy casting interruptible target"))) other->InterruptMemory() = memory;
        std::sort(enemies.begin(), enemies.end(), [&](Unit* a, Unit* b)
        {
            int32 const pa = PossibleAttackTargetsValue::PriorityRankOf(a), pb = PossibleAttackTargetsValue::PriorityRankOf(b);
            if (pa != pb) return pa > pb;
            float const da = anchor->GetDistance(a), db = anchor->GetDistance(b);
            return da != db ? da < db : a->GetObjectGuid() < b->GetObjectGuid();
        });

        struct Task { Unit* target; std::vector<Decision> choices; };
        std::vector<Task> healing, high, low;
        std::vector<bool> reserveActors(actors.size(), false);
        std::vector<bool> healReserveActors(actors.size(), false);
        for (Unit* enemy : enemies)
        {
            bool const due = encountertactics::InterruptWindowOpen(enemy) && encountertactics::InterruptAllowed(enemy)
                && !partycontrol::Pending(bot, bot, enemy, partycontrol::StopsCast);
            bool const protect = PossibleAttackTargetsValue::PriorityRankOf(enemy) >= 3
                && memory.casters.count(enemy->GetObjectGuid());
            bool const protectHeal = memory.healers.count(enemy->GetObjectGuid());
            if (!due && !protect && !protectHeal) continue;
            bool const chooseReserve = protect && std::find(reserveActors.begin(), reserveActors.end(), true) == reserveActors.end();
            bool const chooseHealReserve = protectHeal && std::find(healReserveActors.begin(), healReserveActors.end(), true) == healReserveActors.end();
            Task task{enemy, std::vector<Decision>(actors.size())};
            for (size_t actor = 0; actor < actors.size(); ++actor)
                for (char const* name : SpellNames(actors[actor]))
                {
                    uint32 const id = actors[actor]->GetPlayerbotAI()->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
                    if (std::string(name) == "arcane torrent")
                    {
                        SpellEntry const* info = sServerFacade.LookupSpellInfo(id);
                        float radius = 0;
                        if (info) for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
                            radius = std::max(radius, GetSpellRadius(sSpellRadiusStore.LookupEntry(info->EffectRadiusIndex[i])));
                        if (actors[actor]->GetDistance(enemy) > radius) continue;
                    }
                    // Enemies are ordered by priority. Preserve coverage of the
                    // highest eligible threat, not merely any high-rank enemy.
                    if ((chooseReserve || chooseHealReserve) && Ready(actors[actor], enemy, id, false))
                    {
                        if (chooseReserve) reserveActors[actor] = true;
                        if (chooseHealReserve) healReserveActors[actor] = true;
                    }
                    if (due && !task.choices[actor].spell && Ready(actors[actor], enemy, id, true))
                        task.choices[actor] = {enemy, id, name};
                }
            if (due) (PossibleAttackTargetsValue::IsHealerCaster(enemy) ? healing
                : PossibleAttackTargetsValue::PriorityRankOf(enemy) >= 3 ? high : low).push_back(task);
        }
        std::vector<AllocationTask> tasks;
        auto append = [&](Task const& task)
        {
            AllocationTask edges;
            for (size_t i = 0; i < actors.size(); ++i) if (task.choices[i].spell) edges.actors.push_back(i);
            tasks.push_back(edges);
        };
        for (auto const& task : healing) append(task);
        for (auto const& task : high) append(task);
        AllocationTask healReserve;
        for (size_t i = 0; i < actors.size(); ++i) if (healReserveActors[i]) healReserve.actors.push_back(i);
        tasks.push_back(healReserve);
        AllocationTask reserve;
        for (size_t i = 0; i < actors.size(); ++i) if (reserveActors[i]) reserve.actors.push_back(i);
        tasks.push_back(reserve);
        for (auto const& task : low) append(task);
        auto const owners = Allocate(tasks, actors.size());
        auto decision = [&](size_t task, Task const& data) -> Decision
        {
            int const actor = owners[task];
            return actor >= 0 && actors[actor] == bot ? data.choices[actor] : Decision{};
        };
        for (size_t i = 0; i < healing.size(); ++i)
            if (Decision d = decision(i, healing[i]); d.spell) return d;
        for (size_t i = 0; i < high.size(); ++i)
            if (Decision d = decision(healing.size() + i, high[i]); d.spell) return d;
        for (size_t i = 0; i < low.size(); ++i)
            if (Decision d = decision(healing.size() + high.size() + 2 + i, low[i]); d.spell) return d;
        return {};
    }
} }
