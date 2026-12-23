
#include "playerbot/playerbot.h"
#include "UseMeetingStoneAction.h"
#include "playerbot/PartySupply.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/BotSummonRevive.h"
#include "playerbot/strategy/actions/ChatShortcutActions.h"

#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"

#include "playerbot/strategy/values/PositionValue.h"
#include "Entities/Transports.h"
#include "AI/ScriptDevAI/include/sc_instance.h"
#include "AI/ScriptDevAI/scripts/eastern_kingdoms/zulaman/zulaman.h"

#include <mutex>
#include <string>
#include <unordered_map>

using namespace MaNGOS;

namespace
{
    constexpr uint32 MEETING_STONE_PORTAL_ENTRY = 179944;
    constexpr uint32 ZUL_AMAN_MAP = 568;

    void PrepareSummon(Player* player, ObjectGuid requesterGuid)
    {
        using namespace ai;
        if (!player || player->isRealPlayer()) return;
        player->CombatStopWithPets(true);
        if (player->IsTaxiFlying())
            player->TaxiFlightInterrupt();
        if (PlayerbotAI* botAi = player->GetPlayerbotAI())
        {
            botAi->Reset(true);
            botAi->CancelPlayerPullFollow();
            if (Player* requester = sObjectAccessor.FindPlayer(requesterGuid))
            {
                FollowChatShortcutAction follow(botAi);
                Event event("follow", "", requester);
                follow.Execute(event);
                // A summon explicitly follows its sender, including a GM outside
                // the group. Ordinary follow/reset commands clear this override.
                botAi->GetAiObjectContext()->GetValue<GuidPosition>("summon follow target")->Set(GuidPosition(requester));
                botAi->GetAiObjectContext()->GetValue<ObjectGuid>("follow target")->Reset();
            }
        }
        if (player->getClass() == CLASS_SHAMAN)
            player->UnsummonAllTotems();
    }

    // [2026-11-07] summon 静默失败诊断（站长报：对机器人喊 summon，有时它原地不动、也不回话）。
    //   云端 `AiPlayerbot.NonGmFreeSummon = 1` ⇒ 走 Execute() 的第一分支，**成功/失败都不说话**，
    //   所以"不回话"本身不能区分原因，只能在动作层留痕：
    //     · 日志里有 [SUMMON] … reason=<原因> ⇒ 命令到了动作层，是传送流程被这里挡下；
    //     · 一条 [SUMMON] 都没有           ⇒ 命令根本没到动作层（被命令闸门/不在队伍/机器人不 tick 挡掉）。
    //   同一 bot 同一原因 6 秒一条，原因变了立刻打（`TellPlayerNoFacing` 的 repeatDelay 也是 5 秒口径）。
    //   只记本文件里所有"返回 false 且不通知玩家"的出口，不改任何判断。
    void SummonDiag(Player* bot, Player* requester, char const* phase, char const* reason)
    {
        if (!bot)
            return;

        uint32 const nowRaw = WorldTimer::getMSTime();
        uint32 const now = nowRaw ? nowRaw : 1;
        // 按 (bot, phase, reason) 分别节流：「命令到达」与「失败原因」交替出现时不会互相把节流重置掉。
        std::string const key = std::to_string(bot->GetGUIDLow()) + ":" + phase + ":" + reason;
        static std::mutex s_mtx;
        static std::unordered_map<std::string, uint32> s_last;
        {
            std::lock_guard<std::mutex> lock(s_mtx);
            uint32& last = s_last[key];
            if (last && WorldTimer::getMSTimeDiff(last, now) < 6000)
                return;
            last = now;
        }

        sLog.outError("[SUMMON] bot=%s guid=%u req=%s reqmap=%u reqinst=%u botmap=%u botinst=%u "
                      "botdead=%d botcombat=%d bottele=%d reqtele=%d phase=%s reason=%s",
            bot->GetName(), bot->GetGUIDLow(),
            requester ? requester->GetName() : "-",
            requester ? requester->GetMapId() : 0, requester ? requester->GetInstanceId() : 0,
            bot->GetMapId(), bot->GetInstanceId(),
            bot->IsAlive() ? 0 : 1, bot->IsInCombat() ? 1 : 0, bot->IsBeingTeleported() ? 1 : 0,
            requester && requester->IsBeingTeleported() ? 1 : 0, phase, reason);
    }
}

