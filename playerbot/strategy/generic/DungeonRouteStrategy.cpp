
#include "playerbot/playerbot.h"
#include "playerbot/DungeonRoute.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"
#include "DungeonRouteStrategy.h"
#include "playerbot/strategy/TankSplit.h"

using namespace ai;

// [2026-10-25 站长口径] 行为全部落到**策略 + 优先级**上（数字越大越先执行）：
//   战斗：坦克救场 100 > 怪没聚齐/仇恨不够 DPS 停手 95 > 抓 OT 90 > 站位 50 > 群拉 45
//   非战斗：开怪 40 > 走位 30
void DungeonRouteStrategy::InitNonCombatTriggers(std::list<TriggerNode*>& triggers)
{
    // 到位 ⇒ 起手开怪
    triggers.push_back(new TriggerNode(
        "dungeon route pull",
        NextAction::array(0, new NextAction("dungeon route pull", 40.0f), NULL)));

    // 朝下一段（stage/boss 的 mmap 路径）走
    triggers.push_back(new TriggerNode(
        "dungeon route move",
        NextAction::array(0, new NextAction("dungeon route move", 30.0f), NULL)));
}


void DungeonRouteStrategy::InitCombatTriggers(std::list<TriggerNode*>& triggers)
{
    // ① 坦克是队伍核心：任意队友被敌对怪攻击 ⇒ 立刻救场（不管有没有目标/正在打谁/在走哪条路）
    triggers.push_back(new TriggerNode(
        "dungeon tank engage",
        NextAction::array(0, new NextAction("dungeon tank engage", 100.0f), NULL)));

    // ② 怪必须聚到一起才能开始打：坦克仇恨不够（含 0）或还有怪没聚到 5 码内 ⇒ DPS/法系停手
    triggers.push_back(new TriggerNode(
        "dungeon dps hold fire",
        NextAction::array(0, new NextAction("dungeon dps hold fire", 95.0f), NULL)));

    // ②.5 控制模式：有 CC 的职业控一只高威胁怪（每人一只、不重复，排除 priority 5）
    //   必须**高于**停手门（95）：否则停手先把这一 tick 吃掉，永远轮不到控。
    triggers.push_back(new TriggerNode(
        "dungeon cc cast",
        NextAction::array(0, new NextAction("dungeon cc cast", 97.0f), NULL)));

    // ③ 抓 OT（威胁差额最大的那只 ⇒ 嘲讽）
    triggers.push_back(new TriggerNode(
        "dungeon tank ot",
        NextAction::array(0, new NextAction("dungeon tank taunt", 90.0f), NULL)));

    // ④ 站位安全（别踩未进战斗怪的仇恨圈）
    triggers.push_back(new TriggerNode(
        "dungeon tank reposition",
        NextAction::array(0, new NextAction("dungeon tank reposition", 50.0f), NULL)));

    // ⑤ 群拉：>=3 只未被控制的怪在战斗 ⇒ 复用 aoe 策略
    //   [2026-10-25 站长口径] 群拉（群体仇恨）**不占走位**：瞬发技能，放完下一 tick 继续移动。
    //   优先级提到 85（救场 100 > 停手/控制 95~97 > 群拉 85 > 站位 50 > 推进 30）。
    triggers.push_back(new TriggerNode(
        "dungeon tank aoe",
        NextAction::array(0, new NextAction("dungeon tank aoe", 85.0f), NULL)));

    // ⑥ 低蓝过渡（不能让治疗/坦克停手）
    triggers.push_back(new TriggerNode(
        "low mana",
        NextAction::array(0, new NextAction("dungeon mana sustain", 40.0f), NULL)));
}

// Both gauntlets share the pressure checks and short-step movement.
using namespace dungeonroute;

bool dungeonroute::ZulAmanGauntletActive(Player* bot)
{
    return akilzon::GauntletActive(bot);
}