bool UseMeetingStoneAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    if (!requester)
        return false;

    WorldPacket p(event.getPacket());
    p.rpos(0);
    ObjectGuid guid;
    p >> guid;

	if (requester->GetSelectionGuid() && requester->GetSelectionGuid() != bot->GetObjectGuid())
		return false;

	if (!requester->GetSelectionGuid() && requester->GetGroup() != bot->GetGroup())
		return false;

    if (requester->IsBeingTeleported())
        return false;

    if (sServerFacade.IsInCombat(bot))
    {
        ai->TellPlayerNoFacing(requester, BOT_TEXT("I am in combat"));
        return false;
    }

    Map* map = requester->GetMap();
    if (!map)
        return false;

    GameObject *gameObject = map->GetGameObject(guid);
    if (!gameObject)
        return false;

    const GameObjectInfo* goInfo = gameObject->GetGOInfo();
    if (!goInfo || goInfo->type != GAMEOBJECT_TYPE_SUMMONING_RITUAL || gameObject->GetEntry() != MEETING_STONE_PORTAL_ENTRY)
        return false;

    return Teleport(requester, requester, bot);
}

class AnyGameObjectInObjectRangeCheck
{
public:
    AnyGameObjectInObjectRangeCheck(WorldObject const* obj, float range) : i_obj(obj), i_range(range) {}
    WorldObject const& GetFocusObject() const { return *i_obj; }
    bool operator()(GameObject* u)
    {
        if (u && i_obj->IsWithinDistInMap(u, i_range) && sServerFacade.isSpawned(u) && u->GetGOInfo())
            return true;

        return false;
    }

private:
    WorldObject const* i_obj;
    float i_range;
};

namespace
{
    // 集合石召唤门（客户端名称就是“集合石召唤门”），由集合石使用技能 23598 动态生成。
    // 它不是普通可交互物：核心只接受“同一队伍、且发起者仍在引导”的第二个参与者。
    uint32 const MEETING_STONE_SUMMON_SPELL = 23598;
    float const PORTAL_HELPER_DISTANCE_EPSILON = 0.05f;

    Player* GetPortalOwnerPlayer(GameObject* go)
    {
        if (!go)
            return nullptr;

        Unit* owner = go->GetOwner();
        return (owner && owner->GetTypeId() == TYPEID_PLAYER) ? static_cast<Player*>(owner) : nullptr;
    }

    bool IsUsableMeetingStonePortal(Player* bot, GameObject* go)
    {
        if (!bot || !go)
            return false;

        if (go->GetGoType() != GAMEOBJECT_TYPE_SUMMONING_RITUAL || go->GetEntry() != MEETING_STONE_PORTAL_ENTRY)
            return false;

        if (!sServerFacade.isSpawned(go) || go->GetLootState() == GO_JUST_DEACTIVATED)
            return false;

        Player* owner = GetPortalOwnerPlayer(go);
        if (!owner || owner == bot || !bot->IsInGroup(owner))
            return false;

        // 与核心 GameObject::Use() 的 type 18 判定一致：发起者不再引导时点门无效。
        return owner->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr;
    }

    float PortalDistance(Player* bot, GameObject* go)
    {
        float x, y, z;
        go->GetPosition(x, y, z);
        return bot->GetDistance(x, y, z, DIST_CALC_NONE);
    }

    // 先找本队里正在引导 23598 的人：没有就说明当前没有任何集合石仪式，
    // 不必去扫格子找门（这个 Trigger 对所有机器人的 default 策略都生效）。
    Player* FindMeetingStoneChanneler(Player* bot)
    {
        Group* group = bot ? bot->GetGroup() : nullptr;
        if (!group)
            return nullptr;

        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot)
                continue;

            if (!member->IsInWorld() || member->GetMap() != bot->GetMap())
                continue;

            Spell* channel = member->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            if (channel && channel->m_spellInfo && channel->m_spellInfo->Id == MEETING_STONE_SUMMON_SPELL)
                return member;
        }
        return nullptr;
    }

    // 用已缓存的“最近游戏物体”值来搜，避免每只机器人每个 tick 都扫一遍格子。
    GameObject* FindUsableMeetingStonePortal(PlayerbotAI* ai)
    {
        Player* bot = ai ? ai->GetBot() : nullptr;
        if (!bot || !bot->IsInWorld() || !bot->GetMap())
            return nullptr;

        std::list<ObjectGuid> portals = AiValue2Or<std::list<ObjectGuid>>(
            ai->GetAiObjectContext(), "nearest game objects no los", std::to_string(MEETING_STONE_PORTAL_ENTRY));

        GameObject* best = nullptr;
        float bestDistance = 0.0f;
        for (std::list<ObjectGuid>::const_iterator it = portals.begin(); it != portals.end(); ++it)
        {
            GameObject* go = bot->GetMap()->GetGameObject(*it);
            if (!IsUsableMeetingStonePortal(bot, go))
                continue;

            float distance = PortalDistance(bot, go);
            if (!best || distance < bestDistance)
            {
                best = go;
                bestDistance = distance;
            }
        }
        return best;
    }

    // 站在 stay 点、又够不着门的机器人不算可用帮点者，否则会一直占着“最近”的位置
    // 却永远不动，其它机器人只能看着。
    bool CanActOnMeetingStonePortal(Player* player, GameObject* portal)
    {
        if (!player || !player->IsAlive() || player->IsInCombat() || player->IsBeingTeleported())
            return false;

        if (player->IsWithinDistInMap(portal, INTERACTION_DISTANCE))
            return true;

        PlayerbotAI* ai = player->GetPlayerbotAI();
        return ai && !ai->HasStrategy("stay", ai->GetState());
    }

    // 同一个门只让最近的一只机器人去点，避免整队扑到门口；平局按 GUID 决定，
    // 因为每只机器人用同一套判据，结果一致。
    bool IsNearestPortalHelper(Player* bot, GameObject* portal)
    {
        Group* group = bot->GetGroup();
        if (!group || !CanActOnMeetingStonePortal(bot, portal))
            return false;

        float const myDistance = PortalDistance(bot, portal);
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot)
                continue;

            // 真人自己会点，不需要机器人替他；只在本队机器人之间挑最近的。
            if (!member->GetPlayerbotAI() || member->GetPlayerbotAI()->IsRealPlayer())
                continue;

            if (!member->IsInWorld() || member->GetMap() != bot->GetMap())
                continue;

            if (!CanActOnMeetingStonePortal(member, portal))
                continue;

            if (!member->IsWithinDistInMap(portal, sPlayerbotAIConfig.sightDistance))
                continue;

            float const distance = PortalDistance(member, portal);
            if (distance < myDistance - PORTAL_HELPER_DISTANCE_EPSILON)
                return false;

            bool const sameDistance = distance <= myDistance + PORTAL_HELPER_DISTANCE_EPSILON &&
                distance >= myDistance - PORTAL_HELPER_DISTANCE_EPSILON;
            if (sameDistance && member->GetObjectGuid() < bot->GetObjectGuid())
                return false;
        }
        return true;
    }

    bool CanHelpRitual(Player* bot, GameObject* ritual)
    {
        if (ritual->GetEntry() == ai::partysupply::SoulPortal
            && (!ai::partysupply::Available(bot) || bot->HasGCD(nullptr))) return false;
        return bot->GetPlayerbotAI() && !bot->GetPlayerbotAI()->IsRealPlayer()
            && bot->IsInWorld() && bot->IsAlive() && !bot->IsInCombat() && !bot->IsBeingTeleported()
            && bot->IsInMap(ritual) && !bot->IsNonMeleeSpellCasted(false, false, true)
            && !ritual->HasUniqueUser(bot->GetObjectGuid()) && ritual->CanUseNow(bot)
            && bot->IsWithinDistInMap(ritual, sPlayerbotAIConfig.sightDistance)
            && (ritual->IsAtInteractDistance(bot)
                || (!bot->GetPlayerbotAI()->HasStrategy("stay", bot->GetPlayerbotAI()->GetState())
                    && bot->GetPlayerbotAI()->CanMove()));
    }

    bool IsRitualHelper(Player* bot, GameObject* ritual)
    {
        if (!ritual || ritual->GetGoType() != GAMEOBJECT_TYPE_SUMMONING_RITUAL || !ritual->IsSpawned()
            || ritual->GetLootState() == GO_JUST_DEACTIVATED
            || ritual->HasFlag(GAMEOBJECT_FLAGS, GO_FLAG_NO_INTERACT | GO_FLAG_IN_USE)) return false;
        uint32 const participants = ritual->GetGOInfo()->summoningRitual.reqParticipants;
        if (ritual->GetUniqueUseCount() >= participants || !CanHelpRitual(bot, ritual)) return false;

        uint32 const remaining = participants - ritual->GetUniqueUseCount();
        float const distance = PortalDistance(bot, ritual);
        uint32 ahead = 0;
        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
            if (Player* member = ref->getSource(); member && member != bot && CanHelpRitual(member, ritual))
            {
                float const otherDistance = PortalDistance(member, ritual);
                if ((otherDistance < distance || (otherDistance == distance && member->GetObjectGuid() < bot->GetObjectGuid()))
                    && ++ahead >= remaining) return false;
            }
        return true;
    }

    GameObject* FindPlayerRitual(PlayerbotAI* ai)
    {
        Player* bot = ai->GetBot();
        if (!bot->IsInWorld() || !bot->GetGroup()) return nullptr;

        for (GroupReference* ref = bot->GetGroup()->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || !member->isRealPlayer() || !member->IsInWorld() || !member->IsInMap(bot)
                || member->IsBeingTeleported()) continue;
            if (Spell* channel = member->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
            {
                GameObject* ritual = member->GetGameObject(channel->m_spellInfo->Id);
                if (ritual && ritual->GetEntry() != MEETING_STONE_PORTAL_ENTRY
                    && ritual->GetEntry() != ai::partysupply::SoulPortal
                    && ritual->GetOwnerGuid() == member->GetObjectGuid() && IsRitualHelper(bot, ritual)) return ritual;
            }
        }
        if (bot->GetMapId() != ZUL_AMAN_MAP) return nullptr;

        auto const nearby = AiValue2Or<std::list<ObjectGuid>>(ai->GetAiObjectContext(),
            "nearest game objects no los", std::to_string(GO_STRANGE_GONG));
        for (ObjectGuid const& guid : nearby)
            if (GameObject* gong = bot->GetMap()->GetGameObject(guid))
                if (Player* starter = bot->GetMap()->GetPlayer(gong->GetFirstUserGuid()); starter && starter->isRealPlayer()
                    && starter->IsAlive() && gong->IsAtInteractDistance(starter) && bot->IsInGroup(starter)
                    && IsRitualHelper(bot, gong)) return gong;
        return nullptr;
    }
}