namespace
{
    Player* FrontTank(Player* bot)
    {
        Player* front = nullptr;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->IsAlive() || !member->IsInWorld() || !member->IsInMap(bot)
                || !PlayerbotAI::IsTank(member)) continue;
            bool const paladin = member->getClass() == CLASS_PALADIN;
            bool const incumbentPaladin = front && front->getClass() == CLASS_PALADIN;
            if (!front || (paladin && !incumbentPaladin)
                || (paladin == incumbentPaladin && member->GetGUIDLow() < front->GetGUIDLow()))
                front = member;
        }
        return front;
    }

    bool PickUpGauntletEnemy(PlayerbotAI* ai, Creature* enemy)
    {
        Player* bot = ai->GetBot();
        Unit* target = enemy;
        uint32 spell = 0;
        switch (bot->getClass())
        {
            case CLASS_WARRIOR: spell = 355; break;
            case CLASS_DRUID: spell = 6795; break;
            case CLASS_PALADIN: spell = 31789; target = enemy->GetVictim(); break;
            default: return false;
        }
        if (target && sServerFacade.IsSpellReady(bot, spell) && ai->CanCastSpell(spell, target, 0)
            && ai->CastSpell(spell, target))
            return true;
        if (bot->GetVictim() == enemy || !bot->CanReachWithMeleeAttack(enemy))
            return false;
        if (!bot->Attack(enemy, true)) return false;
        ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Set(enemy->GetObjectGuid());
        return true;
    }
}