bool ai::partysupply::IsSoulPortalHelper(Player* bot, GameObject* portal)
{
    return IsRitualHelper(bot, portal);
}

bool MeetingStonePortalTrigger::IsActive()
{
    if (!bot || !bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported())
        return false;

    if (FindMeetingStoneChanneler(bot))
        if (GameObject* portal = FindUsableMeetingStonePortal(ai); portal && IsNearestPortalHelper(bot, portal))
            return true;
    return FindPlayerRitual(ai) != nullptr;
}

bool UseMeetingStonePortalAction::isUseful()
{
    return bot && bot->IsAlive() && !bot->IsInCombat() && !bot->IsBeingTeleported();
}

bool UseMeetingStonePortalAction::Execute(Event& /*event*/)
{
    GameObject* portal = FindMeetingStoneChanneler(bot) ? FindUsableMeetingStonePortal(ai) : nullptr;
    if (!portal || !IsNearestPortalHelper(bot, portal)) portal = FindPlayerRitual(ai);
    if (!portal)
        return false;

    if (!portal->IsAtInteractDistance(bot))
    {
        // stay 点的机器人不为了点门离开原位；够得着时仍然可以帮点。
        if (ai->HasStrategy("stay", ai->GetState()))
            return false;

        return MoveNear(portal, 3.0f);
    }

    ai->StopMoving();
    std::unique_ptr<WorldPacket> packet(new WorldPacket(CMSG_GAMEOBJ_USE));
    *packet << portal->GetObjectGuid();
    bot->GetSession()->QueuePacket(std::move(packet));

    // 与其它召唤路径同一套诊断口径：日志里能看到“机器人确实把门点了”。
    SummonDiag(bot, GetPortalOwnerPlayer(portal), "portal", "clicked");

    // 门被点掉后 Trigger 会自然失效；这条 duration 防止同一 tick 重复排队。
    SetDuration(2000);
    return true;
}