bool DungeonRouteStrategy::TickGauntletMovement(PlayerbotAI* ai)
{
    Player* bot = ai ? ai->GetBot() : nullptr;
    if (!bot || !bot->IsInWorld() || (bot->GetMapId() != 540 && bot->GetMapId() != 568)) return false;
    bool const zulAman = bot->GetMapId() == 568;
    bool const tank = PlayerbotAI::IsTank(bot);
    if (!zulAman && !tank) return false;
    auto& state = StateOf(bot);
    auto& motion = *bot->GetMotionMaster();
    auto release = [&]()
    {
        if (state.gauntletOwnsMovement) motion.StopOwnedBotMovement(MovementOwner::Opening);
        state.gauntletOwnsMovement = false;
    };
    if (zulAman)
    {
        // ZA's staged combat slots own movement above ordinary chase/assist.
        // Do not run the older Opening push/hold loop alongside that planner.
        release();
        return false;
    }
    Group* group = bot->GetGroup();
    if (!group || !bot->IsAlive() || bot->IsBeingTeleported() || !GauntletActive(bot)
        || !ai->HasStrategy("dungeon route", ::BotState::BOT_STATE_COMBAT))
    {
        release();
        return false;
    }

    Player* front = zulAman ? FrontTank(bot) : bot;
    if (!front || (!zulAman && !ShouldDrive(ai)))
    {
        release();
        return false;
    }

    Target destination;
    Creature* tempest = nullptr;
    if (zulAman)
    {
        // There is another Tempest spawn near Malacrass. The native gauntlet
        // registers only the Tempest above Z 50.
        CreatureData const* spawn = nullptr;
        uint32 spawnGuid = 0;
        for (auto const& [guid, entry] : RosterOf(568).byGuid)
            if (entry.data && entry.data->id == NPC_TEMPEST && entry.data->posZ > 50.0f
                && (!spawn || guid < spawnGuid))
            {
                spawn = entry.data;
                spawnGuid = guid;
            }
        if (!spawn)
        {
            release();
            return false;
        }
        tempest = bot->GetMap()->GetCreature(spawnGuid);
        if (tempest && (!tempest->IsAlive() || tempest->IsInCombat()))
        {
            release();
            return false;
        }
        destination.px = tempest ? tempest->GetPositionX() : spawn->posX;
        destination.py = tempest ? tempest->GetPositionY() : spawn->posY;
        destination.pz = tempest ? tempest->GetPositionZ() : spawn->posZ;
    }
    else
    {
        auto const* route = GetMapRoute(540);
        if (!route || !StageTarget(bot, bot->GetMap(), *route, state, destination) || !destination.gauntlet)
        {
            release();
            return false;
        }
    }

    Player* rear = nullptr;
    bool regroup = false;
    std::vector<Player*> members;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (!member || !member->IsInWorld() || !member->IsAlive() || !member->IsInMap(bot))
        {
            regroup = true;
            continue;
        }
        members.push_back(member);
        if (front->GetDistance(member) > 35.0f) regroup = true;
        if (zulAman && member != front && PlayerbotAI::IsTank(member)
            && (!rear || member->GetGUIDLow() < rear->GetGUIDLow()))
            rear = member;
    }

    std::set<Creature*> engaged;
    auto addEnemy = [&](Unit* unit)
    {
        auto* enemy = dynamic_cast<Creature*>(unit);
        if (enemy && enemy != tempest && enemy->IsInMap(bot) && SessionCanFight(bot, enemy))
            engaged.insert(enemy);
    };
    auto inspect = [&](Unit* unit)
    {
        for (Unit* attacker : unit->getAttackers()) addEnemy(attacker);
        for (HostileReference* ref = unit->getHostileRefManager().getFirst(); ref; ref = ref->next())
            if (ref->getSource()) addEnemy(ref->getSource()->getOwner());
    };
    for (Player* member : members)
    {
        inspect(member);
        if (Pet* pet = member->GetPet()) inspect(pet);
    }

    bool priority = false;
    bool pickup = false;
    size_t elites = 0;
    Creature* recovery = nullptr;
    float recoveryDistance = std::numeric_limits<float>::max();
    float stepX = destination.px, stepY = destination.py;
    if (zulAman && tank)
    {
        PathFinder route(front);
        if (route.calculate(destination.px, destination.py, destination.pz))
            for (auto const& point : route.getPath())
                if (std::hypot(point.x - front->GetPositionX(), point.y - front->GetPositionY()) >= 3.0f)
                {
                    stepX = point.x;
                    stepY = point.y;
                    break;
                }
    }
    for (Creature* enemy : engaged)
    {
        priority |= PossibleAttackTargetsValue::PriorityRankOf(enemy) == 5;
        elites += enemy->IsElite();
        if (enemy->IsCrowdControlled()) continue;
        Unit* victim = enemy->GetVictim();
        auto* owner = dynamic_cast<Player*>(victim);
        if (owner && std::find(members.begin(), members.end(), owner) != members.end()
            && PlayerbotAI::IsTank(owner)
            && (zulAman ? tanksplit::HasSecuredMob(*enemy, *owner, tanksplit::ThreatLead(*enemy, *owner))
                : enemy->getThreatManager().getThreat(owner) > 0.0f))
            continue;
        pickup = true;
        if (!zulAman || !tank) continue;
        float const fx = front->GetPositionX(), fy = front->GetPositionY();
        bool const behind = (enemy->GetPositionX() - fx) * (stepX - fx)
            + (enemy->GetPositionY() - fy) * (stepY - fy) < 0.0f;
        Player* assigned = behind && rear ? rear : front;
        float const distance = bot->GetDistance(enemy);
        if (assigned == bot && distance < recoveryDistance)
        {
            recovery = enemy;
            recoveryDistance = distance;
        }
    }

    // ZA pickups belong to the tank FSM; movement must not repeatedly spend
    // its ticks on taunts instead of the actual threat rotation.
    if (!zulAman && recovery && PickUpGauntletEnemy(ai, recovery))
    {
        release();
        return true;
    }

    if (bot != front)
    {
        // Regroup toward the advancing tank while keeping each bot's combat rotation live.
        if (bot->GetDistance(front) < 18.0f || !ai->CanMove() || bot->IsNonMeleeSpellCasted(false))
        {
            release();
            return false;
        }
        destination.px = front->GetPositionX();
        destination.py = front->GetPositionY();
        destination.pz = front->GetPositionZ();
    }
    else
    {
        char const* reason = pickup ? "pickup-or-ot" : regroup ? "regroup" : priority ? "priority-5"
            : (elites > 3 || engaged.size() > 5) ? "crowd-cap" : "advance";
        uint32 const now = WorldTimer::getMSTime();
        if (state.gauntletReason != reason || WorldTimer::getMSTimeDiff(state.gauntletLogAt, now) >= 5000)
        {
            sLog.outError("[GAUNTLET] map=%u bot=%u reason=%s elite=%zu total=%zu prio5=%u",
                bot->GetMapId(), bot->GetGUIDLow(), reason, elites, engaged.size(), uint32(priority));
            state.gauntletReason = reason;
            state.gauntletLogAt = now;
        }
        if (pickup || regroup || priority || elites > 3 || engaged.size() > 5
            || !ai->CanMove() || bot->IsNonMeleeSpellCasted(false))
        {
            release();
            return true;
        }
    }

    MotionMaster::MovementScope scope(motion, MovementOwner::Opening);
    if (!motion.ReserveBotMovement(MovementOwner::Opening)) return true;
    state.gauntletOwnsMovement = true;
    if (!motion.OwnsBotMovement(MovementOwner::Opening) || !bot->IsMoving())
        PathMoveTo(bot, destination.px, destination.py, destination.pz, 8.0f, "gauntlet");
    return true;
}