bool SummonAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    if (!requester)
    {
        SummonDiag(bot, nullptr, "execute", "no-requester");
        return false;
    }

    // 命令真的到动作层了：这条在"玩家喊了 summon 但什么也没发生"时是分水岭 ——
    //   有它 = 传送流程失败（下面会跟着一条 reason）；没它 = 命令根本没送到（闸门/队伍/tick）。
    SummonDiag(bot, requester, "execute", "arrived");

    // Repair on every summon command, not just when the bot AI is created.
    // Keep item/stat updates on the bot's owner thread; never repair the requester.
    ObjectGuid const requesterGuid = requester->GetObjectGuid();
    ai->RunOnOwningThread(bot, [requesterGuid](Player* p)
    {
        PrepareSummon(p, requesterGuid);
        if (!p->isRealPlayer())
        {
            p->DurabilityRepairAll(false, 1.0f, false);
            if (PlayerbotAI* botAi = p->GetPlayerbotAI())
                botAi->GetAiObjectContext()->GetValue<uint8>("durability inventory")->Reset();
        }
    });

    if (requester->IsBeingTeleported())
    {
        SummonDiag(bot, requester, "execute", "requester-teleporting");
        return false;
    }

    if (requester->GetSession()->GetSecurity() > SEC_PLAYER || sPlayerbotAIConfig.nonGmFreeSummon)
        return Teleport(requester, requester, bot);

    if(bot->GetMapId() == requester->GetMapId() && !WorldPosition(bot).canPathTo(requester, bot) && bot->GetDistance(requester) < sPlayerbotAIConfig.sightDistance) //We can't walk to requester so fine to short-range teleport.
        return Teleport(requester, requester, bot);

    if (bot->IsTaxiFlying())
    {
        SummonDiag(bot, requester, "execute", "bot-taxi");
        return false;
    }

    if (SummonUsingGos(requester, requester, bot) || SummonUsingNpcs(requester, requester, bot))
    {
        ai->TellPlayerNoFacing(requester, BOT_TEXT("hello"));
        return true;
    }

    if (SummonUsingGos(requester, bot, requester) || SummonUsingNpcs(requester, bot, requester))
    {
        ai->TellPlayerNoFacing(requester, BOT_TEXT("Welcome!"));
        return true;
    }

    SummonDiag(bot, requester, "execute", "no-meeting-stone-and-no-innkeeper");
    return false;
}

bool SummonAction::SummonUsingGos(Player* requester, Player *summoner, Player *player)
{
    std::list<GameObject*> targets;
    AnyGameObjectInObjectRangeCheck u_check(summoner, sPlayerbotAIConfig.sightDistance);
    GameObjectListSearcher<AnyGameObjectInObjectRangeCheck> searcher(targets, u_check);
    Cell::VisitAllObjects((const WorldObject*)summoner, searcher, sPlayerbotAIConfig.sightDistance);

    for(std::list<GameObject*>::iterator tIter = targets.begin(); tIter != targets.end(); ++tIter)
    {
        GameObject* go = *tIter;
        if (go && sServerFacade.isSpawned(go) && go->GetGoType() == GAMEOBJECT_TYPE_MEETINGSTONE)
            return Teleport(requester, summoner, player);
    }

    ai->TellPlayerNoFacing(requester, summoner == bot ? BOT_TEXT("There is no meeting stone nearby") : BOT_TEXT("There is no meeting stone near you"));
    return false;
}

bool SummonAction::SummonUsingNpcs(Player* requester, Player *summoner, Player *player)
{
    if (!sPlayerbotAIConfig.summonAtInnkeepersEnabled)
        return false;

    std::list<Unit*> targets;
    AnyUnitInObjectRangeCheck u_check(summoner, sPlayerbotAIConfig.sightDistance);
    UnitListSearcher<AnyUnitInObjectRangeCheck> searcher(targets, u_check);
    Cell::VisitAllObjects(summoner, searcher, sPlayerbotAIConfig.sightDistance);
    for(std::list<Unit*>::iterator tIter = targets.begin(); tIter != targets.end(); ++tIter)
    {
        Unit* unit = *tIter;
        if (unit && unit->HasFlag(UNIT_NPC_FLAGS, UNIT_NPC_FLAG_INNKEEPER))
        {
            if (!player->HasItemCount(6948, 1, false))
            {
                ai->TellPlayerNoFacing(requester, player == bot ? BOT_TEXT("I have no hearthstone") : BOT_TEXT("You have no hearthstone"));
                return false;
            }

            if (!sServerFacade.IsSpellReady(player, 8690))
            {
                ai->TellPlayerNoFacing(requester, player == bot ? BOT_TEXT("My hearthstone is not ready") : BOT_TEXT("Your hearthstone is not ready"));
                return false;
            }

            // Trigger cooldown
            SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(8690);
            if (!spellInfo)
                return false;
            Spell spell(player, spellInfo,
#ifdef MANGOS
                    0
#endif
#ifdef CMANGOS
                    TRIGGERED_OLD_TRIGGERED
#endif
                    );
            spell.SendSpellCooldown();

            return Teleport(requester, summoner, player);
        }
    }

    ai->TellPlayerNoFacing(requester, summoner == bot ? BOT_TEXT("There are no innkeepers nearby") : BOT_TEXT("There are no innkeepers near you"));
    return false;
}

bool SummonAction::Teleport(Player* requester, Player *summoner, Player *player)
{
    if (!summoner->IsBeingTeleported() && !player->IsBeingTeleported() && summoner != player)
    {
        float followAngle = GetFollowAngle();
        for (double angle = followAngle - M_PI; angle <= followAngle + M_PI; angle += M_PI / 4)
        {
            uint32 mapId = summoner->GetMapId();
            float x = summoner->GetPositionX() + cos(angle) * ai->GetRange("follow");
            float y = summoner->GetPositionY() + sin(angle) * ai->GetRange("follow");
            float z = summoner->GetPositionZ();
            summoner->UpdateGroundPositionZ(x, y, z);

            if (!summoner->IsWithinLOS(x, y, z + player->GetCollisionHeight(), true))
            {
                x = summoner->GetPositionX();
                y = summoner->GetPositionY();
                z = summoner->GetPositionZ();
            }

            if (summoner->IsWithinLOS(x, y, z + player->GetCollisionHeight(), true))
            {
                ObjectGuid summonerGuid = summoner->GetObjectGuid();
                bool moveOnTransport = (summoner->GetTransport() != nullptr);
                if (sServerFacade.UnitIsDead(player))
                {
                    if (!ai::summonrevive::CanRevive(summoner, player))
                    {
                        SummonDiag(bot, requester, "teleport", "resurrect-blocked-state");
                        return false;
                    }
                    // Cross-map ghosts are deliberately permitted. Resolve and
                    // recheck on the target owner before creating a tagged request.
                    ai->RunOnOwningThread(player, [mapId, x, y, z, summonerGuid](Player* p)
                    {
                        Player* source = sObjectAccessor.FindPlayer(summonerGuid);
                        if (!PlayerbotAI::SendResurrectRequest(source, p, mapId, x, y, z))
                        {
                            SummonDiag(p, source, "request", "resurrect-blocked-or-pending");
                            return;
                        }
                        // Summon already runs on the target's owner thread. A
                        // dead bot does not need to wait for its event engine.
                        if (p->GetPlayerbotAI() && !p->isRealPlayer())
                            p->ResurrectUsingRequestDataInit();
                    });
                    SummonDiag(bot, requester, "teleport", "queued-resurrect-request");
                    if (ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT))
                        SET_AI_VALUE2(PositionEntry, "pos", "stay", PositionEntry(x, y, z, mapId));
                    if (ai->HasStrategy("guard", BotState::BOT_STATE_NON_COMBAT))
                        SET_AI_VALUE2(PositionEntry, "pos", "guard", PositionEntry(x, y, z, mapId));
                    return true;
                }

                // Real clients accept a request; a bot command moves on its owner
                // now, without a second AI tick or combat-sensitive response packet.
                bool const botTarget = player->GetPlayerbotAI() && !player->GetPlayerbotAI()->IsRealPlayer();
                bool handled = !botTarget && !moveOnTransport
                    && PlayerbotAI::SendSummonRequest(summoner, player, mapId, x, y, z);

                if (!handled)
                {
                    // 正常请求发不出去（目标死亡/战斗中/无 session）或召唤者站在载具上 ⇒ 直传兜底。
                    SummonDiag(bot, requester, "teleport", "direct-teleport");
                    ai->RunOnOwningThread(player, [mapId, x, y, z, moveOnTransport, summonerGuid](Player* p)
                    {
                        if (!p->IsAlive()) return;

                        if (p->IsTaxiFlying())
                        {
                            p->TaxiFlightInterrupt();
                            p->GetMotionMaster()->MovementExpired();
                        }

                        p->GetMotionMaster()->Clear();
                        p->TeleportTo(mapId, x, y, z, 0);
                        if (p->isRealPlayer())
                            p->SendHeartBeat();

                        if (moveOnTransport)
                        {
                            if (Player* s = sObjectAccessor.FindPlayer(summonerGuid))
                            {
                                if (GenericTransport* transport = s->GetTransport())
                                {
                                    // Board on the summoner's spot. We do this explicitly instead of
                                    // passing the transport to TeleportTo: that path is client-oriented
                                    // (it wants local coords on a far teleport but world coords on a near
                                    // one). UpdatePassengerPosition skips us until we are on the
                                    // transport's map, so boarding a still-teleporting player is safe.
                                    p->m_movementInfo.t_pos = s->m_movementInfo.GetTransportPos();
                                    transport->AddPassenger(p, false);
                                }
                            }
                        }
                    });
                }
                else
                {
                    // 请求已经发出去（机器人会在自己那一 tick 应答） —— 留一条，证明"命令生效、不是没反应"。
                    SummonDiag(bot, requester, "teleport", "sent-summon-request");
                }

                    
                if(ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT))
                    SET_AI_VALUE2(PositionEntry, "pos", "stay", PositionEntry(x, y, z, mapId));
                if (ai->HasStrategy("guard", BotState::BOT_STATE_NON_COMBAT))
                    SET_AI_VALUE2(PositionEntry, "pos", "guard", PositionEntry(x, y, z, mapId));

                return true;
            }
        }
    }

    if(summoner != player)
        ai->TellPlayerNoFacing(requester, BOT_TEXT("Not enough place to summon"));

    // 走到这里 = 上面的守卫没过（任一方正在传送中 / 自己召唤自己），或 8 个候选落点没有一个通视。
    //   这三种都不发请求、也不通知玩家，正是"卡住"里最安静的一类。
    {
        char const* reason = "no-los-spot";
        if (summoner == player)
            reason = "self-summon";
        else if (summoner->IsBeingTeleported())
            reason = "summoner-teleporting";
        else if (player->IsBeingTeleported())
            reason = "target-teleporting";
        SummonDiag(bot, requester, "teleport", reason);
    }
    return false;
}

bool AcceptSummonAction::Execute(Event& event)
{
    WorldPacket p(event.getPacket());
    p.rpos(0);
    ObjectGuid summonerGuid;
    p >> summonerGuid;

    WorldPacket response(CMSG_SUMMON_RESPONSE);
    response << summonerGuid;
#if defined(MANGOSBOT_ONE) || defined(MANGOSBOT_TWO)
    response << uint8(1);
#endif
    bot->GetSession()->HandleSummonResponseOpcode(response);
    
    return true;
}
