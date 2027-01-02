#include "playerbot/PvPDuelControl.h"
#include "playerbot/ArenaModel.h"
#include "playerbot/encounters/vashj/vashj.h"
#include "playerbot/BotCombatRank.h"
#include "playerbot/encounters/karathress/karathress.h"
#include "playerbot/encounters/zuljin/zuljin.h"
#include "playerbot/encounters/the_eye_kaelthas/the_eye_kaelthas.h"
#include "playerbot/encounters/void_reaver/void_reaver.h"
#include "playerbot/encounters/alar/alar.h"
#include "playerbot/encounters/solarian/solarian.h"
#include "playerbot/encounters/hyjal/hyjal.h"
#include "playerbot/EncounterCombat.h"
#include "playerbot/WeaponEnchantPolicy.h"
#include "playerbot/SharedDamagePositioning.h"
#include "playerbot/encounters/leotheras/leotheras.h"
#include "playerbot/encounters/hydross/hydross.h"
#include "playerbot/encounters/gruul/gruul.h"
#include "playerbot/EncounterMovementLock.h"
#include "playerbot/EncounterGroupRuntime.h"
#include "playerbot/encounters/lurker/lurker.h"
#include "playerbot/encounters/morogrim/morogrim.h"
#include "playerbot/EncounterPullCountdown.h"
#include "playerbot/BossOpening.h"
#include "playerbot/encounters/magtheridon/magtheridon.h"
#include "playerbot/encounters/chess/chess.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/encounters/maulgar/maulgar.h"
#include "playerbot/BossBurstControl.h"
#include "playerbot/TargetCastAdmission.h"
#include "playerbot/PartyControl.h"
#include "playerbot/InterruptControl.h"
#include "playerbot/EncounterTactics.h"
#include "playerbot/strategy/generic/PullStrategy.h"
#include "playerbot/DispelPolicy.h"
#include "playerbot/MeleeTargetEscape.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/malacrass/malacrass.h"
#include "playerbot/encounters/delrissa/delrissa.h"
#include "playerbot/CleaveLearning.h"
#include "playerbot/BigBadWolfKite.h"
#include "playerbot/encounters/kargath/kargath.h"
#include "playerbot/encounters/kaelthas/kaelthas.h"
#include "AI/BaseAI/UnitAI.h"
#include "playerbot/EncounterPositioning.h"
#include "playerbot/encounters/janalai/janalai.h"
#include "playerbot/encounters/akilzon/akilzon.h"
#include "playerbot/BossHealingThreat.h"
#include "playerbot/strategy/actions/PartyPositionActions.h"
#include "playerbot/PartyPositionCoordinator.h"
#include "playerbot/strategy/actions/PositionAction.h"
#include "playerbot/strategy/actions/PullActions.h"
#include "playerbot/strategy/actions/ReadyCheckAction.h"
#include "playerbot/PullbackSafety.h"
#include "playerbot/HealingThreatPause.h"
#include "Util/CallerAddress.h"
#include "playerbot/BotSummonRevive.h"
#include "PlayerbotMgr.h"
#include "BotSpecialization.h"
#include "SimScenario.h"
#include "playerbot/BotActionTrace.h"
#include "playerbot/playerbot.h"
#include "playerbot/GearScoreLite.h"
#include <stdarg.h>
#include <iomanip>
#include <limits>

#include "playerbot/AiFactory.h"
#include "playerbot/CombatMovementState.h"
#include "Entities/Totem.h"           // [2026-10-23] 萨满图腾策略：查土系图腾是否还在
// [BOT-ML 2026-10-17] 无玩家开跑：BOT_SCENARIO=<测试名> 时由第一个 bot 自动 StartTest
#include "playerbot/strategy/tests/TestRegistry.h"

#include "MotionGenerators/MovementGenerator.h"
#include "Movement/MoveSpline.h"
#include "Grids/GridNotifiers.h"
#include "Grids/GridNotifiersImpl.h"
#include "Grids/CellImpl.h"
#include "strategy/values/LastMovementValue.h"
#include "strategy/actions/LogLevelAction.h"
#include "strategy/actions/SayAction.h"
#include "strategy/actions/EmoteAction.h"
#include "strategy/actions/UseMeetingStoneAction.h"
#include "strategy/actions/GenericSpellActions.h"
#include "strategy/actions/CastCustomSpellAction.h"
#include "strategy/values/LastSpellCastValue.h"
#include "LootObjectStack.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/AiUpdatePerformance.h"
#include "playerbot/strategy/DpsFsmPolicy.h"
#include "playerbot/strategy/DpsFsm.h"   // [2026-10-29] DPS 技能释放状态机
#include "playerbot/BossStrategyHook.h"   // [BOSS 战策略 2026-10-16] 按 BOSS 自动挂载自定义策略
#include "playerbot/EncounterSpread.h"
#include "playerbot/BossArena.h"          // [2026-10-21] BOSS 场地 hold/bounds（数据化）
#include "PlayerbotAI.h"
#include "playerbot/PartySupply.h"
#include "playerbot/PlayerbotFactory.h"
#include "PlayerbotSecurity.h"
#include "Groups/Group.h"
#include "Entities/Pet.h"
#include "AI/BaseAI/PetAI.h"
#include "Spells/SpellAuras.h"
#include "Spells/BotCastTrace.h"
#include "Spells/SpellMgr.h"
#include "PlayerbotDbStore.h"
#include "strategy/values/PositionValue.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/TravelMgr.h"
#include "Movement/MoveSplineInitArgs.h"
#include "Maps/InstanceData.h"
#include "ChatHelper.h"
#include "strategy/values/BudgetValues.h"
#include "Social/SocialMgr.h"
#include "PlayerbotTextMgr.h"
#include "RandomItemMgr.h"
#include "strategy/ItemVisitors.h"
#include "strategy/values/LootValues.h"
#include "strategy/values/AttackersValue.h"
#include "strategy/values/PossibleAttackTargetsValue.h"
#include "strategy/values/PossibleTargetsValue.h"
#include "strategy/actions/AttackAction.h"
#include "Entities/Transports.h"
#include "Guilds/GuildMgr.h"
#include "Chat/ChannelMgr.h"
#include "PlayerbotLLMInterface.h"
#include "strategy/values/Stances.h"

#include <boost/algorithm/string.hpp>

#ifdef MANGOSBOT_TWO
#include "Entities/Vehicle.h"
#endif

#ifdef BUILD_ELUNA
#include "LuaEngine/LuaEngine.h"
#endif
#include "AI/ScriptDevAI/ScriptDevAIMgr.h"
#include "strategy/values/GuildValues.h"

using namespace ai;


std::vector<std::string>& split(const std::string &s, char delim, std::vector<std::string> &elems);
std::vector<std::string> split(const std::string &s, char delim);
char * strstri (std::string str1, std::string str2);
uint64 extractGuid(WorldPacket& packet);
std::string &trim(std::string &s);

std::set<std::string> PlayerbotAI::unsecuredCommands;

uint32 PlayerbotChatHandler::extractQuestId(std::string str)
{
    char* source = (char*)str.c_str();
    char* cId = ExtractKeyFromLink(&source,"Hquest");
    return cId ? atol(cId) : 0;
}

void PacketHandlingHelper::AddHandler(uint16 opcode, std::string handler, bool shouldDelay)
{
    handlers[opcode] = handler;
    delay[opcode] = shouldDelay;
}

void PacketHandlingHelper::Handle(ExternalEventHelper &helper)
{
    if (!m_botPacketMutex.try_lock()) //Packets do not have to be handled now. Handle them later.
        return;

    std::stack<WorldPacket> delayed;

    while (!queue.empty())
    {
        if (!helper.HandlePacket(handlers, queue.top()))
            if(delay[queue.top().GetOpcode()])
                delayed.push(queue.top());
        queue.pop();
    }

    queue = delayed;

    m_botPacketMutex.unlock();
}

void PacketHandlingHelper::AddPacket(const WorldPacket& packet)
{
    if (packet.empty())
        return;

    m_botPacketMutex.lock(); //We are going to add packets. Stop any new handling and add them.

	if (handlers.find(packet.GetOpcode()) != handlers.end())
        queue.push(WorldPacket(packet));

    m_botPacketMutex.unlock();
}

// [2026-12-09 站长口径] FIXED-GEAR deferred 日志节流：同一 bot 同一原因 5 分钟一条（常开、无配置开关）。
//   deferred 是"每 30 秒重试一次装备规划"的诊断，缺 spec profile 时会持续刷屏。
namespace
{
    std::mutex s_fixedGearDeferredMutex;
    std::map<uint32, std::pair<time_t, std::string>> s_fixedGearDeferredAt;
    bool ShouldLogFixedGearDeferred(uint32 guid, std::string const& error)
    {
        std::lock_guard<std::mutex> lock(s_fixedGearDeferredMutex);
        time_t const now = time(nullptr);
        auto& entry = s_fixedGearDeferredAt[guid];
        bool const same = entry.first && entry.second == error;
        if (same && now - entry.first < 300) return false;
        entry = std::make_pair(now, error);
        return true;
    }
}

PlayerbotAI::PlayerbotAI() : PlayerbotAIBase(), bot(NULL), aiObjectContext(NULL),
    currentEngine(NULL), chatHelper(this), chatFilter(this), accountId(0), security(NULL), master(NULL), currentState(BotState::BOT_STATE_NON_COMBAT), faceTargetUpdateDelay(0), jumpTime(0), fallAfterJump(false)
{
    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
        engines[i] = NULL;

    for (int i = 0; i < MAX_ACTIVITY_TYPE; i++)
    {
        allowActiveCheckTimer[i] = time(nullptr);
        allowActive[i] = false;
    }
}

static bool BotDispelBacklashRisk(Player* caster, Unit* target, SpellEntry const* spell);

static bool BotSpellReflectionRisk(Player* caster, Unit* target, SpellEntry const* spell)
{
    return caster && target && target != caster && target->IsAlive() && spell
        && IsReflectableSpell(spell)
        && !IsPositiveEffectMask(spell, EFFECT_MASK_ALL, caster, target)
        && target->GetReflectChance(GetSpellSchoolMask(spell)) > 0.0f;
}

PlayerbotAI::PlayerbotAI(Player* bot) :
    PlayerbotAIBase(), chatHelper(this), chatFilter(this), security(bot), master(NULL), faceTargetUpdateDelay(0), jumpTime(0), fallAfterJump(false)
{
    this->bot = bot;
    static bool const movementLockRegistered = []()
    {
        MotionMaster::BotMovementLockProvider() = &ai::encounterlock::Active;
        ai::botmove::ExtraRouteHazards() = &ai::maulgarmovement::Hazards;
        Movement::MoveSplineInit::BotGroundRoutePlannerProvider() = &ai::botmove::PlanGroundRoute;
        Spell::BotCastGateProvider() = [](Unit* caster, SpellEntry const* spell, Item* item, Unit* target, uint32 itemId) {
            // Check both cast start and completion, including off-spec heals.
            if (caster && caster->GetMapId() == 534 && caster->IsPlayer() && spell
                && ((!item && !itemId) || spell->Mechanic == MECHANIC_BANDAGE)
                && ai::hyjal::BlocksSwarmHeal(static_cast<Player*>(caster), spell, target)) return false;
            return ai::dpsfsm::AllowsPickupCast(caster, spell, target, false)
                && ai::bossburst::AllowCast(caster, spell, item, target, itemId);
        };
        Spell::BotTargetGateProvider() = [](Unit* caster, SpellEntry const* spell, Unit* target,
            uint8 mask, bool direct, Unit* primary) {
            // The bot chooses whether to plant 27243. Only the core resolves its passive explosion.
            if (spell && spell->Id == ai::dpsfsm::policy::kSeedExplosionSpell) return true;
            // A designated CC may land before tank contact only while the tank is still pulling.
            if (caster && caster->IsPlayer() && caster->GetMapId()==ai::delrissa::MapId
                && !static_cast<Player*>(caster)->isRealPlayer() && static_cast<Player*>(caster)->GetPlayerbotAI()
                && target && target->GetEntry()!=ai::delrissa::Boss && ai::partycontrol::IsLongControl(spell))
                if (Creature* boss=ai::delrissa::Leader(target); boss && !boss->IsInCombat() && !target->IsInCombat()
                    && !ai::delrissa::AssignedControl(static_cast<Player*>(caster),caster,spell,target))
                    return false;
            if (PlayerbotAI::IsHealSpell(spell) && !ai::dpsfsm::AllowsPickupCast(caster, spell, primary, true))
                return false;
            if (caster && caster->GetMapId() == ai::magtheridon::MapId)
            {
                Player* bot = ai::targetadmission::Controller(caster);
                bool const rescue = ai::magtheridon::IgnoresFlee(target)
                    && (ai::targetadmission::AllowsEmergencyControl(bot, caster, spell, target)
                        || (spell && spell->Id == ai::partycontrol::AngeredEarth
                            && ai::targetadmission::AllowsElementalRescue(bot, caster, target)));
                if (!rescue && !ai::magtheridon::AllowsSpell(bot, caster, target, spell, mask)) return false;
                if (ai::magtheridon::AssignedBanish(bot, caster, target, spell))
                    return ai::targetadmission::AllowsUtility(bot, spell, target, mask);
            }
            return ai::targetadmission::Allows(caster, spell, target, mask, direct, primary);
        };
        Spell::BotSpellLaunchObserverProvider() = [](Unit* caster,SpellEntry const* spell,Unit* target) {
            ai::cleave::ObserveCast(caster, spell);
            ai::maulgaropening::NativeSpellLaunched(caster,spell,target);
            ai::gruul::NativeSpellLaunched(caster,spell,target);
            ai::malacrass::NativeSpellLaunched(caster,spell,target);
        };
        Unit::BotAttackGateProvider() = [](Unit* caster, Unit* target) {
            Player* bot = ai::targetadmission::Controller(caster);
            if (ai::magtheridon::Handles(target)
                && !(ai::magtheridon::IgnoresFlee(target) && ai::targetadmission::AllowsElementalRescue(bot, caster, target))
                && !ai::magtheridon::AllowsAttack(bot, target))
                return Unit::BotAttackResult::Block;
            if (ai::dpsfsm::WaitingForEncounterThreat(bot, target, nullptr)) return Unit::BotAttackResult::Hold;
            bool preserveTarget;
            if (ai::targetadmission::AllowsAttack(caster, target, &preserveTarget))
                return Unit::BotAttackResult::Allow;
            return preserveTarget ? Unit::BotAttackResult::Hold : Unit::BotAttackResult::Block;
        };
        Unit::BotCombatStartObserverProvider() = &ai::maulgaropening::NativeCombatStart;
        PetAI::AutonomousAttackGateProvider() = &ai::targetadmission::AllowsPetAutonomousAttack;
        return true;
    }();
    (void)movementLockRegistered;
    // Bot convenience belongs to initialization, before readiness/rotations.
    // Use the core repair path so broken-weapon stats and spell requirements
    // are restored together; never patch durability directly in the database.
    PlayerbotFactory::InitPortalSpells(bot);
    if (!bot->isRealPlayer() && !bot->IsInCombat())
        bot->DurabilityRepairAll(false, 1.0f, false);
    if (!bot->isTaxiCheater() && HasCheat(BotCheatMask::taxi))
        bot->SetTaxiCheater(true);

    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        engines[i] = NULL;

    for (int i = 0; i < MAX_ACTIVITY_TYPE; i++)
    {
        allowActiveCheckTimer[i] = time(nullptr);
        allowActive[i] = false;
    }

	accountId = sObjectMgr.GetPlayerAccountIdByGUID(bot->GetObjectGuid());

    aiObjectContext = AiFactory::createAiObjectContext(bot, this);

    UpdateTalentSpec();

    engines[(uint8)BotState::BOT_STATE_COMBAT] = AiFactory::createCombatEngine(bot, this, aiObjectContext);
    engines[(uint8)BotState::BOT_STATE_NON_COMBAT] = AiFactory::createNonCombatEngine(bot, this, aiObjectContext);
    engines[(uint8)BotState::BOT_STATE_DEAD] = AiFactory::createDeadEngine(bot, this, aiObjectContext);
    engines[(uint8)BotState::BOT_STATE_REACTION] = reactionEngine = AiFactory::createReactionEngine(bot, this, aiObjectContext);

    StanceValue* stanceValue = (StanceValue*)aiObjectContext->GetValue<Stance*>("stance");

    if (stanceValue)
    {
        if (IsTank(bot))
            stanceValue->Load("turnback");
        else if (!IsRanged(bot))
            stanceValue->Load("behind");
        else
            stanceValue->Load("near");
    }

    for (uint8 e = 0; e < (uint8)BotState::BOT_STATE_ALL; e++)
    {
        engines[e]->initMode = false;
        engines[e]->Init();
    }

    // Action history listeners. Engines own and delete these (ActionExecutionListeners dtor).
    engines[(uint8)BotState::BOT_STATE_COMBAT]->AddActionExecutionListener(new ActionHistoryListener(this, false));
    engines[(uint8)BotState::BOT_STATE_NON_COMBAT]->AddActionExecutionListener(new ActionHistoryListener(this, false));
    engines[(uint8)BotState::BOT_STATE_DEAD]->AddActionExecutionListener(new ActionHistoryListener(this, false));
    engines[(uint8)BotState::BOT_STATE_REACTION]->AddActionExecutionListener(new ActionHistoryListener(this, true));
    // Noncombat forms and short buffs follow the FSM preparation window.
    engines[(uint8)BotState::BOT_STATE_COMBAT]->AddActionExecutionListener(new PreparationActionListener(this));
    engines[(uint8)BotState::BOT_STATE_NON_COMBAT]->AddActionExecutionListener(new PreparationActionListener(this));

    currentEngine = engines[(uint8)BotState::BOT_STATE_NON_COMBAT];
    currentState = BotState::BOT_STATE_NON_COMBAT;
    
    masterIncomingPacketHandlers.AddHandler(CMSG_GAMEOBJ_USE, "use game object");
    masterIncomingPacketHandlers.AddHandler(CMSG_AREATRIGGER, "area trigger");
    masterIncomingPacketHandlers.AddHandler(CMSG_LOOT_ROLL, "loot roll", true);
    masterIncomingPacketHandlers.AddHandler(CMSG_GOSSIP_HELLO, "gossip hello");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUESTGIVER_HELLO, "gossip hello");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUESTGIVER_COMPLETE_QUEST, "complete quest");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUESTGIVER_ACCEPT_QUEST, "accept quest");
    masterIncomingPacketHandlers.AddHandler(CMSG_QUEST_CONFIRM_ACCEPT, "confirm quest");
    masterIncomingPacketHandlers.AddHandler(CMSG_ACTIVATETAXI, "activate taxi");
    masterIncomingPacketHandlers.AddHandler(CMSG_ACTIVATETAXIEXPRESS, "activate taxi");
    masterIncomingPacketHandlers.AddHandler(CMSG_TAXICLEARALLNODES, "taxi done");
    masterIncomingPacketHandlers.AddHandler(CMSG_TAXICLEARNODE, "taxi done");
    masterIncomingPacketHandlers.AddHandler(CMSG_GROUP_UNINVITE, "uninvite");
    masterIncomingPacketHandlers.AddHandler(CMSG_GROUP_UNINVITE_GUID, "uninvite guid");
    masterIncomingPacketHandlers.AddHandler(CMSG_PUSHQUESTTOPARTY, "quest share");
    masterIncomingPacketHandlers.AddHandler(CMSG_CAST_SPELL, "see spell");
    masterIncomingPacketHandlers.AddHandler(CMSG_REPOP_REQUEST, "release spirit");
    masterIncomingPacketHandlers.AddHandler(CMSG_RECLAIM_CORPSE, "revive from corpse");

#ifdef MANGOSBOT_TWO
    masterIncomingPacketHandlers.AddHandler(CMSG_LFG_TELEPORT, "lfg teleport");
#endif

    botOutgoingPacketHandlers.AddHandler(SMSG_PETITION_SHOW_SIGNATURES, "petition offer");
    botOutgoingPacketHandlers.AddHandler(SMSG_BATTLEFIELD_STATUS, "bg status");
    botOutgoingPacketHandlers.AddHandler(SMSG_GROUP_INVITE, "group invite");
    botOutgoingPacketHandlers.AddHandler(SMSG_GUILD_INVITE, "guild accept");
    botOutgoingPacketHandlers.AddHandler(SMSG_BUY_FAILED, "buy failed");
    botOutgoingPacketHandlers.AddHandler(SMSG_GROUP_SET_LEADER, "group set leader");
    botOutgoingPacketHandlers.AddHandler(SMSG_FORCE_RUN_SPEED_CHANGE, "check mount state");
    // shouldDelay=true: ExternalEventHelper::HandlePacket() returns false when the 'resurrect request'
    // trigger already holds an unconsumed event, and PacketHandlingHelper::Handle() only re-queues a
    // packet on false when the opcode was registered with shouldDelay. Without it the request is
    // dropped outright, so a corpse that is busy that tick never accepts and never gets resurrected.
    botOutgoingPacketHandlers.AddHandler(SMSG_RESURRECT_REQUEST, "resurrect request", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_INVENTORY_CHANGE_FAILURE, "cannot equip");
    botOutgoingPacketHandlers.AddHandler(SMSG_TRADE_STATUS, "trade status");
    botOutgoingPacketHandlers.AddHandler(SMSG_LOOT_RESPONSE, "loot response", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_ADD_KILL, "quest update add kill", true);
#ifndef MANGOSBOT_TWO
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_ADD_ITEM, "quest update add item", true);
#else
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_ADD_ITEM_OBSOLETE, "quest update add item", true);
#endif
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_FAILED, "quest update failed", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_FAILEDTIMER, "quest update failed timer", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTUPDATE_COMPLETE, "quest update complete", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_ITEM_PUSH_RESULT, "item push result", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_PARTY_COMMAND_RESULT, "party command");
    botOutgoingPacketHandlers.AddHandler(SMSG_LEVELUP_INFO, "levelup", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_LOG_XPGAIN, "xpgain", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_PVP_CREDIT, "honorgain", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_TEXT_EMOTE, "receive text emote");
    botOutgoingPacketHandlers.AddHandler(SMSG_EMOTE, "receive emote");
    botOutgoingPacketHandlers.AddHandler(SMSG_LOOT_START_ROLL, "loot start roll", true);
    botOutgoingPacketHandlers.AddHandler(SMSG_SUMMON_REQUEST, "summon request");
    botOutgoingPacketHandlers.AddHandler(SMSG_QUEST_CONFIRM_ACCEPT, "confirm quest");
    botOutgoingPacketHandlers.AddHandler(SMSG_QUESTGIVER_QUEST_DETAILS, "quest details");   

#ifndef MANGOSBOT_ZERO
    botOutgoingPacketHandlers.AddHandler(SMSG_ARENA_TEAM_INVITE, "arena team invite");
#endif
#ifdef MANGOSBOT_TWO
    botOutgoingPacketHandlers.AddHandler(SMSG_LFG_ROLE_CHECK_UPDATE, "lfg role check");
    botOutgoingPacketHandlers.AddHandler(SMSG_LFG_PROPOSAL_UPDATE, "lfg proposal");
#endif

    botOutgoingPacketHandlers.AddHandler(SMSG_CAST_RESULT, "cast failed");
    botOutgoingPacketHandlers.AddHandler(SMSG_DUEL_REQUESTED, "duel requested");
    botOutgoingPacketHandlers.AddHandler(SMSG_INVENTORY_CHANGE_FAILURE, "inventory change failure");

    masterOutgoingPacketHandlers.AddHandler(SMSG_PARTY_COMMAND_RESULT, "party command");
#ifndef MANGOSBOT_ZERO
    masterOutgoingPacketHandlers.AddHandler(MSG_RAID_READY_CHECK_FINISHED, "ready check finished");
#endif

    if (!HasRealPlayerMaster() && bot->GetFreeTalentPoints() > 0)
    {
        DoSpecificAction("auto talents");
    }
}

PlayerbotAI::~PlayerbotAI()
{
    ai::the_eye_kaelthas::Forget(this);
    ai::void_reaver::Forget(this);
    bossstrategy::Forget(this);   // [BOSS 战策略 2026-10-16] 清掉本 bot 的挂载记录（见 BossStrategyHook.h）

    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        if (engines[i])
            delete engines[i];
    }

    if (aiObjectContext)
        delete aiObjectContext;
}

bool PlayerbotAI::PullAdmissionTraceEnabled()
{
    static bool const enabled = [] { char const* p = std::getenv("PB_PULL_ADMISSION_TRACE"); return p && std::string(p) == "1"; }();
    return enabled;
}

uint64 PlayerbotAI::TracePullAdmission(char const* event, Unit* target, int result, uint64 call)
{
    if (!PullAdmissionTraceEnabled()) return 0;
    uint64 const seq = ++m_admissionEventSeq;
    bool const world = bot && bot->IsInWorld();
    bool const targetLocal = world && target && target->IsInWorld() && bot->IsInMap(target);
    Unit* victim = world ? bot->GetVictim() : nullptr;
    Unit* targetVictim = targetLocal ? target->GetVictim() : nullptr;
    sLog.outError("[PB-ADMISSION] bot=%u map=%u inst=%u world=%d ms=%u seq=" UI64FMTD " traceId=" UI64FMTD " call=" UI64FMTD " event=%s result=%d combat=%d victim=" UI64FMTD " target=" UI64FMTD " targetLocal=%d targetCombat=%d targetVictim=" UI64FMTD,
        bot ? bot->GetGUIDLow() : 0, world ? bot->GetMapId() : 0, world ? bot->GetInstanceId() : 0, int(world), WorldTimer::getMSTime(), seq,
        m_simExecutingTraceId, call, event, result, world ? int(bot->IsInCombat()) : -1,
        victim ? victim->GetObjectGuid().GetRawValue() : uint64(0),
        target ? target->GetObjectGuid().GetRawValue() : uint64(0), int(targetLocal), targetLocal ? int(target->IsInCombat()) : -1,
        targetVictim ? targetVictim->GetObjectGuid().GetRawValue() : uint64(0));
    return seq;
}

void PlayerbotAI::QueueSimAction(std::string const& action)
{
    std::lock_guard<std::mutex> guard(m_simActionMutex);
    if (PullAdmissionTraceEnabled())
    {
        uint64 const id = ++m_simNextTraceId;
        // World-thread enqueue: do not dereference any map-thread combat entity here.
        sLog.outError("[PB-SIMQUEUE] event=queue-before bot=%u ms=%u traceId=" UI64FMTD " overwrittenId=" UI64FMTD " overwritten=%d oldAction=%s action=%s combat=unknown victim=unknown sampling=queue-only",
            bot ? bot->GetGUIDLow() : 0, WorldTimer::getMSTime(), id,
            m_simQueuedTraceId, int(!m_simPendingAction.empty()), m_simPendingAction.c_str(), action.c_str());
        m_simQueuedTraceId = id;
    }
    m_simPendingAction = action;
    if (PullAdmissionTraceEnabled())
    {
        sLog.outError("[PB-SIMQUEUE] event=queue-after bot=%u ms=%u traceId=" UI64FMTD " action=%s combat=unknown victim=unknown sampling=queue-only",
            bot ? bot->GetGUIDLow() : 0, WorldTimer::getMSTime(), m_simQueuedTraceId, action.c_str());
    }
}

void PlayerbotAI::UpdateGroupInvitation(uint32 elapsed)
{
    if (bot->isRealPlayer() || !bot->IsInWorld() || bot->IsBeingTeleported() || bot->HasCharmer()
        || bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
        return;

    Group* group = bot->GetGroupInvite();
    // The forming group's leader also holds a native invite while inviting others.
    if (!group || group->GetLeaderGuid() == bot->GetObjectGuid())
    {
        m_groupInvitationRetryDelay = 0;
        return;
    }

    if (m_groupInvitationRetryDelay > elapsed)
    {
        m_groupInvitationRetryDelay -= elapsed;
        return;
    }

    // A pending native invite survives an unavailable inviter or a deferred action.
    // Reuse the action's security/group setup, independently of combat/engine sleeps.
    m_groupInvitationRetryDelay = 1000;
    DoSpecificAction("accept invitation", Event(), true);
}

// Helpers channel the same spell as the summoner. Check before normal cast delays.
static bool CancelSoulPortal(Player* bot, bool combat)
{
    if (bot->isRealPlayer()) return false;
    bool cancelled = false;
    for (auto slot : {CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL})
    {
        Spell* spell = bot->GetCurrentSpell(slot);
        if (!spell || !spell->m_spellInfo || spell->m_spellInfo->Id != partysupply::SoulwellSpell) continue;
        if (!combat && !dpsfsm::PartyInCombat(bot, false) && !partysupply::OpeningWindow(bot)) return false;
        bot->InterruptSpell(slot);
        cancelled = true;
    }
    return cancelled;
}

bool ai::summonrevive::UnsafeBossLanding(Player* bot)
{
    if (!bot || !bot->GetPlayerbotAI() || bot->isRealPlayer() || bot->IsAlive()
        || !bot->FindMap() || !bot->GetMap()->IsDungeon()) return false;
    if (!bot->IsInWorld()) return true;

    // CanAttackOnSight rejects a corpse. Predict aggro at the actual landing
    // point without granting a stale pull order or relying on ghost visibility.
    float const range = bot->GetMap()->GetVisibilityDistance();
    std::list<Unit*> nearby;
    MaNGOS::AnyUnitInObjectRangeCheck check(bot, range);
    MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(nearby, check);
    Cell::VisitAllObjects(bot, searcher, range);
    for (Unit* unit : nearby)
    {
        if (!unit->IsCreature() || !unit->IsEnemy(bot)) continue;
        bool const resetting = unit->GetCombatManager().IsEvadingHome();
        if (unit->IsInCombat() && !resetting) continue;
        float const radius = unit->GetAttackDistance(bot);
        if (radius <= 0.f) continue;
        if (!unit->IsWithinDistInMap(bot, radius))
        {
            if (!resetting) continue;
            float x, y, z;
            static_cast<Creature*>(unit)->GetRespawnCoord(x, y, z);
            if (!bot->IsWithinDist3d(x, y, z, radius)) continue;
        }
        if (partypos::IsBossLike(unit)) return true;
    }
    return false;
}

void PlayerbotAI::UpdateAI(uint32 elapsed, bool minimal)
{
    m_skillTick.BeginTick();
    // [crash-fix 2026-10-19] 传送/移除世界期间 Player::UpdateAI 仍可能被调用，
    //   此时 m_currMap 已被 ResetMap 置空，任何 bot->GetMap() 都会触发
    //   "m_currMap" 断言并 abort（仿真 3 开 40 分钟必现）。先按 m_inWorld 挡掉。
    if (!bot || !bot->IsInWorld())
        return;

    if ((pvp_duel_control::trainee.load(std::memory_order_relaxed)==bot->GetGUIDLow()
        || pvp_duel_control::peer.load(std::memory_order_relaxed)==bot->GetGUIDLow())
        && bot->GetMapId()==0 && bot->duel && bot->duel->startTime)
        return; // The native mailbox owns the selected actors only for this isolated match.

    ai::updateperf::Scope updatePerformance(bot->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId());
    if (CancelSoulPortal(bot, false))
    {
        SpellInterrupted(partysupply::SoulwellSpell);
        SetAIInternalUpdateDelay(0);
    }
    bot->GetMotionMaster()->BeginBotMovementUpdate();
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Ordinary);

    // The server spline owns the real launch point, even if the first AI
    // update sees the player halfway through the knockback. Keep the original
    // ground position across consecutive knockbacks.
    if (bot->IsInCombat() && bot->IsAlive() && !IsRealPlayer() && !bot->GetTransport()
        && bot->GetMotionMaster()->IsBotKnockback() && bot->movespline->Initialized())
    {
        auto& back = ai::combatmovement::StateOf(bot).knockback;
        uint32 const now = WorldTimer::getMSTime();
        if (!back.at || back.map != bot->GetMapId() || back.instance != bot->GetInstanceId()
            || WorldTimer::getMSTimeDiff(back.at, now) > 8000)
        {
            auto const& spline = bot->movespline->_Spline();
            auto const& start = spline.getPoint(spline.first());
            back.origin.x = start.x; back.origin.y = start.y; back.origin.z = start.z;
            back.map = bot->GetMapId(); back.instance = bot->GetInstanceId();
            back.victim = bot->GetVictim() ? bot->GetVictim()->GetObjectGuid() : ObjectGuid();
        }
        back.at = now ? now : 1;
    }

    // Also clear sickness restored from older saved bot state on login.
    if (!bot->isRealPlayer() && bot->HasAura(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS))
        bot->RemoveAurasDueToSpell(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS);

    // Commands must be drained on the bot's owning thread even while survival
    // or a long reaction owns the tick. Summon is dispatched by HandleCommands
    // directly rather than waiting for a second engine turn.
    if (!bot->IsBeingTeleported())
    {
        HandleCommands();
        if (bot->IsBeingTeleported() || !bot->IsInWorld())
            return;

        if (bot->GetMapId()==lurker::MapId)
        {
            if (bot->IsInCombat() || !lurker::Ended(bot) || !bot->GetGroup())
                lurker::RestoreWeapons(bot);
        }
        else if (Item* weapon=bot->GetItemByPos(INVENTORY_SLOT_BAG_0,EQUIPMENT_SLOT_MAINHAND);
                 weapon && weapon->GetProto()->SubClass==ITEM_SUBCLASS_WEAPON_FISHING_POLE)
            lurker::RestoreWeapons(bot);

        // The native request and finish packets are consumed on the bot's map thread.
        uint64 const readyEvent = pendingReadyCheckRequester.exchange(0, std::memory_order_relaxed);
        Group* const group = bot->GetGroup();
        uint32 const now = WorldTimer::getMSTime();
        if (IsRaidReadyHolding() && (!group || group->GetId() != raidReadyGroup
            || bot->GetMapId() != raidReadyMap || bot->GetInstanceId() != raidReadyInstance))
        {
            raidReadyRequester.Clear();
            raidReadyGroup = 0;
        }
        if (readyEvent == (std::numeric_limits<uint64>::max)())
        {
            if (IsRaidReadyPreparing()) raidReadyGroup = 0;
            raidReadyRequester.Clear();
        }
        else if (readyEvent)
        {
            ObjectGuid const requester(readyEvent);
            if (group && group->IsRaidGroup() && bot->GetMap()->IsRaid()
                && bot->GetMap()->GetMaxPlayers() == 25 && !IsRealPlayer()
                && requester != bot->GetObjectGuid() && group->IsMember(requester))
            {
                raidReadyGroup = group->GetId();
                raidReadyMap = bot->GetMapId();
                raidReadyInstance = bot->GetInstanceId();
                raidReadyRequester = requester;
                dpsfsm::BeginRaidReadyCheck(this);
                raidReadyRetry = now;
                ResetAIInternalUpdateDelay();
            }
            else
                ReadyCheckAction(this).ReplyToRequest(requester);
        }
        // Renew on every frame, including preparation and the gaps between ready retries.
        if (bot->GetMapId() == 550 && IsRaidReadyHolding() && !bot->IsInCombat())
        {
            PullStrategy* pull = PullStrategy::Get(this);
            if (!pull || (!pull->IsPullPendingToStart() && !pull->HasPullStarted()))
                encountergroup::ReserveAlarPost(bot);
        }
        if (IsRaidReadyPreparing() && int32(now - raidReadyRetry) >= 0)
        {
            raidReadyRetry = now + 500;
            Player* const requester = bot->GetMap()->GetPlayer(raidReadyRequester);
            if (!requester || requester->GetGroup() != group || !requester->IsInMap(bot))
            {
                ReadyCheckAction(this).ReplyToRaidPreparation(nullptr, false);
                raidReadyRequester.Clear();
                raidReadyGroup = 0;
            }
            else
            {
                bool const combat = ai::hyjal::HoldingGate(bot) || dpsfsm::RaidReadyCombat(bot);
                // Ready-check holding suspends the normal ritual tick. Finish an
                // available pickup before acknowledging the final position.
                bool const supply = !combat && partysupply::PendingSupply(this);
                if (supply) partysupply::TickRitual(this);
                bool const ready = !combat && !supply && dpsfsm::RaidReadyResources(this)
                    && encountergroup::ReadyForCheck(bot) && dpsfsm::RaidReadyResources(this);
                if (ready || combat)
                {
                    if (!ReadyCheckAction(this).ReplyToRaidPreparation(requester, ready))
                        raidReadyGroup = 0;
                    else if (!bot->IsStandState())
                        bot->SetStandState(UNIT_STAND_STATE_STAND);
                    raidReadyRequester.Clear();
                }
            }
        }
        if (IsRaidReadyHolding() && !IsRaidReadyPreparing()
            && (ai::hyjal::HoldingGate(bot) || dpsfsm::RaidReadyCombat(bot)))
        {
            raidReadyGroup = 0;
            if (ai::hyjal::HoldingGate(bot)) ResetAIInternalUpdateDelay();
        }
    }

    UpdateGroupInvitation(elapsed);

    // Native combat edges must not depend on an engine action that the FSM,
    // a reaction or a cast-time wait can keep from running.
    if (!bot->IsBeingTeleported() && !bot->HasCharmer()) UpdateCombatState();

    if (sPlayerbotAIConfig.simMode && scenarioPreparationUntil > time(nullptr))
        return;

    if (!bot->IsAlive() && !IsRealPlayer() && !bot->IsBeingTeleported()
        && !bot->GetSession()->isLogingOut() && !bot->HasCharmer() && bot->GetGroup()
        && bot->GetMap()->IsDungeon() && !sPlayerbotAIConfig.simMode)
    {
        // Give the party time to use normal resurrection, then check periodically on this map thread.
        auto* recovery = aiObjectContext->GetValue<time_t>("manual time", "dungeon resurrection check");
        time_t const now = time(nullptr);
        time_t const next = recovery->Get();
        if (!next)
            recovery->Set(now + MINUTE);
        else if (now >= next)
        {
            recovery->Set(now + 5);
            auto* instance = bot->GetMap()->GetInstanceData();
            if (!bot->isRessurectRequested() && !ai::summonrevive::PartyInCombat(bot)
                && (!instance || !instance->IsEncounterInProgress())
                && !ai::summonrevive::UnsafeBossLanding(bot))
            {
                bot->ResurrectPlayer(0.5f, false);
                bot->SpawnCorpseBones();
                OnResurrected();
                return;
            }
        }
    }

    if (bot->GetMapId() == 532 && ai::chess::Tick(this))
        return;

    // The map event owns the shared countdown; independent engine delays must
    // not add several seconds between the assigned ranged openers.
    if (!bot->IsBeingTeleported() && !bot->HasCharmer() && ai::maulgaropening::OwnsAI(this))
    {
        if (encounterpull::WaitingForResources(bot))
            dpsfsm::TickNonCombatRecovery(this);
        return;
    }

    // Personal bot lockouts must not prevent a later run with another party.
    // Unbind only this character, never reset/delete the shared dungeon state.
    // Preserve the occupied instance; after leaving, its personal bind is removed.
    if (!bot->isRealPlayer() && !bot->IsInCombat() && !bot->IsBeingTeleported())
        for (uint8 difficulty = 0; difficulty < MAX_DIFFICULTY; ++difficulty)
        {
            Difficulty const mode = Difficulty(difficulty);
            auto const& binds = bot->GetBoundInstances(mode);
            for (auto itr = binds.begin(); itr != binds.end();)
            {
                uint32 const mapId = itr->first;
                ++itr; // UnbindInstance erases the other iterator and may free the state.
                if (mapId == bot->GetMapId() && bot->GetMap()->IsDungeon()) continue;
                bot->UnbindInstance(mapId, mode);
            }
        }

    // [2026-10-22 崩溃修] 先执行仿真排队的动作（本函数运行在 bot 自己的 map 线程里）。
    {
        std::string simAction;
        uint64 simTraceId = 0;
        {
            std::lock_guard<std::mutex> guard(m_simActionMutex);
            simAction.swap(m_simPendingAction);
            if (PullAdmissionTraceEnabled())
            {
                simTraceId = m_simQueuedTraceId;
                m_simQueuedTraceId = 0;
            }
        }
        if (!simAction.empty())
        {
            // Restore on every exit (including exceptions); never leak SIM identity to engine actions.
            struct TraceScope
            {
                uint64& slot;
                uint64 previous;
                ~TraceScope() { slot = previous; }
            } scope{m_simExecutingTraceId, m_simExecutingTraceId};
            if (PullAdmissionTraceEnabled()) m_simExecutingTraceId = simTraceId;
            uint64 const call = TracePullAdmission("sim-execute-before");
            bool const result = DoSpecificAction(simAction, Event(), true);
            TracePullAdmission("sim-execute-after", nullptr, int(result), call);
        }
    }

    // Unit::Update already runs the core PlayerAI installed by TakeCharmOf.
    // A charmed human cannot also execute its ordinary combat controller;
    // bots must likewise leave spells, targets and motion to that native AI.
    // Explicit queued SIM snapshots above remain available for observation.
    if (bot->HasCharmer())
        return;

    ai::movementplanning::Frame movementPlanning(m_movementPlanningCadence.Begin(
        WorldTimer::getMSTime(), bot->GetMapId(), bot->GetInstanceId()));

    // [2026-10-25 站长口径] OT 后停手已**搬到策略里**（`dungeon dps hold fire`，优先级 95）：
    //   统一由"坦克仇恨 + 聚怪是否完成"决定是否开打，不再在这个函数里硬编码。

    // Configured AoE-cast avoidance is owned by the FSM's castavoid::Tick().
    // Do not run a second raw MovePoint loop here (it overwrites cover routes,
    // misses ranged/healers without personal attackers, and shares a thread timer).

    // Shaman utility and elemental totems are owned by the shared FSM planner.

    // A new map/instance invalidates the maintenance timer immediately. While
    // teleporting, casting or fighting, leave the check due for the first safe tick.
    if (playerbot::UsesFixedBotGear(bot) && bot->GetLevel() >= DEFAULT_MAX_LEVEL && bot->FindMap())
    {
        Map* gearMap = bot->FindMap();
        uint64 const gearKey = (uint64(gearMap->GetId()) << 32) | (uint64(gearMap->GetInstanceId()) + 1);
        if (lastGearEntryKey != gearKey)
        {
            lastGearEntryKey = gearKey;
            nextFixedGearCheck = 0;
        }
        time_t const now = time(nullptr);
        if (now >= nextFixedGearCheck && !playerbot::IsFixedGearUpdateTemporarilyBlocked(bot)
            && !(gearMap->GetId() == lurker::MapId && lurker::HasFishingGear(bot)))
        {
            std::string error;
            playerbot::UpdateFixedBotGear(bot,error);
            // Actual transaction/data failures remain rate-limited; temporary
            // unsafe states above never consume the pending maintenance check.
            nextFixedGearCheck = now + 30;
            if (!error.empty() && ShouldLogFixedGearDeferred(bot->GetGUIDLow(), error))
                sLog.outError("[FIXED-GEAR] guid=%u deferred: %s",bot->GetGUIDLow(),error.c_str());
        }
    }

    // Legacy path for non-managed characters only.
    // [2026-10-22 站长口径] 进本换装：**进入副本/团本那一刻**换一次装备（不挂策略/触发器）。
    //   开了 AiPlayerbot.EquipBestGear ⇒ UpdateGearAction 会直接换最好装备并忽略装等限制；
    //   每个 (地图, 实例) 只做一次；离开副本后重置，下次进本再来。
    else if (sPlayerbotAIConfig.equipBestGear && bot->GetLevel() >= DEFAULT_MAX_LEVEL && bot->FindMap())
    {
        Map* gearMap = bot->FindMap();
        if (gearMap->IsDungeon() || gearMap->IsRaid())
        {
            uint64 const gearKey = (uint64(gearMap->GetId()) << 32) | uint64(gearMap->GetInstanceId() + 1);
            if (lastGearEntryKey != gearKey)
            {
                lastGearEntryKey = gearKey;
                DoSpecificAction("update gear", Event(), true);
            }
        }
        else
            lastGearEntryKey = 0;
    }

    // [BOT-ML 2026-10-17] 站长口径"加启动自动开跑"：没有玩家/GM 也能起场景。
    //   设 env BOT_SCENARIO=combat_single_target（或 combat_five_targets）⇒ 第一个跑起来的 bot
    //   自动 TestRegistry::StartTest()，脚本自己 spawn 队伍、pull 假人、engage 并 observe 6 分钟。
    //   不设该 env 时这段完全跳过（线上零影响）。只跑一次（static 标志）。
    static bool botScenarioStarted = false;
    if (!botScenarioStarted)
    {
        if (char const* scenario = std::getenv("BOT_SCENARIO"))
        {
            if (scenario[0] != '\0')
            {
                // [bottest 2026-10-19] 场景要"借用在线机器人"组队，所以要等世界稳定（其它 bot 陆续上线）。
                //   实测启动期在线数量抖动很大（有时 95 秒就有 20 个、有时 150 秒只有 2 个），
                //   按数量判断不可靠 ⇒ 改成**固定延迟**：世界跑起来满 90 秒后才开场景。
                static time_t firstFrame = 0;
                if (!firstFrame)
                    firstFrame = time(0);

                uint32 onlineBots = 0;
                for (auto const& itr : sObjectAccessor.GetPlayers())
                {
                    Player* candidate = itr.second;
                    if (candidate && candidate->IsInWorld() && candidate->GetPlayerbotAI())
                        ++onlineBots;
                }

                if (time(0) - firstFrame >= 90)
                {
                    botScenarioStarted = true;
                    sLog.outString("[BM] auto-start scenario '%s' on host bot %s (online bots=%u)",
                                   scenario, bot->GetName(), onlineBots);
                    ai::TestRegistry::StartTest(this, std::string(scenario));
                }
                // 时间没到就什么都不做：**只跳过"开场景"**，绝不能 return —— 那样会冻住整个 AI
                // （实测：所有 bot 都不动、bm_rule/csv 一行都没有）。下一帧再判断即可。
            }
        }
    }

    // [BOT-ML 2026-10-17] 站长口径"用核心数据"：每 5 秒把核心累计的伤害/治疗【增量】写进 bot_events.csv。
    //   数据源是 Unit::DealDamage / Unit::DealHeal 里对 bot 的累加（isRealPlayer() 判据）；
    //   这里只算增量，所以同一 bot 每次得到的是"这 5 秒的输出/治疗"。
    if (std::getenv("BOT_METRICS"))
    {
        thread_local std::map<ObjectGuid, std::pair<uint64, uint64>> lastFlush;
        thread_local std::map<ObjectGuid, std::pair<uint32, uint32>> lastFlushKd;
        thread_local std::map<ObjectGuid, uint64> lastFlushTaken;
        thread_local std::map<ObjectGuid, uint32> lastFlushCc;
        thread_local std::map<ObjectGuid, uint32> lastFlushUnengaged;
        static uint32 lastFlushMs = 0;
        uint32 nowMs = sWorld.GetCurrentMSTime();
        if (lastFlushMs == 0)
            lastFlushMs = nowMs;
        if (nowMs - lastFlushMs >= 5000)
        {
            lastFlushMs = nowMs;
            uint64 const dmg = bot->botDamageDealt;
            uint64 const heal = bot->botHealingDone;
            auto& prev = lastFlush[bot->GetObjectGuid()];
            if (dmg > prev.first)
                sPlayerbotAIConfig.logEvent(this, "bm_dmg", std::to_string(dmg - prev.first));
            if (heal > prev.second)
                sPlayerbotAIConfig.logEvent(this, "bm_heal", std::to_string(heal - prev.second));
            prev = std::make_pair(dmg, heal);

            // [rewards 2026-10-19] 非坦克承伤（5 秒增量）：离线把“自己 + 坦克”一起扣分
            uint64 const taken = bot->botDamageTaken;
            uint64& prevTaken = lastFlushTaken[bot->GetObjectGuid()];
            if (taken > prevTaken)
                sPlayerbotAIConfig.logEvent(this, "bm_dmg_taken", std::to_string(taken - prevTaken));
            prevTaken = taken;

            // [rewards 2026-10-19] 打醒控制次数（DPS 扣分项）
            uint32 const brokeCc = bot->botBrokeCc;
            uint32& prevCc = lastFlushCc[bot->GetObjectGuid()];
            if (brokeCc > prevCc)
                sPlayerbotAIConfig.logEvent(this, "bm_broke_cc", std::to_string(brokeCc - prevCc));
            prevCc = brokeCc;

            // [rewards 2026-10-19] 打了还没进战斗的怪（乱开怪 / ADD）
            uint32 const unengaged = bot->botUnengagedHits;
            uint32& prevUnengaged = lastFlushUnengaged[bot->GetObjectGuid()];
            if (unengaged > prevUnengaged)
                sPlayerbotAIConfig.logEvent(this, "bm_unengaged_hit", std::to_string(unengaged - prevUnengaged));
            prevUnengaged = unengaged;

            // [rewards 2026-10-19] 击杀 / 死亡增量：奖励函数的"推进进度"与"自己死了"两项原始数据。
            //   灭团不单独记，离线用"同一副本内 30 秒内 >=3 次 bm_deaths"判定（见 kpi_score.ps1）。
            uint32 const kills = bot->botKills;
            uint32 const deaths = bot->botDeaths;
            auto& prevKd = lastFlushKd[bot->GetObjectGuid()];
            if (kills > prevKd.first)
                sPlayerbotAIConfig.logEvent(this, "bm_kills", std::to_string(kills - prevKd.first));
            if (deaths > prevKd.second)
                sPlayerbotAIConfig.logEvent(this, "bm_deaths", std::to_string(deaths - prevKd.second));
            prevKd = std::make_pair(kills, deaths);
        }
    }

    // [rewards 2026-10-19 站长口径] 坦克开怪奖励：
    //   + 开怪本身（一次 pull 加一次分）
    //   - 拉到同一连锁组（spawn_group_linked_group）以外的怪
    //   - 战斗过程中引到新 group 的 ADD
    // 只统计 tank；非坦克由 bm_unengaged_hit 处理。
    Map* botMap = bot->IsInWorld() ? bot->GetMap() : nullptr;
    if (std::getenv("BOT_METRICS") && botMap && botMap->IsDungeon() && PlayerbotAI::IsTank(bot))
    {
        struct TankPullState
        {
            bool inCombat = false;
            uint32 rootGroup = 0;
            std::set<uint32> allowed;
            std::set<uint32> seen;
            uint32 lastCheck = 0;
        };
        thread_local std::map<ObjectGuid, TankPullState> tankPullStates;

        Map* map = botMap;
        uint32 const nowMs = sWorld.GetCurrentMSTime();
        TankPullState& state = tankPullStates[bot->GetObjectGuid()];
        if (nowMs - state.lastCheck >= 500)
        {
            state.lastCheck = nowMs;

        std::set<uint32> groups;
        auto addUnitGroup = [&](Unit* unit)
        {
            if (!unit || !unit->IsInWorld() || !unit->IsAlive() || unit->GetTypeId() != TYPEID_UNIT)
                return;
            uint32 const gid = map->GetSpawnManager().GetGroupIdForObject(unit->GetObjectGuid());
            if (gid)
                groups.insert(gid);
        };

        for (Unit* attacker : bot->getAttackers())
            addUnitGroup(attacker);
        for (auto& ref : bot->getHostileRefManager())
        {
            Unit* hater = ref.getSource() ? ref.getSource()->getOwner() : nullptr;
            addUnitGroup(hater);
        }
        if (Group* group = bot->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->getSource();
                if (!member || !member->IsInWorld())
                    continue;
                for (Unit* attacker : member->getAttackers())
                    addUnitGroup(attacker);
            }
        }

        if (groups.empty())
        {
            state.inCombat = false;
            state.rootGroup = 0;
            state.allowed.clear();
            state.seen.clear();
        }
        else if (!state.inCombat)
        {
            state.inCombat = true;
            state.rootGroup = *groups.begin();
            state.allowed.clear();
            state.allowed.insert(state.rootGroup);
            std::vector<uint32> stack;
            stack.push_back(state.rootGroup);
            while (!stack.empty())
            {
                uint32 const gid = stack.back();
                stack.pop_back();
                SpawnGroup* sg = map->GetSpawnManager().GetSpawnGroup(gid);
                if (!sg)
                    continue;
                for (uint32 linked : sg->GetGroupEntry().LinkedGroups)
                {
                    if (state.allowed.insert(linked).second)
                        stack.push_back(linked);
                }
            }

            state.seen = groups;
            sPlayerbotAIConfig.logEvent(this, "bm_pull_open",
                std::to_string(state.rootGroup) + ":" + std::to_string(groups.size()));
            for (uint32 gid : groups)
            {
                if (!state.allowed.count(gid))
                    sPlayerbotAIConfig.logEvent(this, "bm_pull_extra", std::to_string(gid));
            }
        }
        else
        {
            for (uint32 gid : groups)
            {
                if (state.seen.insert(gid).second && !state.allowed.count(gid))
                    sPlayerbotAIConfig.logEvent(this, "bm_add", std::to_string(gid));
            }
        }
        }
    }

    AiObjectContext* context = aiObjectContext;
    std::string mapString = WorldPosition(bot).isInstance() ? "I" : std::to_string(bot->GetMapId());
    auto pmo = sPerformanceMonitor.start(PERF_MON_TOTAL, "PlayerbotAI::UpdateAI " + mapString, nullptr, bot->GetMapId(), bot->GetInstanceId());
    
    if(aiInternalUpdateDelay > elapsed)
    {
        aiInternalUpdateDelay -= elapsed;
    }
    else
    {
        aiInternalUpdateDelay = 0;
        isWaiting = false;
    }

    // cancel logout in combat
    if (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
    {
        if (sServerFacade.IsInCombat(bot) || (master && sServerFacade.IsInCombat(master) && sServerFacade.GetDistance2d(bot, master) < 30.0f))
        {
            WorldPacket p;
            bot->GetSession()->HandleLogoutCancelOpcode(p);
            TellPlayer(GetMaster(), BOT_TEXT("logout_cancel"));
        }
    }

    // Leontiesh - fix movement desync
    bool botMoving = false;
    if (!bot->IsStopped() || bot->GetMotionMaster()->GetCurrentMovementGeneratorType() != IDLE_MOTION_TYPE) 
        botMoving = true;
    if (!bot->GetMotionMaster()->empty())
        if (MovementGenerator* movgen = bot->GetMotionMaster()->top())
            botMoving = true;


    if (botMoving && !bot->IsBeingTeleported() && bot->IsInWorld())
    {
        isMoving = true;

        GuidPosition lootObject(bot->GetLootGuid(), bot);

        bool shouldRelease = true;

        if (lootObject)
        {
            if (lootObject.IsGameObject() && lootObject.GetGameObjectInfo()->type == GAMEOBJECT_TYPE_FISHINGNODE)
                shouldRelease = false;
            else if (lootObject.GetWorldObject(bot->GetInstanceId()) && bot->GetDistance(lootObject.GetWorldObject(bot->GetInstanceId())) < INTERACTION_DISTANCE)
                shouldRelease = false;

            
            if (Loot* loot = sLootMgr.GetLoot(bot, bot->GetLootGuid()))
            {
                if (lootObject.IsUnit())
                {
                    Unit* unitTarget = (Unit*)loot->GetLootTarget();
                    LootAccess const* lootAccess = reinterpret_cast<LootAccess const*>(unitTarget->m_loot);
                    // If the bot is actually one of the players looting
                    if (!lootAccess->m_playersLooting.contains(bot->GetObjectGuid()))
                    {
                        // You shouldn't release if you aren't looting already
                        shouldRelease = false;
                    }    
                }
                else if (lootObject.IsGameObject())
                {
                    GameObject* gameobjectTarget = (GameObject*)loot->GetLootTarget();
                    LootAccess const* lootAccess = reinterpret_cast<LootAccess const*>(gameobjectTarget->m_loot);
                    // If the bot is actually one of the players looting
                    if (!lootAccess->m_playersLooting.contains(bot->GetObjectGuid()))
                    {
                        // You shouldn't release if you aren't looting already
                        shouldRelease = false;
                    }
                }
                else
                {
                    // If it's not a unit or GO, what looting would this be?
                    // safe to assume you probably shouldn't release
                    shouldRelease = false;
                }
                // release loot if moving and far from object.
                if (shouldRelease)
                {
                    loot->Release(bot);
                }
            }
        }
    }
    else if (isMoving)
    {
        if (!bot->IsTaxiFlying())
            StopMoving();

        isMoving = false;
    }

#ifdef MANGOSBOT_TWO
    if (bot->IsPendingDismount())
        bot->ResolvePendingUnmount();
    else
        bot->ResolvePendingMount();
#endif

    // State edges are observed before early returns. Activity throttling can
    // still wake an already fighting bot when it becomes active again.
    if (sServerFacade.IsInCombat(bot) && !AllowActivity() && AllowActivity(ALL_ACTIVITY, true))
        ResetAIInternalUpdateDelay();

    // force stop if moving but should not
#ifndef MANGOSBOT_TWO
    if (!bot->IsStopped() && !IsJumping() && !CanMove() && !bot->IsTaxiFlying() && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_FLEEING) && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CONFUSED))
#else
    if (!bot->IsStopped() && !IsJumping() && !CanMove() && !bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FALLING) && !bot->IsTaxiFlying() && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_FLEEING) && !bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CONFUSED) && !bot->IsFreeFlying())
#endif
    {
        StopMoving();
    }

    // land after knockback/jump
    uint32 curTime = sWorld.GetCurrentMSTime();
    if (jumpTime && (jumpTime < curTime || (jumpTime + 10000 < curTime)))
    {
        // might be not needed
        if (GetJumpDestination())
        {
            bot->Relocate(jumpDestination.getX(), jumpDestination.getY(), jumpDestination.getZ());
        }

        // A jump that ends in deep water has no ground impact. Keep the
        // swimming state in the stop packet instead of sending FALL_LAND
        // and clearing all movement flags until the next map update.
        if (GetJumpDestination() && bot->ShouldSwimAtCurrentPosition())
        {
            bool const swimming = bot->HasMovementFlag(MOVEFLAG_SWIMMING);
            bot->m_movementInfo.SetMovementFlags(swimming ? MOVEFLAG_SWIMMING : MOVEFLAG_NONE);
            bot->m_movementInfo.jump = MovementInfo::JumpInfo();
            bot->SetFallInformation(0, bot->GetPositionZ());
            if (!swimming) bot->SetSwim(true);
            WorldPacket stop(MSG_MOVE_STOP);
#ifdef MANGOSBOT_TWO
            stop << bot->GetObjectGuid().WriteAsPacked();
#endif
            stop << bot->m_movementInfo;
            QueuePacket(stop);
            jumpTime = 0;
            fallAfterJump = false;
            ResetJumpDestination();
            bot->InterruptMoving();
        }
        // normal landing
        else if (!fallAfterJump)
        {
            if (bot->HasMovementFlag(MOVEFLAG_SWIMMING)) bot->SetSwim(false);
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FALLINGFAR);

            WorldPacket stop(MSG_MOVE_STOP);
#ifdef MANGOSBOT_TWO
            stop << bot->GetObjectGuid().WriteAsPacked();
#endif
            stop << bot->m_movementInfo;
            QueuePacket(stop);

            bot->m_movementInfo.SetMovementFlags(MOVEFLAG_NONE);
            bot->m_movementInfo.jump = MovementInfo::JumpInfo();

            WorldPacket land(MSG_MOVE_FALL_LAND);
#ifdef MANGOSBOT_TWO
            land << bot->GetObjectGuid().WriteAsPacked();
#endif
            land << bot->m_movementInfo;
            QueuePacket(land);
            sLog.outDetail("%s: Jump: Landed, landTime: %u", bot->GetName(), curTime);

            jumpTime = 0;
            fallAfterJump = false;
            ResetJumpDestination();

            bot->InterruptMoving();
        }
        // falling after hitting something
        else
        {
            //bot->SetFallInformation(0, bot->m_movementInfo.pos.z);
#ifdef MANGOSBOT_ZERO
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_JUMPING);
#else
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FALLING);
#endif
            // use motion master (disabled for now, makes bot move to ceiling it just hit)
            static bool useMoveFall = false;
            if (useMoveFall && bot->GetMotionMaster()->MoveFall())
            {
                jumpTime = 0;
                fallAfterJump = false;
                ResetJumpDestination();
                sLog.outDetail("%s: Jump: MoveFall activated", bot->GetName());
            }
            // simulate falling
            else
            {
                float landingHeight = bot->m_movementInfo.pos.z;
                bot->UpdateAllowedPositionZ(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, landingHeight);

                // calculate fall time
                float gravity = 19.2911f;
                float terminalVelocity = 60.148f;
                float time;

                const float terminal_length = float(terminalVelocity* terminalVelocity) / (2.f* gravity);
                const float terminalFallTime = float(terminalVelocity / gravity);

                float path_length = fabs(bot->m_movementInfo.pos.z - landingHeight);
                if (path_length >= terminal_length)
                    time = (path_length - terminal_length) / terminalVelocity + terminalFallTime;
                else
                    time = sqrtf(2.f * path_length / gravity);

                SetJumpTime(curTime + uint32(time * static_cast<uint32>(IN_MILLISECONDS)) + 1000);
                fallAfterJump = false;
                jumpDestination = WorldPosition(bot->GetMapId(), bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, landingHeight);
                sLog.outDetail("%s: Jump: Falling simulated, height: %f, timeToLand %u", bot->GetName(), landingHeight, jumpTime);
            }
        }
    }

    // cheat options
    if (bot->IsAlive())
    {
        if (HasCheat(BotCheatMask::health))
            bot->SetHealthPercent(100);
        if (HasCheat(BotCheatMask::mana) && bot->GetPowerType() == POWER_MANA)
            bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));
        if (HasCheat(BotCheatMask::power) && bot->GetPowerType() != POWER_MANA)
            bot->SetPower(bot->GetPowerType(), bot->GetMaxPower(bot->GetPowerType()));
        if (HasCheat(BotCheatMask::cooldown))
            bot->RemoveAllCooldowns();
        if (HasCheat(BotCheatMask::movespeed))
        {
            bot->UpdateSpeed(MOVE_WALK, true, 10);
            bot->UpdateSpeed(MOVE_RUN, true, 10);
            bot->UpdateSpeed(MOVE_SWIM, true, 10);
        }
        if (HasCheat(BotCheatMask::breath))
        {
            bot->SetWaterBreathingIntervalMultiplier(0);
        }
        if (HasCheat(BotCheatMask::item) && (bot->getClass() == CLASS_HUNTER || bot->getClass() == CLASS_ROGUE || bot->getClass() == CLASS_WARRIOR))
        {
            uint32 itemId = bot->GetUInt32Value(PLAYER_AMMO_ID);
            if (itemId && bot->GetItemCount(itemId))
            {                
                std::list<Item*> items = AI_VALUE2(std::list<Item*>, "inventory items", this->chatHelper.formatQItem(itemId));

                for (auto item : items)
                {
                    if (bot->getClass() == CLASS_HUNTER && item->GetProto()->SubClass == ITEM_SUBCLASS_WEAPON_THROWN) //Do not replenish thrown weapons for hunters.
                        break;

                    item->SetCount(item->GetProto()->GetMaxStackSize());
                    break;
                }
            }
            else
            {
#ifndef MANGOSBOT_ZERO
                if (!bot->HasAura(46699)) // Thori'dal
                {
                    PlayerbotFactory(bot, bot->GetLevel(), 0).InitAmmo();
                }
#else
                PlayerbotFactory(bot, bot->GetLevel(), 0).InitAmmo();
#endif
            }
        }
    }

    // Alt level sync - level up non-random bots to match master level
    if (sPlayerbotAIConfig.syncAltLevelToMaster && bot->IsAlive() && master && !sRandomPlayerbotMgr.IsRandomBot(bot)
        && bot->GetGroup() && master->GetGroup() && IsSafe(master) && bot->GetGroup()->GetLeaderGuid() == master->GetObjectGuid())
    {
        uint32 botLevel = bot->GetLevel();
        uint32 masterLevel = master->GetLevel();
        uint32 maxLevel = sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL);

        if (botLevel < masterLevel && botLevel < maxLevel)
        {
            bot->GiveLevel(botLevel + 1);
         
            if (sPlayerbotAIConfig.hasLog("bot_events.csv"))
            {
                sPlayerbotAIConfig.logEvent(this, "AltLevelSync", ObjectGuid(),
                    "Leveled from " + std::to_string(botLevel) + " to " + std::to_string(bot->GetLevel()) +
                    " (master: " + std::to_string(masterLevel) + ")");
            }
        }
    }

    if (master && IsSafe(master) && bot->GetDistance(master) < INTERACTION_DISTANCE * 2.5 && master->GetTransport() != bot->GetTransport() && bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE)
    {
        bot->StopMoving();
        if (master->GetTransport() && WorldPosition(bot).isOnTransport(master->GetTransport()))
        {
            master->GetTransport()->AddPassenger(bot);
            // AddPassenger 只写 m_movementInfo（ONTRANSPORT/t_guid/t_pos），不发包；
            // 不补这一条，观察者会一直把 bot 画在岸上，直到下一条 spline。
            bot->SendHeartBeat();
        }
        else if (bot->GetTransport())
        {
            WorldPosition botPos(bot);
            bot->GetTransport()->RemovePassenger(bot);
            bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);
            MANGOS_ASSERT(botPos.fDist(bot) < 500.0f);
        }
    }
    else if (!HasRealPlayerMaster() && !bot->IsBeingTeleported() && bot->GetTransport() && bot->GetMapId() == bot->GetTransport()->GetMapId() && !WorldPosition(bot).isOnTransport(bot->GetTransport()) && !isMovingToTransport)
    {
        if (HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
        {
            TellPlayer(GetMaster(), BOT_TEXT2("Jumping off %transport", (std::map<std::string, std::string>{ {"%transport", std::string(bot->GetTransport()->GetName())} })));
        }

        WorldPosition botPos(bot);
        bot->GetTransport()->RemovePassenger(bot);
        bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);
        MANGOS_ASSERT(botPos.fDist(bot) < 500.0f);
        bot->StopMoving();
    }

    if (bot->GetMapId() == 559 && bot->InArena() && ai::arena_model::Update(this))
        return;
    dpsfsm::Update(this, elapsed, minimal);
}

bool PlayerbotAI::CanMoveDuringFsmCast()
{
    if (ai::magtheridon::CastingAbyssalBanish(bot)) return false;
    if (!IsResurrectingPartyMember()
        && (!bot->IsNonMeleeSpellCasted(false, false, true) || !dpsfsm::OwnsMaintenance(this)))
        return true;
    Reaction const* reaction = reactionEngine ? reactionEngine->GetReaction() : nullptr;
    return reaction && reaction->ShouldInterruptMovement();
}

bool PlayerbotAI::UpdateAIReaction(uint32 elapsed, bool minimal, bool isStunned)
{
    MotionMaster::MovementScope movementOwner(*bot->GetMotionMaster(), MovementOwner::Reaction);
    bool reactionFound;
    std::string mapString = WorldPosition(bot).isInstance() ? "I" : std::to_string(bot->GetMapId());
    auto pmo = sPerformanceMonitor.start(PERF_MON_TOTAL, "PlayerbotAI::UpdateAIReaction " + mapString, nullptr, bot->GetMapId(), bot->GetInstanceId());
    const bool reactionInProgress = reactionEngine->Update(elapsed, minimal, isStunned, reactionFound);
    pmo.reset();

    if(reactionFound)
    {
        // If new reaction found force stop current actions (if required)
        const Reaction* reaction = reactionEngine->GetReaction();
        if(reaction)
        {
            if(reaction->ShouldInterruptCast())
            {
                // [heal 2026-10-19] 同 ReInitCurrentEngine：反应触发也不该掐掉"目标依然缺血"的治疗
                InterruptSpell(true, /*keepUsefulHeals*/ true);
            }

            if (reaction->ShouldInterruptMovement())
            {
                if (bottrace::Enabled(bot))
                    sLog.outError("[BOT-REACTION-STOP] tick=%u guid=%u inst=%u action=%s spline=%u done=%u",WorldTimer::getMSTime(),bot->GetGUIDLow(),bot->GetInstanceId(),reaction->GetAction()->getName().c_str(),bot->movespline->GetId(),uint32(bot->movespline->Finalized()));
                StopMoving();
            }
        }
    }

    return reactionInProgress;
}

// [2026-11-19 站长口径·S2] 坦克朝向锚点节流日志（每只 bot 每 5 秒一条，便于下一轮验证）：
//   anchor=victim|target 说明这次朝向修正朝的是谁；victim/current 是两者的 GUID low；
//   indist=1 表示 victim 在近战距离内（或它正在打我）。
static void NoteTankFacing(Player* bot, bool anchorVictim, Unit* victim, Unit* current)
{
    if (!bot || !PlayerbotAI::IsTank(bot)) return;
    static thread_local std::map<uint32, uint32> s_faceLogAt;   // guid → 上次打印 ms（按地图线程隔离）
    uint32 const rawNow = WorldTimer::getMSTime();
    uint32 const now = rawNow ? rawNow : 1;
    uint32& last = s_faceLogAt[bot->GetGUIDLow()];
    if (last && WorldTimer::getMSTimeDiff(last, now) < 5000) return;
    last = now;
    sLog.outError("[TANK-FACE] bot=%u anchor=%s victim=%u current=%u indist=%u",
        bot->GetGUIDLow(), anchorVictim ? "victim" : "target",
        victim ? victim->GetGUIDLow() : 0u, current ? current->GetGUIDLow() : 0u,
        victim && bot->CanReachWithMeleeAttack(victim) ? 1 : 0);
}

void PlayerbotAI::UpdateFaceTarget(uint32 elapsed, bool minimal)
{
    faceTargetUpdateDelay = faceTargetUpdateDelay > elapsed ? faceTargetUpdateDelay - elapsed : 0U;
    if (faceTargetUpdateDelay <= 0U)
    {
        // Only update the target facing when in combat
        if (IsStateActive(BotState::BOT_STATE_COMBAT))
        {
            // Don't update facing if bot is moving
            if (!sServerFacade.isMoving(bot) && !bot->isMovingOrTurning())
            {
                AiObjectContext* context = GetAiObjectContext();
                Unit* target = bot->GetPlayerbotAI()->GetUnit(AI_VALUE(ObjectGuid, "current target"));
                // [2026-11-19 站长口径·S2] 朝向锚点优先 victim：以前只朝 `current target`，
                //   坦克一切目标/被点名就转向新目标，正在打它的 boss 就落到背后（露背）。
                //   可用 victim = 活着 + （在我近战距离内 或 正在攻击我）；没有可用 victim 才退回 current target。
                Unit* victim = bot->GetVictim();
                bool const victimUsable = victim && victim->IsAlive() && victim->IsInWorld()
                    && (bot->CanReachWithMeleeAttack(victim) || victim->GetVictim() == bot)
                    && ai::kargath::AllowsTarget(bot, victim);
                Unit* anchor = victimUsable ? victim : target;
                if (IsTank(bot))
                    if (Unit* boss = ai::kargath::ActiveBoss(bot))
                        if (!anchor || !ai::kargath::AllowsTarget(bot, anchor)
                            || ai::kargath::DeferRearPickup(bot, anchor))
                            anchor = boss;
                if (anchor && !ai::kargath::AllowsTarget(bot, anchor))
                    anchor = nullptr;
                if(anchor)
                {
                    // A distant target can already be in front. Range must not force another facing packet.
                    bool const facing = bot->HasInArc(anchor, CAST_ANGLE_IN_FRONT);
                    if (!facing && !dpsfsm::KeepTankFacing(bot, anchor))
                    {
                        if (!sServerFacade.UnitIsDead(bot) &&
                            !sServerFacade.IsFrozen(bot) &&
                            !sServerFacade.IsCharmed(bot) &&
                            !bot->IsPolymorphed() &&
                            !bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST) &&
                            !bot->IsBeingTeleported() &&
                            !bot->HasAuraType(SPELL_AURA_MOD_CONFUSE) &&
                            !bot->HasAuraType(SPELL_AURA_MOD_STUN) &&
                            !bot->IsTaxiFlying() &&
                            !bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
                        {
                            sServerFacade.SetFacingTo(bot, anchor);
                            bot->SetInFront(anchor);
                            WorldPacket data(MSG_MOVE_SET_FACING);
                            data << bot->GetPackGUID();
                            data << bot->m_movementInfo;
                            bot->GetMover()->SendMessageToSetExcept(data, bot);
                            NoteTankFacing(bot, victimUsable, victim, target);
                        }
                    }
                }
            }
        }

        faceTargetUpdateDelay = minimal ? sPlayerbotAIConfig.reactDelay * 10 : sPlayerbotAIConfig.reactDelay * 5;
    }
}

void PlayerbotAI::SetActionDuration(const Action* action)
{
    if (action)
    {
        if(action->IsReaction())
        {
            reactionEngine->SetReactionDuration(action);
        }
        else
        {
            SetAIInternalUpdateDelay(action->GetDuration());
        }
    }
}

void PlayerbotAI::SetActionDuration(uint32 duration)
{
    SetAIInternalUpdateDelay(duration);
}

const Action* PlayerbotAI::GetLastExecutedAction(BotState state) const
{
    const Engine* engine = engines[(uint8)state];
    if(engine)
    {
        return engine->GetLastExecutedAction();
    }

    return nullptr;
}

std::string PlayerbotAI::GetLastAction(BotState state)
{
    Engine* engine = engines[(uint8)state];
    if (engine)
    {
        return engine->GetLastAction();
    }

    return "";
}

std::string PlayerbotAI::GetLastExecutedActionName(BotState state)
{
    const Action* action = GetLastExecutedAction(state);
    if (action)
    {
        return const_cast<Action*>(action)->getName();
    }

    return "";
}

std::string PlayerbotAI::GetLastActionDecision(BotState state)
{
    // The engine's lastAction is a tick log joined by '|'; the final segment is the decision taken.
    std::string log = GetLastAction(state);

    size_t pos = log.find_last_of('|');
    std::string segment = (pos == std::string::npos) ? log : log.substr(pos + 1);

    size_t begin = segment.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos)
    {
        return "";
    }

    size_t end = segment.find_last_not_of(" \t\r\n");
    return segment.substr(begin, end - begin + 1);
}

void PlayerbotAI::SetActionHistorySize(uint32 size)
{
    actionHistorySize = size;

    if (!size)
        actionHistory.clear();
    else
        while (actionHistory.size() > size)
            actionHistory.pop_front();
}

void PlayerbotAI::RecordActionHistory(Action* action, bool executed, bool reaction, uint32 elapsedMs)
{
    if (!actionHistorySize || !action)
        return;

    ActionHistoryEntry entry;
    entry.tick = aiTick;
    entry.timeMs = WorldTimer::getMSTime();
    entry.elapsedMs = elapsedMs;
    entry.action = action->getName();
    entry.executed = executed;
    entry.reaction = reaction;
    entry.targetCounter = aiObjectContext->GetValue<ObjectGuid>("current target")->Get().GetCounter();

    WorldPosition pos(bot);
    entry.x = pos.getX();
    entry.y = pos.getY();
    entry.z = pos.getZ();
    entry.mapId = pos.getMapId();

    actionHistory.push_back(entry);

    while (actionHistory.size() > actionHistorySize)
        actionHistory.pop_front();
}

bool ActionHistoryListener::Before(Action* action, const Event& event)
{
    startMs = WorldTimer::getMSTime();
    return true;
}

void ActionHistoryListener::After(Action* action, bool executed, const Event& event)
{
    ai->RecordActionHistory(action, executed, reaction, WorldTimer::getMSTimeDiff(startMs, WorldTimer::getMSTime()));
}

bool PlayerbotAI::IsImmuneToSpell(uint32 spellId) const
{
    for (std::list<uint32>::iterator i = sPlayerbotAIConfig.immuneSpellIds.begin(); i != sPlayerbotAIConfig.immuneSpellIds.end(); ++i)
    {
        if (spellId == (*i))
        {
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::IsInPve()
{
    return !IsInPvp() && !IsInRaid();
}

bool PlayerbotAI::IsInPvp()
{
    if (IsSafe(bot))
    {
        const bool inDuel = bot->duel && bot->duel->opponent;
        if (!inDuel)
        {
            const bool inBattleground = bot->InBattleGround();
            bool inArena = false;
#ifndef MANGOSBOT_ZERO
            inArena = bot->InArena();
#endif
            if (!inBattleground && !inArena)
            {
                AiObjectContext* context = aiObjectContext;
                const bool isPlayerNear = AI_VALUE(bool, "has enemy player targets");
                if (!isPlayerNear)
                {
                    return false;
                }
            }
        }

        return true;
    }

    return false;
}

bool PlayerbotAI::IsInRaid()
{
    bool inRaidFight = false;
    if (IsSafe(bot) && bot->IsInWorld())
    {
        const Map* map = bot->GetMap();
        if (map && (map->IsDungeon() || map->IsRaid()))
        {
            inRaidFight = true;
        }
        else if (!IsInPvp() && GetState() == BotState::BOT_STATE_COMBAT)
        {
            AiObjectContext* context = GetAiObjectContext();
            const std::list<ObjectGuid>& attackers = AI_VALUE(std::list<ObjectGuid>, "attackers");
            for (const ObjectGuid& attackerGuid : attackers)
            {
                Creature* creature = GetCreature(attackerGuid);
                if (creature)
                {
                    const CreatureInfo* creatureInfo = creature->GetCreatureInfo();
                    if (creatureInfo)
                    {
                        if (ai::combatrank::Rank(creature) == CREATURE_ELITE_WORLDBOSS)
                        {
                            inRaidFight = true;
                            break;
                        }
                    }
                }
            }
        }
    }

    return inRaidFight;
}

PlayerTalentSpec PlayerbotAI::GetTalentSpec()
{
    return aiObjectContext->GetValue<PlayerTalentSpec>("talent spec")->Get();
}

void PlayerbotAI::UpdateTalentSpec(PlayerTalentSpec spec)
{
    if(spec == PlayerTalentSpec::TALENT_SPEC_INVALID)
    {
        int talentsTab = 0;
        if(bot->GetLevel() < 10)
        {
            switch (bot->getClass())
            {
                case CLASS_MAGE:
                {
                    talentsTab = 1;
                    break;
                }

                case CLASS_PALADIN:
                {
                    talentsTab = 0;
                    break;
                }

                case CLASS_PRIEST:
                {
                    talentsTab = 1;
                    break;
                }
            }
        }
        else
        {
            talentsTab = AiFactory::GetPlayerSpecTab(bot);
        }

        spec = PlayerTalentSpec(((bot->getClass() * 3) - 2) + talentsTab);
    }

    aiObjectContext->GetValue<PlayerTalentSpec>("talent spec")->Set(spec);
}

bool PlayerbotAI::CanEnterArea(const AreaTrigger* area)
{
    if (sRandomPlayerbotMgr.IsRandomBot(GetBot()))
    {
        DungeonPersistentState* state = bot->GetBoundInstanceSaveForSelfOrGroup(area->target_mapId);
        Map* map = sMapMgr.FindMap(area->target_mapId, state ? state->GetInstanceId() : 0);
        const MapEntry* mapEntry = sMapStore.LookupEntry(area->target_mapId);

        // check if this account try to abuse reseting instance
#ifdef MANGOSBOT_ZERO
        if (mapEntry->IsNonRaidDungeon())
#elif MANGOSBOT_ONE
        if (mapEntry->IsNonRaidDungeon() && ((map && map->GetDifficulty() == DUNGEON_DIFFICULTY_NORMAL) || (bot->GetDifficulty() == DUNGEON_DIFFICULTY_NORMAL)))
#else
        if (mapEntry->IsNonRaidDungeon() && ((map && map->GetDifficulty() == DUNGEON_DIFFICULTY_NORMAL) || (bot->GetDifficulty(false) == DUNGEON_DIFFICULTY_NORMAL)))
#endif
        {
            if (!bot->CanEnterNewInstance(state ? state->GetInstanceId() : 0))
            {
                return false;
            }
        }

        // Map's state check
        if (map && map->IsDungeon())
        {
            // cannot enter if the instance is full (player cap), GMs don't count, must not check when teleporting around the same map
            if (bot->GetMapId() != area->target_mapId)
            {
                if (((DungeonMap*)map)->GetPlayersCountExceptGMs() >= ((DungeonMap*)map)->GetMaxPlayers())
                {
                    return false;
                }

                // In Combat check
                if (map && map->GetInstanceData() && map->GetInstanceData()->IsEncounterInProgress())
                {
                    return false;
                }

                // Bind Checks
#ifdef MANGOSBOT_ZERO
                InstancePlayerBind* pBind = bot->GetBoundInstance(area->target_mapId);
#elif MANGOSBOT_ONE
                InstancePlayerBind* pBind = bot->GetBoundInstance(area->target_mapId, bot->GetDifficulty());
#else
                InstancePlayerBind* pBind = bot->GetBoundInstance(area->target_mapId, bot->GetDifficulty(mapEntry->IsRaid()));
#endif
                if (pBind && pBind->perm && pBind->state != state)
                {
                    return false;
                }

                if (pBind && pBind->perm && pBind->state != map->GetPersistentState())
                {
                    return false;
                }
            }
        }

        return true;
    }

    return false;
}

void PlayerbotAI::Unmount()
{
    bot->RemoveSpellsCausingAura(SPELL_AURA_MOUNTED);
    if ((bot->IsMounted() || bot->GetMountID()) && !bot->IsTaxiFlying())
    {
        bot->Unmount();
        bot->UpdateSpeed(MOVE_RUN, true);
        bot->UpdateSpeed(MOVE_RUN, false);

        if (bot->IsFlying())
        {
            bot->GetMotionMaster()->MoveFall();
            if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
                bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_LEVITATING);
        }
    }
}

bool PlayerbotAI::IsStateActive(BotState state) const
{
    return currentEngine == engines[(uint8)state];
}

time_t PlayerbotAI::GetCombatStartTime() const
{
    return aiObjectContext->GetValue<time_t>("combat start time")->Get();
}

void PlayerbotAI::OnCombatStarted()
{
    if(!IsStateActive(BotState::BOT_STATE_COMBAT))
    {
        if (CancelSoulPortal(bot, true))
        {
            SpellInterrupted(partysupply::SoulwellSpell);
            SetAIInternalUpdateDelay(0);
        }

        // Reset the combat start timestamp, unless Reset() kept it because the bot never left combat
        if (!aiObjectContext->GetValue<time_t>("combat start time")->Get())
            aiObjectContext->GetValue<time_t>("combat start time")->Set(time(0));

        // Update stay position on location when combat starts
        if (HasStrategy("stay", BotState::BOT_STATE_COMBAT) && !HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT))
        {
            aiObjectContext->GetValue<PositionEntry>("pos", "stay")->Set(PositionEntry(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId()));
        }

        // Stop follow movement on combat start
        if (!(HasStrategy("follow", BotState::BOT_STATE_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_COMBAT)) &&
            (HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)))
        {
            StopMoving();
        }

        aiObjectContext->GetValue<std::list<ObjectGuid>>("attackers", 1)->Reset();
        aiObjectContext->GetValue<bool>("has attackers")->Reset();

        ChangeEngine(BotState::BOT_STATE_COMBAT);
        if (bot->IsSitState())
        {
            ResetAIInternalUpdateDelay();
        }
    }
}

bool PlayerbotAI::CanEndCombat()
{
    // A member can drop its personal combat flag while the party is still
    // fighting. Likewise a new pending pull owns its opening until it starts.
    if (dpsfsm::PartyInCombat(bot, false)) return false;
    PullStrategy* pull = PullStrategy::Get(this);
    return !pull || !pull->IsPullPendingToStart();
}

void PlayerbotAI::OnCombatEnded()
{
    if (!CanEndCombat()) return;
    ai::the_eye_kaelthas::Forget(this);
    ai::void_reaver::Forget(this);
    if (partyInCombat || !IsStateActive(BotState::BOT_STATE_NON_COMBAT))
    {
        ai::the_eye_kaelthas::RestoreAfterTransition(bot);
        // Finished combat must release the pull target/multiplier and chase
        // generators before the lower-priority default follow can run again.
        if (PullStrategy* pull = PullStrategy::Get(this))
            if (pull->HasPullStarted() && !pull->IsPullPendingToStart())
            {
                PullEndAction end(this);
                Event event("combat ended");
                end.Execute(event);
            }
        ReleaseEndedCombatMovement();
        ResetTrackedMovement();
        meleeEscapeMovement = {};
        combatFollowTarget.Clear();
        reactionEngine->Reset();
        isWaiting = false;
        AiObjectContext* context = aiObjectContext;
        RESET_AI_VALUE(LastMovement&, "last movement");
        RESET_AI_VALUE(ObjectGuid, "old target");
        RESET_AI_VALUE(ObjectGuid, "current target");
        RESET_AI_VALUE(ObjectGuid, "attack target");
        RESET_AI_VALUE(ObjectGuid, "dps target");
        RESET_AI_VALUE(ObjectGuid, "pull target");
        RESET_AI_VALUE(ObjectGuid, "follow target");
        CancelPlayerPullFollow();

        // Reset the combat start timestamp
        aiObjectContext->GetValue<time_t>("combat start time")->Set(0);

        // Stop following on combat end
        if ((HasStrategy("follow", BotState::BOT_STATE_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_COMBAT)) &&
            !(HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)))
        {
            StopMoving();
        }

        ChangeEngine(BotState::BOT_STATE_NON_COMBAT);
        ResetAIInternalUpdateDelay();
    }
}

void PlayerbotAI::ReleaseEndedCombatMovement()
{
    auto& motion = *bot->GetMotionMaster();
    MovementGenerator const* current = motion.GetCurrent();
    // A newer command/mechanic has replaced the old generator. Never stop it.
    if (endedCombatMovement && endedCombatMovement != current)
    {
        endedCombatMovement = nullptr;
        return;
    }
    auto const owners = { MovementOwner::Ordinary, MovementOwner::Follow, MovementOwner::Combat,
        MovementOwner::Stay, MovementOwner::Opening, MovementOwner::Pullback, MovementOwner::ManualPullback,
        MovementOwner::Arena, MovementOwner::Formation, MovementOwner::Seat, MovementOwner::Mechanic,
        MovementOwner::Reaction, MovementOwner::TrackedCone, MovementOwner::CastAvoidance,
        MovementOwner::AuraSeparation, MovementOwner::Escape, MovementOwner::MeleeEscape, MovementOwner::ManualPull };
    if (endedCombatMovement && bot->movespline->GetId() != endedCombatSpline)
        for (MovementOwner owner : owners)
            if (motion.OwnsBotMovement(owner))
            {
                // Also distinguish a newly owned spline if its generator
                // happens to reuse the same allocator address.
                endedCombatMovement = nullptr;
                return;
            }
    bool pending = false;
    for (MovementOwner owner : owners)
    {
        motion.StopOwnedBotMovement(owner);
        if (motion.OwnsBotMovement(owner)) pending = true;
    }
    if (pending)
    {
        // Root/stun/knockback may refuse the stop. Keep its identity and owner
        // until a later safe update, rather than orphaning a live generator.
        endedCombatMovement = current;
        endedCombatSpline = bot->movespline->GetId();
        return;
    }
    if (endedCombatMovement && motion.GetCurrent() == current)
    {
        // Core resumption can change a spline id and invalidate bot ownership.
        // The generator is still the old one; physical controls remain binding.
        if (!CanMove()) return;
        StopMoving();
        if (motion.GetCurrent() == current && motion.GetCurrentMovementGeneratorType() != IDLE_MOTION_TYPE) return;
    }
    endedCombatMovement = nullptr;
    motion.ResetBotMovement();
}

void PlayerbotAI::UpdateCombatState()
{
    bool const fighting = dpsfsm::PartyInCombat(bot, false);
    bool const personal = sServerFacade.IsInCombat(bot);
    if (bot->IsAlive() && !IsRealPlayer())
    {
        if (endedCombatMovement)
        {
            PullStrategy* pull = PullStrategy::Get(this);
            if (fighting || (pull && pull->IsPullPendingToStart())) endedCombatMovement = nullptr;
            else ReleaseEndedCombatMovement();
        }
        if (fighting && (!partyInCombat || IsStateActive(BotState::BOT_STATE_NON_COMBAT)))
        {
            if (!partyInCombat) combatFollowTarget.Clear();
            tankWaitForGroupStart = tankWaitForGroupResumeAt = 0;
            reactionEngine->Reset();
            isWaiting = false;
            PullStrategy* pull = PullStrategy::Get(this);
            bool const opening = pull && (pull->IsPullPendingToStart() || pull->HasPullStarted());
            // Combat arrival is a single trip to the formation position at
            // engagement, never a persistent follow strategy that drags the
            // party after a moving leader. Keep noncombat commands intact.
            if (bot->GetGroup() && !IsGroupLeader())
            {
                ChangeStrategy("-follow", BotState::BOT_STATE_COMBAT);
                if (!opening)
                {
                    ChangeStrategy("-stay", BotState::BOT_STATE_COMBAT);
                    for (MovementOwner owner : { MovementOwner::Ordinary, MovementOwner::Follow,
                        MovementOwner::Combat, MovementOwner::Opening, MovementOwner::Pullback, MovementOwner::Reaction })
                        bot->GetMotionMaster()->StopOwnedBotMovement(owner);
                    // Re-entering the combat engine after Reset is not a new
                    // engagement and must not replace or revive this waypoint.
                    if (!partyInCombat && !ai::hyjal::HoldingGate(bot))
                    {
                        Unit* target = GetFollowTarget();
                        Formation* formation = aiObjectContext->GetValue<Formation*>("formation")->Get();
                        if (target && target->IsPlayer() && target != bot && target->IsAlive()
                            && target->IsInWorld() && target->IsInMap(bot)
                            && static_cast<Player*>(target)->GetGroup() == bot->GetGroup() && formation)
                        {
                            WorldLocation const position = formation->GetLocation();
                            if (!Formation::IsNullLocation(position) && position.mapid == bot->GetMapId())
                            {
                                combatFollowTarget = target->GetObjectGuid();
                                combatFollowPosition = position;
                                combatFollowInstance = bot->GetInstanceId();
                                sLog.outError("[COMBAT-ARRIVAL] bot=%u phase=captured target=%u point=%.2f,%.2f,%.2f",
                                    bot->GetGUIDLow(), target->GetGUIDLow(), position.coord_x, position.coord_y, position.coord_z);
                            }
                        }
                    }
                }
            }
            OnCombatStarted();
            ResetAIInternalUpdateDelay();
        }
        else if (!fighting && partyInCombat)
        {
            PullStrategy* pull = PullStrategy::Get(this);
            // Defer this edge until the newly accepted opening has released it.
            if (pull && pull->IsPullPendingToStart()) return;
            OnCombatEnded();
        }
    }
    if (personal != inCombat) ResetAIInternalUpdateDelay();
    inCombat = personal;
    partyInCombat = fighting;
}

bool PlayerbotAI::UpdateCombatFollow()
{
    auto& motion = *bot->GetMotionMaster();
    auto release = [&](char const* reason)
    {
        if (combatFollowTarget && motion.OwnsBotMovement(MovementOwner::Follow))
            motion.StopOwnedBotMovement(MovementOwner::Follow);
        if (combatFollowTarget)
            sLog.outError("[COMBAT-ARRIVAL] bot=%u phase=%s", bot->GetGUIDLow(), reason);
        combatFollowTarget.Clear();
        return false;
    };
    if (!combatFollowTarget) return false;
    if (ai::hyjal::HoldingGate(bot)) return release("gate");
    PullStrategy* pull = PullStrategy::Get(this);
    if (!partyInCombat || !bot->IsAlive() || IsRealPlayer() || bot->HasCharmer()
        || HasStrategy("stay", BotState::BOT_STATE_COMBAT) || HasStrategy("guard", BotState::BOT_STATE_COMBAT)
        || IsFollowingPlayerPull() || (pull && pull->HasTarget())
        || partypos::MechanicOwnsPosition(bot) || partypos::TankWallAssigned(bot)
        || partypos::TacticalSpreadAssigned(bot)
        || (partypos::SeatActiveProvider() && partypos::SeatActiveProvider()(bot))) return release("cancelled");
    // An acquired live enemy is handled by the existing combat approach and
    // rotation, including a tank collecting away from the group leader.
    if (Unit* enemy = bot->GetVictim(); enemy && enemy->IsAlive() && enemy->IsInMap(bot)) return release("engaged");
    Unit* target = GetFollowTarget();
    if (!target || !target->IsPlayer() || target == bot || !target->IsAlive() || !target->IsInWorld()
        || !target->IsInMap(bot) || !bot->GetGroup()
        || static_cast<Player*>(target)->GetGroup() != bot->GetGroup()
        || target->GetObjectGuid() != combatFollowTarget
        || bot->GetMapId() != combatFollowPosition.mapid || bot->GetInstanceId() != combatFollowInstance)
        return release("invalid");
    float const x = combatFollowPosition.coord_x, y = combatFollowPosition.coord_y, z = combatFollowPosition.coord_z;
    if (partypos::ReachedPoint2d(bot, x, y, 1.5f)) return release("arrived");
    if (!CanMove() || !CanMoveDuringFsmCast()) return false;
    // Keep an admitted path running instead of rebuilding it around the leader
    // every tick. Combat casts and higher-priority movement can still stop it.
    if (motion.OwnsBotMovement(MovementOwner::Follow) && !bot->movespline->Finalized()) return true;
    std::vector<ai::pullback::Point> checked;
    if (!ai::pullback::MoveAllowed(bot, x, y, z, &checked) || checked.size() < 2) return false;
    MotionMaster::MovementScope scope(motion, MovementOwner::Follow);
    if (!motion.CanChangeMovement()) return release("superseded");
    std::vector<G3D::Vector3> path;
    for (auto const& point : checked) path.emplace_back(point.x, point.y, point.z);
    motion.MovePath(path, FORCED_MOVEMENT_RUN, false, false);
    if (!motion.OwnsBotMovement(MovementOwner::Follow) || bot->movespline->Finalized()) return false;
    return true;
}

void PlayerbotAI::OnDeath()
{
    ai::the_eye_kaelthas::Forget(this);
    ai::void_reaver::Forget(this);
    combatFollowTarget.Clear();
    MotionMaster::MovementScope nativeMovement(*bot->GetMotionMaster(), MovementOwner::Native);
    bot->GetMotionMaster()->ResetBotMovement();
    ResetTrackedMovement();
    if (!IsStateActive(BotState::BOT_STATE_DEAD) && !sServerFacade.IsAlive(bot))
    {
        StopMoving();

        Player* master = GetMaster();
        AiObjectContext* context = aiObjectContext;
        if (!HasActivePlayerMaster() && !bot->InBattleGround())
        {

            SET_AI_VALUE(uint32, "death count", AI_VALUE(uint32, "death count") + 1);

            if (sPlayerbotAIConfig.hasLog("deaths.csv"))
            {
                WorldPosition botPos(bot);

                std::ostringstream out;
                out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
                out << bot->GetName() << ",";
                out << std::fixed << std::setprecision(2);

                out << std::to_string(bot->getRace()) << ",";
                out << std::to_string(bot->getClass()) << ",";
                float subLevel = ((float)bot->GetLevel() + ((float)bot->GetUInt32Value(PLAYER_XP) / (float)bot->GetUInt32Value(PLAYER_NEXT_LEVEL_XP)));

                out << subLevel << ",";

                botPos.printWKT(out);

                AiObjectContext* context = GetAiObjectContext();

                Unit* ctarget = bot->GetPlayerbotAI()->GetUnit(AI_VALUE(ObjectGuid, "current target"));

                if (ctarget)
                {
                    out << "\"" << ctarget->GetName() << "\"," << ctarget->GetLevel() << "," << ctarget->GetHealthPercent() << ",";
                }
                else
                    out << "\"none\",0,100,";

                std::list<ObjectGuid> targets = AI_VALUE_LAZY(std::list<ObjectGuid>, "all targets");

                out << "\"";

                uint32 adds = 0;

                for (auto target : targets)
                {
                    if (!target.IsCreature())
                        continue;

                    Unit* unit = GetUnit(target);
                    if (!unit)
                        continue;

                    if (unit->GetVictim() != bot)
                        continue;

                    if (unit == ctarget)
                        continue;

                    out << unit->GetName() << "(" << unit->GetLevel() << ")";

                    adds++;
                }

                out << "\"," << std::to_string(adds);

                sPlayerbotAIConfig.log("deaths.csv", out.str().c_str());
            }
        }

        SET_AI_VALUE(ObjectGuid, "current target", ObjectGuid());
        SET_AI_VALUE(ObjectGuid, "enemy player target", ObjectGuid());
        SET_AI_VALUE(ObjectGuid, "pull target", ObjectGuid());
        SET_AI_VALUE(ObjectGuid, "attack target", ObjectGuid());
        SET_AI_VALUE(LootObject, "loot target", LootObject());
        SET_AI_VALUE(time_t, "combat start time", 0);
        SET_AI_VALUE2(time_t, "manual time", "dungeon resurrection check", 0);
        SET_AI_VALUE2(bool, "manual bool", "enemies near corpse", false);
        SET_AI_VALUE2(bool, "manual bool", "enemies near graveyard", false);
        ChangeEngine(BotState::BOT_STATE_DEAD);
    }
}

void PlayerbotAI::OnResurrected()
{
    if (IsStateActive(BotState::BOT_STATE_DEAD) && sServerFacade.IsAlive(bot))
    {
        ai::the_eye_kaelthas::RestoreAfterTransition(bot);
        // Stop following on resurrected
        if ((HasStrategy("follow", BotState::BOT_STATE_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_COMBAT)) &&
            !(HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) || HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)))
        {
            StopMoving();
        }

        ChangeEngine(BotState::BOT_STATE_NON_COMBAT);
    }
}

void PlayerbotAI::HandleCommands()
{
    ExternalEventHelper helper(aiObjectContext);
    std::list<ChatCommandHolder> delayed;
    while (!chatCommands.empty())
    {
        ChatCommandHolder holder = chatCommands.front();
        time_t checkTime = holder.GetTime();
        if (checkTime && time(0) < checkTime)
        {
            delayed.push_back(holder);
            chatCommands.pop();
            continue;
        }

        std::string command = holder.GetCommand();
        Player* owner = holder.GetOwner();
        if (command == "summon")
        {
            SummonAction summon(this);
            Event event("summon", "", owner);
            summon.Execute(event);
        }
        else if (command == "pullback" || command == "position pullback"
            || command.compare(0, 18, "position pullback ") == 0)
        {
            ai::PositionAction action(this);
            Event event("position", command == "pullback" ? "pullback" : command.substr(9), owner);
            event.SetPullTarget(holder.GetPullTarget());
            event.SetCommandIdentity(holder.GetCommandId(), holder.GetCommandPart());
            action.Execute(event);
        }
        else if (command.compare(0, 12, "party table ") == 0)
        {
            // Keep only the requester's GUID in the chat queue; resolve it here
            // on the bot's map thread before checking party, combat and cooldowns.
            uint64 requesterGuid = 0;
            uint64 deadline = 0;
            uint32 mapId = 0, instanceId = 0;
            std::istringstream input(command.substr(12));
            if (input >> requesterGuid >> deadline >> mapId >> instanceId)
            {
                Player* requester = bot->GetMap()->GetPlayer(ObjectGuid(requesterGuid));
                if (time(nullptr) < time_t(deadline) && bot->GetMapId() == mapId && bot->GetInstanceId() == instanceId
                    && partysupply::InParty(bot, requester)
                    && (bot->IsInCombat() || requester->IsInCombat()
                        || bot->IsNonMeleeSpellCasted(false, false, true) || bot->HasGCD(nullptr)))
                {
                    delayed.push_back(ChatCommandHolder(command, nullptr, holder.GetType(), time(nullptr) + 1));
                    chatCommands.pop();
                    continue;
                }
                if (time(nullptr) >= time_t(deadline) || bot->GetMapId() != mapId || bot->GetInstanceId() != instanceId)
                    requester = nullptr;
                bool const openingPrep = partysupply::OpeningWindow(bot);
                bool const started = !openingPrep && partysupply::TryTable(this, requester);
                if (requester && requester->GetGroup() == bot->GetGroup())
                    TellPlayerNoFacing(requester,
                        openingPrep ? "开怪准备已开始，餐桌应在脱战整备阶段使用。"
                            : (started ? "正在召唤餐桌。" : "餐桌未能施放，请确认脱战、材料和冷却。"),
                        PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
            }
        }
        else if (command == "pull" && bot->GetMapId() == 548 && encountergroup::BeginLurkerFishing(bot, owner))
        {
            // The pool has no hostile selection until a bobber summons the boss.
        }
        else if (command == "pull" || command.compare(0, 5, "pull ") == 0
            || command == "push" || command.compare(0, 5, "push ") == 0)
        {
            std::string const verb = command.substr(0, 4);
            // Handle an explicit pull on the owning thread, without waiting
            // for another reaction scan and its find/start round trip.
            std::string const marked = verb + " rti";
            bool const rti = command == marked || command.compare(0, 9, marked + " ") == 0;
            std::string const source = rti ? marked : verb;
            std::string const param = command.size() > source.size() ? command.substr(source.size() + 1) : "";
            Event event(source, param, owner);
            event.SetCommandIdentity(holder.GetCommandId(), holder.GetCommandPart());
            if (!rti) event.SetPullTarget(holder.GetPullTarget());
            DoSpecificAction(rti ? "pull rti target" : "pull my target", event, true);
        }
        else if (!helper.ParseChatCommand(command, owner) && holder.GetType() == CHAT_MSG_WHISPER)
        {
            //ostringstream out; out << "Unknown command " << command;
            //TellPlayer(out);
            //helper.ParseChatCommand("help");
        }

        chatCommands.pop();
        if (bot->IsBeingTeleported() || !bot->IsInWorld())
            break;
    }

    for (std::list<ChatCommandHolder>::iterator i = delayed.begin(); i != delayed.end(); ++i)
    {
        chatCommands.push(*i);
    }
}

void PlayerbotAI::RunOnOwningThread(Player* target, std::function<void(Player*)> action)
{
    if (!target || !action)
        return;

    // IsSafe() bundles the same-map/same-instance check and excludes targets that are mid-teleport,
    // so when it holds we are on the target's own thread and can run inline.
    if (target->IsInWorld() && IsSafe(target))
    {
        action(target);
        return;
    }

    // The target belongs to another map: defer to the world thread. The action must not
    // trust the raw pointer, so the target is resolved again by guid when it runs.
    ObjectGuid targetGuid = target->GetObjectGuid();
    sWorld.GetMessager().AddMessage([targetGuid, action](World* /*world*/)
    {
        Player* p = sObjectAccessor.FindPlayer(targetGuid);
        if (p && p->IsInWorld() && !p->IsBeingTeleported())
            action(p);
    });
}

bool PlayerbotAI::SendSummonRequest(Player* summoner, Player* target)
{
    if (!summoner)
        return false;

    float x, y, z;
    summoner->GetPosition(x, y, z);
    return SendSummonRequest(summoner, target, summoner->GetMapId(), x, y, z);
}

bool PlayerbotAI::SendSummonRequest(Player* summoner, Player* target, uint32 mapId, float x, float y, float z)
{
    if (!summoner || !target || !target->GetSession())
        return false;

    // The normal summon response path (WorldSession::HandleSummonResponseOpcode) refuses dead or
    // in-combat players, so let the caller fall back to a direct teleport in those cases.
    if (!target->IsAlive() || target->IsInCombat())
        return false;

    target->SetSummonPoint(mapId, x, y, z, summoner->GetObjectGuid());

    WorldPacket data(SMSG_SUMMON_REQUEST, 8 + 4 + 4);
    data << summoner->GetObjectGuid();
    data << uint32(summoner->GetZoneId());
    data << uint32(MAX_PLAYER_SUMMON_DELAY * IN_MILLISECONDS);
    target->GetSession()->SendPacket(data);
    return true;
}

bool PlayerbotAI::SendResurrectRequest(Player* summoner, Player* target, uint32 mapId, float x, float y, float z)
{
    if (!summoner || !target || !target->GetSession())
        return false;

    // Summon convenience is never a battle resurrection, even for a ghost
    // whose own combat flag is already gone. Check both whole parties.
    if (!ai::summonrevive::CanRevive(summoner, target) || target->isRessurectRequested())
        return false;

    // Any valid SpellEntry works - AddResurrectRequest only reads SPELL_ATTR_EX3_NO_RES_TIMER from
    // it; health/mana are supplied explicitly below.
    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(2008); // Ancestral Spirit
    if (!spellInfo)
        return false;

    // The caster is a player, so ResurrectUsingRequestDataInit teleports the target to the stored
    // location before resurrecting it. The target accepts and applies both on its own map thread.
#ifdef MANGOSBOT_TWO
    target->AddResurrectRequest(summoner->GetObjectGuid(), spellInfo, Position(x, y, z, 0.0f), mapId,
        target->GetMaxHealth(), target->GetMaxPower(POWER_MANA), false, "", false);
#else
    target->AddResurrectRequest(summoner->GetObjectGuid(), spellInfo, Position(x, y, z, 0.0f), mapId, target->GetMaxHealth(), target->GetMaxPower(POWER_MANA), false, "", true);
#endif
    return true;
}

namespace
{
    std::mutex killLogMutex;
    std::map<uint32, time_t> killLogRegistry;

    bool MarkKillLogged(ObjectGuid guid)
    {
        time_t now = time(nullptr);
        std::scoped_lock lock(killLogMutex);
        for (auto it = killLogRegistry.begin(); it != killLogRegistry.end();)
        {
            if (now - it->second > 60)
                it = killLogRegistry.erase(it);
            else
                ++it;
        }
        if (killLogRegistry.find(guid.GetCounter()) != killLogRegistry.end())
            return false;
        killLogRegistry[guid.GetCounter()] = now;
        return true;
    }
}

void PlayerbotAI::LogKillEvents()
{
    if (!sPlayerbotAIConfig.hasLog("bot_events.csv"))
        return;

    if (!bot->IsInWorld())
        return;

    Map* map = bot->GetMap();
    if (!map)
        return;

    AiObjectContext* context = GetAiObjectContext();
    ObjectGuid target = AI_VALUE(ObjectGuid, "current target");

    auto logIfDead = [this, map](ObjectGuid guid)
    {
        if (!guid.IsCreature())
            return;

        Creature* creature = map->GetCreature(guid);
        if (!creature || creature->IsAlive())
            return;

        if (!MarkKillLogged(guid))
            return;

        sPlayerbotAIConfig.logEvent(this, "KillCreature", creature->GetName(), std::to_string(creature->GetEntry()));
    };

    if (target != m_killWatchTarget)
    {
        ObjectGuid previous = m_killWatchTarget;
        m_killWatchTarget = target;
        logIfDead(previous);
    }

    logIfDead(target);
}

// [进本跟随 2026-10-17 站长口径] bot 在副本门口(<=10 码)时，跟着真人 master 一起进本。
//   为什么不用原来的"包驱动"路（PlayerbotAI 的 CMSG_AREATRIGGER handler → "area trigger"）：
//   那条路只在 master 用门的那一刻把包转给 bot，且要求 bot 已经在触发器区域内 ⇒ bot 站在门口时会静默失败。
//   这里改成**状态驱动**：每约 2 秒自己看一次"master 进本了、bot 还在外面、门就在脚边"。
//   战斗中**不**强行（跟真人一样，等脱战）；被传送中不动。
//   找门的方式：遍历 AreaTrigger.dbc（入口坐标 + 所在 mapid），配 sObjectMgr.GetAreaTrigger(entry).target_mapId
//   （来自 areatrigger_teleport 表）挑出 target_mapId == master 所在 map 的那一个，取离 bot 最近的。
void PlayerbotAI::CheckInstanceFollow()
{
    const time_t now = time(0);
    if (lastInstanceFollow && now < lastInstanceFollow + 2)
        return;

    lastInstanceFollow = now;

    if (IsRealPlayer() || !bot || !bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported() || !bot->IsInWorld())
    {
        instanceFollowTrigger = 0;
        return;
    }

    // 1) Only an active follow strategy may follow a real group member through a door.
    Unit* target = GetFollowTarget();
    Player* followTarget = target && target->GetTypeId() == TYPEID_PLAYER ? static_cast<Player*>(target) : nullptr;
    if (!HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) ||
        HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT) || HasStrategy("guard", BotState::BOT_STATE_NON_COMBAT) ||
        !followTarget || !followTarget->isRealPlayer() || !followTarget->IsInWorld())
    {
        instanceFollowTrigger = 0;
        return;
    }

    if (!bot->GetGroup() || bot->GetGroup() != followTarget->GetGroup())
    {
        instanceFollowTrigger = 0;
        return;
    }

    // 2) The followed player is inside a dungeon/raid on another map.
    Map* masterMap = followTarget->GetMap();
    if (!masterMap || !(masterMap->IsDungeon() || masterMap->IsRaid()))
    {
        instanceFollowTrigger = 0;
        return;
    }

    if (bot->GetMapId() == followTarget->GetMapId())
    {
        instanceFollowTrigger = 0;
        return;
    }

    // 3) 找"通往 master 所在 map"的副本门，且它离 bot <= 10 码
    uint32 triggerId = 0;
    AreaTriggerEntry const* atEntry = nullptr;
    float bestDist = 0.0f;
    for (uint32 i = 0; i < sAreaTriggerStore.GetNumRows(); ++i)
    {
        AreaTriggerEntry const* entry = sAreaTriggerStore.LookupEntry(i);
        if (!entry || entry->mapid != bot->GetMapId())
            continue;

        AreaTrigger const* at = sObjectMgr.GetAreaTrigger(i);
        if (!at || at->target_mapId != followTarget->GetMapId())
            continue;

        float dist = bot->GetDistance(entry->x, entry->y, entry->z);
        if (!triggerId || dist < bestDist)
        {
            triggerId = i;
            atEntry = entry;
            bestDist = dist;
        }
    }

    if (!triggerId || !atEntry || bestDist > 10.0f)
    {
        instanceFollowTrigger = 0;
        return;
    }

    WorldPacket packet(CMSG_AREATRIGGER);
    packet << triggerId;
    packet.rpos(0);

    // 4) 走到门 -> 用门（用服务器自己的区域判定：delta 5.0 与服务端 HandleAreaTriggerOpcode 一致）
    if (!IsPointInAreaTriggerZone(atEntry, bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), 5.0f))
    {
        // 只有"没在走"时才重新下移动指令，避免每 2 秒把寻路打断一次
        if (!sServerFacade.isMoving(bot))
        {
            instanceFollowTrigger = triggerId;
            DoSpecificAction("reach area trigger", Event("instance follow", packet, bot), true);
        }
        return;
    }

    instanceFollowTrigger = triggerId;
    DoSpecificAction("reach area trigger", Event("instance follow", packet, bot), true);
    if (DoSpecificAction("area trigger", Event("instance follow", packet, bot), true))
    {
        instanceFollowTrigger = 0;
        sLog.outString("[进本跟随] bot=%s 跟着 target=%s 从 map %u 用门 %u 进入 map %u",
            bot->GetName(), followTarget->GetName(), bot->GetMapId(), triggerId, followTarget->GetMapId());
    }
}

static bool ManualInnervateTankUnderAttack(PlayerbotAI* ai, Player* bot)
{
    if (!ai->IsTank(bot))
        return false;

    for (Unit* attacker : bot->getAttackers())
        if (attacker && attacker->IsAlive() && attacker->GetVictim() == bot)
            return true;
    return false;
}

void PlayerbotAI::UpdatePlayerPullFollow(bool cancel)
{
    Player* tank = nullptr;
    uint64 commandId = 0;
    bool closeFollow = false;
    bool const escortTank = IsTank(bot);
    if (Group* group = bot->GetGroup(); group && bot->IsAlive() && !IsRealPlayer())
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->getSource();
            if (!member || member == bot || member->isRealPlayer() || !member->IsAlive()
                || !member->IsInWorld() || !member->IsInMap(bot))
                continue;
            PlayerbotAI* memberAI = member->GetPlayerbotAI();
            PullStrategy* pull = PullStrategy::Get(memberAI);
            if (pull && pull->HasAcceptedPlayerPull())
            {
                closeFollow = malacrass::OpeningControlOwner(bot, pull->GetTarget())
                    || PossibleAttackTargetsValue::OpeningMark(bot, pull->GetTarget());
                if (pull->IsPlayerPullback() && !escortTank && !closeFollow) continue;
                tank = member;
                commandId = pull->GetPlayerPullCommandId();
                if (escortTank)
                {
                    PullStrategy* own = PullStrategy::Get(this);
                    if ((own && (own->HasTarget() || own->IsPlayerPullback()))
                        || ai::combatmovement::StateOf(bot).manualPullbackUntil) cancel = true;
                }
                if (bot->IsInCombat() || IsTankCombatPickup(memberAI)
                    || (closeFollow && pull->GetTarget()->IsInCombat())
                    || ai::encountergroup::HasPrepullPost(bot))
                    cancel = true;
                break;
            }
        }
    }

    MotionMaster& motion = *bot->GetMotionMaster();
    ObjectGuid tankGuid = tank ? tank->GetObjectGuid() : ObjectGuid();
    if (cancel || !tank)
    {
        m_cancelledPlayerPullTank = tankGuid;
        m_cancelledPlayerPullCommandId = commandId;
    }
    // A later follow command or combat ends this bot's participation in the
    // opening formation. Do not rejoin the old opening when combat ends.
    // This also handles follow arriving before the first pull-follow update.
    // A fresh command can join the formation again.
    if (tank && tankGuid == m_cancelledPlayerPullTank && commandId == m_cancelledPlayerPullCommandId)
    {
        tank = nullptr;
        tankGuid.Clear();
    }
    // [2026-12-09 站长口径] 手动拉怪时其他人跟坦克：掉队阈值 30 码。
    float const followDistance = escortTank || closeFollow ? 2.0f : 30.0f;
    bool const tooFar = tank && (((escortTank || closeFollow) && tank->IsMoving()) || bot->GetDistance(tank) > followDistance);
    if (m_playerPullFollowTank != tankGuid || (tank && !tooFar))
        motion.StopOwnedBotMovement(MovementOwner::Follow);
    m_playerPullFollowTank = tankGuid;
    if (!tooFar || !CanMove() || !CanMoveDuringFsmCast())
        return;

    if (motion.OwnsBotMovement(MovementOwner::Follow)
        && motion.GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE
        && motion.GetCurrent()->GetCurrentTarget() == tank)
        return;

    // 喝水/进食/绷带等正在进行的非近战施法不能拖住追队。
    if (!bot->IsInCombat())
        bot->InterruptNonMeleeSpells(false);
    MotionMaster::MovementScope scope(motion, MovementOwner::Follow, true);
    motion.MoveFollow(tank, followDistance, M_PI_F, true, sPlayerbotAIConfig.boostFollow);
}

void PlayerbotAI::UnstickForFollow()
{
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported() || !bot->IsAlive())
        return;
    // summon 之所以能把卡住的 bot 救活，是传送后 core 重置了 bot 移动归属；
    // follow 命令做同样的事，但**不清仇恨、不重置职责/策略**。
    WakeForManualCommand();
    auto& motion = *bot->GetMotionMaster();
    motion.ResetBotMovement();
    if (AiObjectContext* ctx = GetAiObjectContext())
        if (auto* last = ctx->GetValue<LastMovement&>("last movement"))
            last->Get().clear();
    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_MOVE | UNIT_STAT_LOST_CONTROL))
        return;   // 恐惧/定身/昏迷属于原生控制，命令不越权解除
    motion.Clear(false, true);
    motion.MoveIdle();
    bot->StopMoving();
}

void PlayerbotAI::StopCatchUpFollow()
{
    if (m_catchUpLeader.IsEmpty())
        return;
    ObjectGuid const leader = m_catchUpLeader;
    m_catchUpLeader.Clear();
    if (!bot || !bot->IsInWorld()) return;
    auto& motion = *bot->GetMotionMaster();
    if (motion.OwnsBotMovement(MovementOwner::Follow)
        && motion.GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE
        && motion.GetCurrent()->GetCurrentTarget()
        && motion.GetCurrent()->GetCurrentTarget()->GetObjectGuid() == leader)
        motion.StopOwnedBotMovement(MovementOwner::Follow);
}

bool PlayerbotAI::GroupPullInProgress()
{
    if (IsFollowingPlayerPull())
        return true;
    Group* group = bot ? bot->GetGroup() : nullptr;
    if (!group)
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();
        if (!member || member == bot || member->isRealPlayer() || !member->IsAlive()
            || !member->IsInWorld() || !member->IsInMap(bot))
            continue;
        PullStrategy* pull = PullStrategy::Get(member->GetPlayerbotAI());
        if (pull && pull->HasAcceptedPlayerPull() && (!pull->IsPlayerPullback() || IsTank(bot)
            || malacrass::OpeningControlOwner(bot, pull->GetTarget())
            || PossibleAttackTargetsValue::OpeningMark(bot, pull->GetTarget())))
            return true;
    }
    return false;
}

void PlayerbotAI::UpdatePartyCatchUp()
{
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported() || !bot->IsAlive() || IsRealPlayer())
    {
        StopCatchUpFollow();
        return;
    }
    if (GroupPullInProgress())
    {
        StopCatchUpFollow();
        UpdatePlayerPullFollow();
        return;
    }
    Player* const leader = GetGroupMaster();
    if (!leader || leader == bot || !leader->IsAlive() || !leader->IsInWorld() || !leader->IsInMap(bot)
        || bot->IsInCombat())
    {
        StopCatchUpFollow();
        return;
    }
    // The leader can be back at Jaina during a brief break between waves.
    if (ai::hyjal::HoldingGate(bot)
        || (IsRaidReadyHolding() && ai::encountergroup::HasPrepullPost(bot)))
    {
        StopCatchUpFollow();
        return;
    }
    // [2026-12-09 站长口径] 平时跟团长：掉队超过 30 码就继续跟随（喝水等动作让位）。
    constexpr float catchUpDistance = 30.0f;
    if (bot->GetDistance(leader) <= catchUpDistance)
    {
        StopCatchUpFollow();
        return;
    }
    if (!CanMove() || !CanMoveDuringFsmCast())
    {
        StopCatchUpFollow();
        return;
    }
    auto& motion = *bot->GetMotionMaster();
    if (!motion.CanChangeMovement())
        return;
    if (motion.OwnsBotMovement(MovementOwner::Follow)
        && motion.GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE
        && motion.GetCurrent()->GetCurrentTarget() == leader)
    {
        m_catchUpLeader = leader->GetObjectGuid();
        return;
    }
    bot->InterruptNonMeleeSpells(false);
    MotionMaster::MovementScope scope(motion, MovementOwner::Follow, true);
    motion.MoveFollow(leader, catchUpDistance, M_PI_F, true, sPlayerbotAIConfig.boostFollow);
    m_catchUpLeader = leader->GetObjectGuid();
}

void PlayerbotAI::ObservePacketEvents()
{
    if (!bot->IsInWorld() || bot->IsBeingTeleported()) return;
    ExternalEventHelper helper(aiObjectContext);
    botOutgoingPacketHandlers.Handle(helper);
    masterIncomingPacketHandlers.Handle(helper);
    masterOutgoingPacketHandlers.Handle(helper);
}

static Item* FindUsableRepairBotItem(Player* bot)
{
    if (!bot)
        return nullptr;
    uint32 const itemIds[] = {18232, 34113}; // Field Repair Bot 74A / 110G
    for (uint32 itemId : itemIds)
        if (Item* item = bot->GetItemByEntry(itemId))
            if (bot->CanUseItem(item, false) == EQUIP_ERR_OK)
                if (auto const* proto = item->GetProto(); proto && proto->Spells[0].SpellId > 0
                    && bot->IsSpellReady(proto->Spells[0].SpellId, proto))
                    return item;
    return nullptr;
}

bool PlayerbotAI::PrepareDecision(uint32 elapsed, bool minimal)
{
    if (bot->IsBeingTeleported() || !bot->IsInWorld())
        return false;

    // AttackAction also uses the common threat hold in legacy mode.
    dpsfsm::RefreshOffenseSuspension(bot);
    aiTick++;

    std::string mapString = WorldPosition(bot).isInstance() ? "I" : std::to_string(bot->GetMapId());
    auto pmo = sPerformanceMonitor.start(PERF_MON_TOTAL, "PlayerbotAI::PrepareDecision " + mapString, nullptr, bot->GetMapId(), bot->GetInstanceId());

    // chat replies
    std::list<ChatQueuedReply> delayedResponses;
    {
        std::scoped_lock lock(chatRepliesMutex);
        while (!chatReplies.empty())
        {
            ChatQueuedReply holder = chatReplies.front();
            time_t checkTime = holder.m_time;
            if (checkTime && time(0) < checkTime)
            {
                delayedResponses.push_back(holder);
                chatReplies.pop();
                continue;
            }
            ChatReplyAction::ChatReplyDo(bot, holder.m_type, holder.m_guid1, holder.m_guid2, holder.m_msg, holder.m_chanName, holder.m_name);
            chatReplies.pop();
        }

        for (std::list<ChatQueuedReply>::iterator i = delayedResponses.begin(); i != delayedResponses.end(); ++i)
        {
            chatReplies.push(*i);
        }
    }
    // logout if logout timer is ready or if instant logout is possible
    if (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
    {
        WorldSession* botWorldSessionPtr = bot->GetSession();
        bool logout = botWorldSessionPtr->ShouldLogOut(time(nullptr));
        if (!master || master->GetSession()->GetState() != WORLD_SESSION_STATE_READY)
            logout = true;

        if (bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) || bot->IsTaxiFlying() ||
            botWorldSessionPtr->GetSecurity() >= (AccountTypes)sWorld.getConfig(CONFIG_UINT32_INSTANT_LOGOUT))
        {
            logout = true;
        }

        if (master && (master->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_RESTING) || master->IsTaxiFlying() ||
            (master->GetSession() && master->GetSession()->GetSecurity() >= (AccountTypes)sWorld.getConfig(CONFIG_UINT32_INSTANT_LOGOUT))))
        {
            logout = true;
        }

        if (logout && !bot->GetSession()->ShouldLogOut(time(nullptr)))
        {
            if (master && master->GetPlayerbotMgr())
            {
                master->GetPlayerbotMgr()->LogoutPlayerBot(bot->GetObjectGuid().GetRawValue());
            }
            else
            {
                sRandomPlayerbotMgr.LogoutPlayerBot(bot->GetObjectGuid().GetRawValue());
            }
            return false;
        }

        SetAIInternalUpdateDelay(sPlayerbotAIConfig.reactDelay);
        return false;
    }

    if (bot->GetMapId() == 534 && !IsRealPlayer() && !GroupPullInProgress()
        && ai::hyjal::Approach(this))
    {
        SetAIInternalUpdateDelay(200);
        return false;
    }
    if (!IsRaidReadyPreparing() && partysupply::TickRitual(this, IsRaidReadyHolding()))
    {
        SetAIInternalUpdateDelay(200);
        return false;
    }
    if (!IsRaidReadyHolding() && dpsfsm::TickNonCombatRecovery(this))
    {
        // [2026-12-09 站长口径] 喝水/进食时掉队超过 30 码：先跟上团长/坦克，再继续恢复。
        UpdatePartyCatchUp();
        // Recovery must recheck resources/combat instead of sleeping for a full meal/path.
        SetAIInternalUpdateDelay(500);
        return false;
    }
    // [2026-12-09 站长口径] 平时掉队 >30 码就跟团长；手动拉怪则跟坦克。
    UpdatePartyCatchUp();
    CheckInstanceFollow();
    if (IsRaidReadyHolding())
    {
        PullStrategy* const pull = PullStrategy::Get(this);
        // The early recovery pass maintains group buffs even after the green
        // reply. Keep the ordinary rotation stopped until a real pull.
        if (!IsRaidReadyPreparing()
            && (!pull || (!pull->IsPullPendingToStart() && !pull->HasPullStarted())))
        {
            // Holding suppresses the ordinary rotation, including its pull
            // support. Allow only the friendly redirect during the countdown.
            if (!IsRaidReadyPreparing() && bot->getClass() == CLASS_HUNTER && !bot->IsInCombat())
            {
                uint32 const remaining = encounterpull::Remaining(bot);
                if (remaining && remaining <= 5000) dpsfsm::WaitForOpeningPickup(this);
            }
            SetAIInternalUpdateDelay(250);
            return false;
        }
    }

    // Resolve the requester on this map thread; never retain a Player pointer
    // from chat. A tank taking hits must not leave bear form for this request.
    if (m_manualInnervateUntil)
    {
        // Innervate applies its aura during the instant CastSpell call. Keep
        // the aura check and cast together across bot update threads so only
        // one druid can spend the cooldown on this requester.
        static std::mutex requestMutex;
        std::lock_guard<std::mutex> requestLock(requestMutex);
        Player* requester = bot->GetMap()->GetPlayer(m_manualInnervateOwner);
        if (time(nullptr) >= m_manualInnervateUntil || !bot->IsAlive()
            || bot->getClass() != CLASS_DRUID || IsRealPlayer()
            || bot->GetMapId() != m_manualInnervateMap
            || bot->GetInstanceId() != m_manualInnervateInstance
            || !bot->IsInCombat()
            || !requester || !requester->IsAlive() || !requester->isRealPlayer()
            || !bot->GetGroup() || bot->GetGroup() != requester->GetGroup()
            || !bot->IsWithinDistInMap(requester, 30.0f)
            || requester->GetMaxPower(POWER_MANA) == 0 || requester->HasAura(29166)
            || ManualInnervateTankUnderAttack(this, bot))
            m_manualInnervateUntil = 0;
        else if (!m_skillTick.Issued() && !bot->IsNonMeleeSpellCasted(false, false, true)
            && !dpsfsm::HasPendingEmergencyHeal(this) && bot->HasSpell(29166)
            && bot->IsSpellReady(29166) && bot->IsWithinLOSInMap(requester))
        {
            SpellCastResult result = SPELL_CAST_OK;
            bool canCast = CanCastSpell(29166, requester, EFFECT_MASK_ALL, true, nullptr,
                false, false, false, &result);
            if (!canCast && result == SPELL_FAILED_NOT_SHAPESHIFT)
            {
                bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
                canCast = CanCastSpell(29166, requester, EFFECT_MASK_ALL);
            }
            if (canCast)
            {
                // CastSpellBody otherwise turns a masterless bot and returns
                // before casting; its rotation could turn it away again.
                sServerFacade.SetFacingTo(bot, requester);
                if (CastSpell(29166, requester))
                {
                    m_manualInnervateUntil = 0;
                    sLog.outString("[BOT-MANUAL-INNERVATE] %s requester=%s",
                        bot->GetName(), requester->GetName());
                    return false;
                }
            }
        }
    }

    // Like Innervate, give Power Infusion to the real player who requested it.
    if (m_manualPowerInfusionUntil)
    {
        static std::mutex requestMutex;
        std::lock_guard<std::mutex> requestLock(requestMutex);
        Player* requester = bot->GetMap()->GetPlayer(m_manualPowerInfusionOwner);
        if (time(nullptr) >= m_manualPowerInfusionUntil || !bot->IsAlive()
            || bot->getClass() != CLASS_PRIEST || IsRealPlayer()
            || bot->GetMapId() != m_manualPowerInfusionMap
            || bot->GetInstanceId() != m_manualPowerInfusionInstance
            || !bot->IsInCombat()
            || !requester || !requester->IsAlive() || !requester->isRealPlayer()
            || !bot->GetGroup() || bot->GetGroup() != requester->GetGroup()
            || !bot->IsWithinDistInMap(requester, 30.0f)
            || requester->GetMaxPower(POWER_MANA) == 0 || requester->HasAura(10060))
            m_manualPowerInfusionUntil = 0;
        else if (!m_skillTick.Issued() && !bot->IsNonMeleeSpellCasted(false, false, true)
            && !dpsfsm::HasPendingEmergencyHeal(this) && bot->HasSpell(10060)
            && bot->IsSpellReady(10060) && bot->IsWithinLOSInMap(requester)
            && CanCastSpell(10060, requester, EFFECT_MASK_ALL))
        {
            sServerFacade.SetFacingTo(bot, requester);
            if (CastSpell(10060, requester))
            {
                m_manualPowerInfusionUntil = 0;
                sLog.outString("[BOT-MANUAL-POWER-INFUSION] %s requester=%s",
                    bot->GetName(), requester->GetName());
                return false;
            }
        }
    }

    // Execute on the bot's update thread before either rotation owns the tick.
    // Keep an in-progress heal intact; a request only waits through a short GCD
    // or cast, and cannot silently fire in a later fight.
    if (m_manualPartyHasteUntil)
    {
        if (time(nullptr) >= m_manualPartyHasteUntil || !bot->IsAlive()
            || bot->GetMapId() != m_manualPartyHasteMap
            || bot->GetInstanceId() != m_manualPartyHasteInstance
            || !bot->IsInCombat()
            || !bot->GetGroup() || !bot->GetGroup()->IsMember(m_manualPartyHasteOwner)
            || bot->HasAura(2825) || bot->HasAura(32182))
            m_manualPartyHasteUntil = 0;
        else if (!m_skillTick.Issued() && !bot->IsNonMeleeSpellCasted(false, false, true)
            && !dpsfsm::HasPendingEmergencyHeal(this))
        {
            for (uint32 spellId : { 32182u, 2825u })
            {
                bossburst::ManualPartyHasteCast manualHaste(bot, spellId);
                if (bot->HasSpell(spellId) && CanCastSpell(spellId, bot, EFFECT_MASK_ALL) && CastSpell(spellId, bot))
                {
                    m_manualPartyHasteUntil = 0;
                    sLog.outString("[BOT-MANUAL-HASTE] %s spell=%u requester=%s",
                        bot->GetName(), spellId, m_manualPartyHasteOwner.GetString().c_str());
                    return false;
                }
            }
        }
    }

    // [2026-12-06 站长口径] 真人"开门"：最近的法师在脱战状态下开沙塔斯传送门（60 秒 CD）。
    //   传送门 GO 的阵营/partyOnly 已在 world DB 里放开，开门法师离开地图也不影响使用。
    // [2026-12-10 站长口径] 与"桌子"同口径：战斗中**只记请求、不清请求**，脱战后自动施放。
    if (m_manualPortalUntil)
    {
        Player* requester = bot->GetMap()->GetPlayer(m_manualPortalOwner);
        if (time(nullptr) >= m_manualPortalUntil || !bot->IsAlive() || bot->getClass() != CLASS_MAGE
            || IsRealPlayer() || bot->GetMapId() != m_manualPortalMap
            || bot->GetInstanceId() != m_manualPortalInstance
            || bot->IsBeingTeleported() || !requester || !requester->IsAlive()
            || !requester->isRealPlayer() || !bot->GetGroup() || bot->GetGroup() != requester->GetGroup()
            || !bot->IsWithinDistInMap(requester, 30.0f) || !bot->HasSpell(35717))
            m_manualPortalUntil = 0;
        else if (!bot->IsInCombat() && !m_skillTick.Issued()
            && !bot->IsNonMeleeSpellCasted(false, false, true))
        {
            if (bot->IsMounted())
                Unmount();
            else if (bot->IsSpellReady(35717) && CastSpell(35717, bot))
            {
                m_manualPortalUntil = 0;
                sLog.outString("[BOT-MANUAL-PORTAL] %s requester=%s",
                    bot->GetName(), requester->GetName());
                TellPlayer(requester, "传送门已开启。");
                return false;
            }
        }
    }

    // [2026-12-24 站长口径] 兑现聊天词“修理机器人”：原站桩位置直接使用物品。
    if (m_manualRepairBotUntil)
    {
        Player* requester = bot->GetMap()->GetPlayer(m_manualRepairBotOwner);
        Item* repairItem = FindUsableRepairBotItem(bot);
        if (time(nullptr) >= m_manualRepairBotUntil || !bot->IsAlive() || IsRealPlayer()
            || (!repairItem && !UseAction::CanDeployRepairBot(this))
            || bot->GetMapId() != m_manualRepairBotMap
            || bot->GetInstanceId() != m_manualRepairBotInstance
            || bot->IsBeingTeleported() || !requester || !requester->IsAlive()
            || !requester->isRealPlayer() || !bot->GetGroup() || bot->GetGroup() != requester->GetGroup()
            || !bot->IsWithinDistInMap(requester, 30.0f))
            m_manualRepairBotUntil = 0;
        else if (!bot->IsInCombat() && !requester->IsInCombat() && !m_skillTick.Issued()
            && !bot->IsNonMeleeSpellCasted(false, false, true))
        {
            if (bot->IsMounted())
                Unmount();
            else
            {
                m_manualRepairBotUntil = 0;
                if (repairItem)
                {
                    SpellCastTargets targets;
                    targets.setUnitTarget(bot);
                    bot->CastItemUseSpell(repairItem, targets, 0, 0);
                    sLog.outString("[BOT-MANUAL-REPAIR] %s item=%u requester=%s",
                        bot->GetName(), repairItem->GetEntry(), requester->GetName());
                }
                else
                {
                    if (!UseAction(this).DeployRepairBot())
                    {
                        TellPlayer(requester, "这次没能放出修理机器人。");
                        return false;
                    }
                    sLog.outString("[BOT-MANUAL-REPAIR] %s item=18232 requester=%s mode=item_cheat",
                        bot->GetName(), requester->GetName());
                }
                TellPlayer(requester, "修理机器人已原地放置。");
                return false;
            }
        }
    }

    // Let the active resurrection finish before resuming ordinary buffs and travel.
    if (IsResurrectingPartyMember())
        return false;

    return true;
}

void ai::dpsfsm::Update(PlayerbotAI* ai, uint32 elapsed, bool minimal)
{
    Player* bot = ai->GetBot();
    updateperf::Scope::Mark(updateperf::Stage::Encounter);
    if (ai::gruul::WaitAtClosedGate(ai))
    {
        ai->SetAIInternalUpdateDelay(500);
        return;
    }
    BeginFrame(ai);
    if (WaitForOpeningPickup(ai)) { ai->ResetAIInternalUpdateDelay(); return; }
    // Reach dry ground before sitting to eat or trying to heal the raid in boiling water.
    if (ai::encountergroup::MoveLurker(bot)) { ai->ResetAIInternalUpdateDelay(); return; }
    // Other encounters recover before staging.
    if (ai->IsRaidReadyHolding() && TickNonCombatRecovery(ai))
    {
        ai->SetAIInternalUpdateDelay(500);
        return;
    }
    if (TickGauntletTravel(ai))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }
    ai::encountergroup::Update(bot);
    // Whispered players need the FSM's form/stance ownership even before
    // ordinary boss reactions are ready. Keep the early personal deadline.
    // On a threat wipe the boss can outrun a reaction tick. Give all free
    // tanks the same immediate pickup path as the personal demon deadline.
    if (ai::leotheras::Whispered(bot) ? TickBossStrategy(ai) : (ai::leotheras::Tick(ai)
        || (bot->IsInCombat() && ai::leotheras::TankPickupBoss(bot) && TickBossStrategy(ai))))
    {
        // A forced retreat owns movement but still allows instant protection.
        if (ai::leotheras::BleedingPlayer(bot) && !ai->SkillIssuedThisTick())
            dpsfsm::TickEmergencyRecovery(ai);
        ai->ResetAIInternalUpdateDelay();
        return;
    }
    if (bot->GetMapId() == 550) ai::void_reaver::PositionRaid(ai);
    if (bot->GetMapId() == 550 && ai::solarian::Tick(ai))
    {
        if (bot->IsInCombat() && !ai->SkillIssuedThisTick()) dpsfsm::TickEmergencyRecovery(ai);
        ai->ResetAIInternalUpdateDelay();
        return;
    }
    if (bot->GetMapId() == 550 && (ai::alar::Tick(ai) || ai::the_eye_kaelthas::TickLate(ai)
        || ai::the_eye_kaelthas::TickAdvisorsAndWeapons(ai)))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }
    if (ai::vashj::Tick(ai) || ai::karathress::Tick(ai) || ai::morogrim::Tick(ai)) { ai->ResetAIInternalUpdateDelay(); return; }
    if (ai::hydross::Tick(ai)) { ai->ResetAIInternalUpdateDelay(); return; }
    if(ai::magtheridon::Tick(ai)){ai->ResetAIInternalUpdateDelay();return;}
    if(ai::gruul::Tick(ai)){ai->ResetAIInternalUpdateDelay();return;}
    updateperf::Scope::Mark(updateperf::Stage::Mechanics);
    if (ai::combatmovement::StateOf(bot).bossCarryUntil
        && int32(WorldTimer::getMSTime() - ai::combatmovement::StateOf(bot).bossCarryUntil) < 0)
        (void)dpsfsm::TickTankMovingInstants(ai);
    ai::pullback::HoldDpsPosition(ai);
    // A direct combat return owns this update before reactions, survival and
    // cast-time sleeps; the executor interrupts casting and starts the full route.
    if (ai::TickCombatPlayerPullback(ai))
    {
        (void)dpsfsm::TickTankMovingInstants(ai);
        ai->ResetAIInternalUpdateDelay();
        return;
    }

    // Stay is renewed each update, so removing the strategy releases the hold.
    // Survival and encounter movement can still preempt this ordinary command.
    if (ai->HasStrategy("stay", ai->GetState()))
        bot->GetMotionMaster()->HoldBotPosition(MovementOwner::Stay);

    // The fixate must start/renew before reaction and cast sleeps, and stop
    // on aura removal even when its strategy trigger is inactive.
    if (ai::bigbadwolfkite::Tick(ai))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }

    // Observe active heals, Shadow deadlines and Mage ground channels before AI sleeps.
    // A cancellation or channel replacement owns this tick.
    if (!bot->IsBeingTeleported() && (dpsfsm::CheckHealCast(ai) || dpsfsm::CheckChannelCast(ai)))
    {
        // Interrupting the channel must also release its eight-second action wait.
        // Preserve unrelated reactions and pending events.
        if (ai->reactionEngine->CancelReaction("use bandage") && sPlayerbotAIConfig.simMode)
            sLog.outError("[BOT-REACTION-CANCEL] tick=%u guid=%u action=use-bandage reason=spell-interrupted",
                WorldTimer::getMSTime(), bot->GetGUIDLow());
        ai->ResetAIInternalUpdateDelay();
        return;
    }

    if (ai->IsFollowingPlayerPull() && !dpsfsm::NeedsNonCombatRecovery(ai))
        ai->UpdatePlayerPullFollow();

    // Re-evaluate already-started casts when a reflection aura appears.
    for (CurrentSpellTypes slot : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL, CURRENT_AUTOREPEAT_SPELL })
        if (Spell* cast = bot->GetCurrentSpell(slot))
            if (BotSpellReflectionRisk(bot, ai->GetUnit(cast->m_targets.getUnitTargetGuid()), cast->m_spellInfo))
                bot->InterruptSpell(slot, false);

    if (bot->IsInWorld() && bot->IsAlive() && bot->GetMapId() == 540)
    {
        ai::kargath::ReleaseBladeDanceChase(ai);
        if (ai::kargath::TryBladeDanceProtection(ai)) return;
    }

    // Commands/events retain their existing gate. An exclusive Boss mechanic
    // owns this frame before common survival, movement or autonomous reactions.
    updateperf::Scope::Mark(updateperf::Stage::Decision);
    bossstrategy::Update(ai);
    ai->ObservePacketEvents();
    bool const bossReady = ai->reactionEngine->PrepareBossPriority(elapsed);
    // Resolve bomb movement before a normal slot or a focus switch can take
    // the frame. Non-bomb frames still select the hatcher before formation.
    bool survivalChecked = false;
    if (bot->IsInWorld() && bot->IsAlive() && bot->IsInCombat() && bot->GetMapId() == 568)
    {
        auto const zulaman = ai::encounterposition::mechanics::FindZulAmanFight(bot);
        // Check live winds before a seat or kite leg can spend the next
        // update returning to a covered point after a knockback.
        bool const bombs = zulaman.boss && zulaman.boss->GetEntry() == NPC_JANALAI;
        // Register the live floor before Malacrass's carry or hall slot can spend the tick.
        if (bombs || (zulaman.boss && zulaman.boss->GetEntry() == NPC_MALACRASS)
            || (zulaman.boss && zulaman.boss->GetEntry() == NPC_ZULJIN
            && ai::encountercombat::CastPenalty(bot)))
        {
            ai::encounterposition::mechanics::EnsureProviders();
            survivalChecked = true;
            if (dpsfsm::TickSurvival(ai))
            {
                ai->ResetAIInternalUpdateDelay();
                return;
            }
        }
        if (bombs)
        {
            // The collector stays in melee for mana until the first hatcher.
            // Everyone else can take their opening posts before rescoring adds.
            if (!PlayerbotAI::IsTank(bot) && zulaman.instance && !zulaman.instance->GetJanalaiHatcherWaves()
                && dpsfsm::TickUrgentPosition(ai))
            {
                dpsfsm::TickEmergencyInstants(ai);
                ai->ResetAIInternalUpdateDelay();
                return;
            }
            (void)dpsfsm::TickEncounterAddFocus(ai);
        }
    }
    if (bossReady && TickBossStrategy(ai))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }

    // Survival preempts ordinary facing/reactions/cast waits, NOT core
    // control rules or knockback/jump landing bookkeeping. Never freeze the
    // mandatory movement protocol while retaining a defensive spline.
    updateperf::Scope::Mark(updateperf::Stage::Survival);
    if (bot->IsInWorld() && bot->IsAlive()
        && (bot->GetMapId() == 532 || bot->GetMapId() == 555 || bot->GetMapId() == 565 || bot->GetMapId() == 568
            || ai::shareddamage::EnabledMap(bot->GetMapId())))
    {
        ai::encounterposition::mechanics::EnsureProviders();
        ai::shareddamage::Choice shared;
        (void)ai::shareddamage::Maintain(bot, shared);
        ai::encounterposition::UpdateExplosionSlots(ai);
        if (ai::encounterposition::TryEmergencyProtection(ai)) return;
        auto const zulaman = ai::encounterposition::mechanics::FindZulAmanFight(bot);
        // Bomb warnings must be registered and escaped before a chased player
        // renews the ordinary Janalai pickup/standing slot.
        if (zulaman.boss && zulaman.boss->GetEntry() == NPC_JANALAI)
        {
            if (!survivalChecked && dpsfsm::TickSurvival(ai))
            {
                ai->ResetAIInternalUpdateDelay();
                return;
            }
            survivalChecked = true;
            Unit* previous = bot->GetVictim();
            bool const addAction = dpsfsm::TickEncounterAddPriority(ai);
            if (addAction || bot->GetVictim() != previous) ai->ResetAIInternalUpdateDelay();
            if (addAction) return;
        }
        if (TickUrgentPosition(ai))
        {
            if (TickEmergencyInstants(ai)) ai->ResetAIInternalUpdateDelay();
            return;
        }
    }
    if (!survivalChecked && dpsfsm::TickSurvival(ai))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }
    // Survival registers this frame's warnings before an ordinary escape path
    // is considered. Its full route still goes through the shared hazard gate.
    if (ai::meleeescape::Tick(ai, ai->meleeEscapeMovement))
    {
        dpsfsm::TickEmergencyInstants(ai);
        ai->ResetAIInternalUpdateDelay();
        return;
    }
    // Offer control and interrupt before damage decisions and cast-time sleeps.
    // Survival stays first, and unused control leaves the final-500ms window open.
    if (dpsfsm::TickControl(ai) || dpsfsm::TickInterrupt(ai))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }

    if (dpsfsm::TickTankGather(ai))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }

    // Add collection must not wait behind a permanent pickup/standing slot.
    // A real taunt or shield cast owns this turn; bomb escape already ran above.
    if (instance_zulaman* instance = ai::janalai::ActiveInstance(bot))
        if (ai::janalai::TryPickup(ai, instance, ai::janalai::Hatchlings(bot)))
        {
            ai->ResetAIInternalUpdateDelay();
            return;
        }

    // One-time combat arrival owns movement only. Healing, target discovery and FSM
    // preparation must continue; their combat casts may stop this lower intent.
    if (!ai::targetadmission::MaintainingControlCast(bot))
    {
        if (ai->UpdateCombatFollow()) ai->ResetAIInternalUpdateDelay();
        ai->UpdateFaceTarget(elapsed, minimal);
    }
    if (TickAutonomousReactions(ai))
    {
        ai->ResetAIInternalUpdateDelay();
        return;
    }

    bool doMinimalReaction = minimal || !ai->AllowActivity(REACT_ACTIVITY);

#ifdef PLAYERBOT_ELUNA
    // used by eluna
    if (Eluna* e = bot->GetEluna())
        e->OnUpdateAI(ai, bot->GetName());
#endif

    // Only update the internal ai when no reaction is running and the internal ai can be updated
    if (!ai->UpdateAIReaction(0, doMinimalReaction, bot->IsTaxiFlying())
        && !ai::kargath::EnterArena(ai) && ai->CanUpdateAIInternal())
    {
        // Update the delay with the spell cast time
        Spell* currentSpell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (currentSpell && (currentSpell->getState() == SPELL_STATE_CASTING) && (currentSpell->GetCastedTime() > 0U))
        {
            ai->SetAIInternalUpdateDelay(currentSpell->GetCastedTime() + sPlayerbotAIConfig.reactDelay + sWorld.GetAverageDiff());

            // Cancel the update if the new delay increased
            if (!ai->CanUpdateAIInternal())
            {
                return;
            }
        }

        if (ai->PrepareDecision(elapsed, minimal))
        {
            if (!ai::kargath::Active(bot)) bossarena::Tick(ai);
            // A live duel has its own legal opponent even after the PvP combat
            // timer drops the native victim. Check before PvE FSM ownership.
            if (!bot->GetVictim() && bot->duel && bot->duel->startTime
                && ai->HasStrategy("duel", ai->GetState()))
            {
                AttackDuelOpponentAction engage(ai);
                Event duelEvent("duel reengage");
                if (engage.Execute(duelEvent))
                    return;
            }
            // First unattended duel baseline. Make a real casting decision against
            // the selected player, without using the PvE threat/formation rotation.
            // Scope this baseline to the native lab until wider PvP tests exist.
            if (bot->getClass() == CLASS_MAGE && bot->GetVictim() && bot->GetVictim()->IsPlayer()
                && sPlayerbotAIConfig.simMode && bot->GetMapId() == 0 && std::getenv("NMPVP_LAB_MAILBOX"))
            {
                auto* opponent = static_cast<Player*>(bot->GetVictim());
                if (bot->IsInDuelWith(opponent) && !bot->duel->outOfBound
                    && opponent->IsInDuelWith(bot) && !opponent->duel->outOfBound
                    && bot->CanAttackNow(opponent) && bot->IsWithinLOSInMap(opponent)
                    && opponent->IsVisibleForOrDetect(bot, bot->GetCamera().GetBody(), true))
                {
                    if (bot->IsNonMeleeSpellCasted(false, false, true))
                        return;
                    // Cast an instant when the opponent can pressure a hard cast.
                    // The spell's normal range, GCD, mana and target checks still apply.
                    if (opponent->GetVictim() == bot && bot->IsWithinDistInMap(opponent, 12.0f))
                    {
                        if (!sServerFacade.IsInFront(bot, opponent, 30.0f, CAST_ANGLE_IN_FRONT))
                            sServerFacade.SetFacingTo(bot, opponent);
                        if (ai->CastSpell("ice lance", opponent))
                        {
                            sLog.outString("[PVP-LAB-DUEL-CAST] caster=%u target=%u action=ice_lance",
                                bot->GetGUIDLow(), opponent->GetGUIDLow());
                            return;
                        }
                    }
                    float range = 0.0f;
                    if (ai->GetSpellRange("frostbolt", &range) && range > 0.0f
                        && bot->IsWithinDistInMap(opponent, range))
                    {
                        if (bot->IsMoving() && ai->CanMove())
                            ai->StopMoving();
                        if (!sServerFacade.IsInFront(bot, opponent, range, CAST_ANGLE_IN_FRONT))
                            sServerFacade.SetFacingTo(bot, opponent);
                        if (ai->CastSpell("frostbolt", opponent))
                        {
                            sLog.outString("[PVP-LAB-DUEL-CAST] caster=%u target=%u action=frostbolt",
                                bot->GetGUIDLow(), opponent->GetGUIDLow());
                            return;
                        }
                    }
                }
            }
            if (!minimal && !ai->IsRaidReadyHolding() && ai->AllowActivity() && ai->TryAutoAttack())
                return;
            ai::kargath::UpdateTankPosition(ai);
            Creature* akilzon = ai::akilzon::ActiveBoss(bot);
            if (!akilzon || !ai::akilzon::RecoverBoss(ai, akilzon))
            {
                updateperf::Scope::Mark(updateperf::Stage::Fsm);
                bool const combatDecision = Tick(ai);
                updateperf::Scope::Mark(updateperf::Stage::Tail);
                if (!combatDecision && ai->GetState() != BotState::BOT_STATE_COMBAT && !ai::hyjal::HoldingGate(bot))
                {
                    NoteEngineRun(bot->GetGUIDLow());
                    updateperf::Scope::Mark(updateperf::Stage::Engine);
                    ai->DoNextAction(minimal);
                }
                updateperf::Scope::Mark(updateperf::Stage::Finish);
                ai->FinishDecision(combatDecision);
                updateperf::Scope::Mark(updateperf::Stage::Tail);
                ai->LogKillEvents();
            }
        }

        bool min = minimal;
        // test fix lags because of BG
        if (!ai->inCombat)
            min = true;

        if (bot && ai->HasRealPlayerMaster())
            min = false;

        ai->YieldAIInternalThread(min);
    }
}


void PlayerbotAI::HandleTeleportAck()
{
    if (bot->IsBeingTeleportedFar())
    {
        ai::the_eye_kaelthas::Forget(this);
        ai::void_reaver::Forget(this);
    }
    MotionMaster::MovementScope nativeMovement(*bot->GetMotionMaster(), MovementOwner::Native);
    bot->GetMotionMaster()->ResetBotMovement();
    ResetTrackedMovement();
    if (IsRealPlayer() && bot->IsBeingTeleportedFar())
        return;

    StopMoving();

	if (bot->IsBeingTeleportedNear())
	{
        if (!bot->GetMotionMaster()->empty())
            if (MovementGenerator* movgen = bot->GetMotionMaster()->top())
                movgen->Interrupt(*bot);

       /* WorldLocation dest = bot->GetTeleportDest();
        bot->Relocate(dest.coord_x, dest.coord_y, dest.coord_z, dest.orientation);*/

		WorldPacket p = WorldPacket(MSG_MOVE_TELEPORT_ACK, 8 + 4 + 4);
#ifdef MANGOSBOT_TWO
        p << bot->GetObjectGuid().WriteAsPacked();
#else
        p << bot->GetObjectGuid();
#endif
		p << (uint32) 0; // supposed to be flags? not used currently
		p << (uint32) time(0); // time - not currently used
        bot->GetSession()->HandleMoveTeleportAckOpcode(p);

        // add delay to simulate teleport delay
        SetAIInternalUpdateDelay(urand(1000, 2000));
	}
    else if (bot->IsBeingTeleportedFar())
    {
        // guard BG race - bot-only fix for MapManager::CreateInstance assert
        WorldLocation const& loc = bot->GetTeleportDest();
        if (MapEntry const* mEntry = sMapStore.LookupEntry(loc.mapid))
        {
            if (mEntry->IsBattleGround())
            {
                uint32 bgId = bot->GetBattleGroundId();
                if (!bgId || !sMapMgr.FindMap(loc.mapid, bgId))
                {
                    sLog.outError("PlayerbotAI::HandleTeleportAck: bot %s BG %u aborted bgId=%u", bot->GetName(), loc.mapid, bgId);
                    bot->SetSemaphoreTeleportFar(false);
                    Reset();
                    if (IsRealPlayer())
                        bot->SendHeartBeat();
                    return;
                }
            }
        }

        bot->GetSession()->HandleMoveWorldportAckOpcode();
        ai::the_eye_kaelthas::RestoreAfterTransition(bot);
        SetAIInternalUpdateDelay(urand(2000, 5000));
    }

    if (IsRealPlayer())
        bot->SendHeartBeat();

    Reset();
}

void PlayerbotAI::Reset(bool full)
{
    combatFollowTarget.Clear();
    m_manualInnervateUntil = 0;
    m_manualPowerInfusionUntil = 0;
    m_manualPartyHasteUntil = 0;
    m_manualPortalUntil = 0;
    m_manualRepairBotUntil = 0;

    MotionMaster::MovementScope nativeMovement(*bot->GetMotionMaster(), MovementOwner::Native);
    bot->GetMotionMaster()->ResetBotMovement();
    ResetTrackedMovement();
    AiObjectContext* context = aiObjectContext;

    if (bot->IsTaxiFlying())
        return;

    if (!HasActivePlayerMaster() && currentEngine == engines[(uint8)BotState::BOT_STATE_COMBAT] && sServerFacade.IsInCombat(bot) && time(0) - AI_VALUE(time_t,"combat start time") > 5 * MINUTE)
    {
        bot->CombatStop();
    }

    currentEngine = engines[(uint8)BotState::BOT_STATE_NON_COMBAT];
    currentState = BotState::BOT_STATE_NON_COMBAT;
    ResetAIInternalUpdateDelay();
    reactionEngine->Reset();
    whispers.clear();

    PullStrategy* strategy = PullStrategy::Get(this);
    if (strategy)
    {
        strategy->ClearManualPull();
        strategy->OnPullEnded();
    }

    RESET_AI_VALUE(ObjectGuid,"old target");
    RESET_AI_VALUE(ObjectGuid,"current target");
    RESET_AI_VALUE(ObjectGuid,"pull target");
    RESET_AI_VALUE(ObjectGuid,"attack target");
    RESET_AI_VALUE(GuidPosition,"summon follow target");
    RESET_AI_VALUE(GuidPosition,"rpg target");
    RESET_AI_VALUE(LootObject,"loot target");
    RESET_AI_VALUE(uint32,"lfg proposal");
    // Keep the combat clock running while still in combat, so the 5 minute CombatStop() above can trigger
    if (!sServerFacade.IsInCombat(bot))
        RESET_AI_VALUE(time_t,"combat start time");
    bot->SetSelectionGuid(ObjectGuid());

    LastSpellCast & lastSpell = AI_VALUE(LastSpellCast&,"last spell cast");
    lastSpell.Reset();

    if (bot->GetTradeData())
        bot->TradeCancel(true);

    if (full)
    {
        RESET_AI_VALUE(LastMovement&,"last movement");
        RESET_AI_VALUE(LastMovement&,"last area trigger");
        RESET_AI_VALUE(LastMovement&,"last taxi");

        TravelTarget* target = AI_VALUE(TravelTarget*, "travel target");
        sTravelMgr.SetNullTravelTarget(target);
        target->SetStatus(TravelStatus::TRAVEL_STATUS_EXPIRED);
        target->SetExpireIn(1000);

        *AI_VALUE(FutureDestinations*, "future travel destinations") = FutureDestinations();
        RESET_AI_VALUE2(std::string, "manual string", "future travel purpose");
        RESET_AI_VALUE2(int, "manual int", "future travel relevance");

        InterruptSpell();

        StopMoving();

        jumpTime = 0;
        fallAfterJump = false;
        ResetJumpDestination();

        WorldSession* botWorldSessionPtr = bot->GetSession();
        bool logout = botWorldSessionPtr->ShouldLogOut(time(nullptr));

        // cancel logout
        if (!logout && (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut()))
        {
            WorldPacket p;
            bot->GetSession()->HandleLogoutCancelOpcode(p);
            TellPlayer(GetMaster(), BOT_TEXT("logout_cancel"));
        }
    }

    AI_VALUE(std::set<ObjectGuid>&,"ignore rpg target").clear();

    if (bot->IsTaxiFlying())
    {
#ifdef MANGOS
        bot->m_taxi.ClearTaxiDestinations();
#endif
        bot->OnTaxiFlightEject(true);
    }

    if (full)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            engines[i]->Init();
        }
    }
}

std::map<std::string,ChatMsg> chatMap;

bool PlayerbotAI::IsAllowedCommand(std::string text)
{
    if (unsecuredCommands.empty())
    {
        unsecuredCommands.insert("who");
        unsecuredCommands.insert("where");
        unsecuredCommands.insert("wts");
        unsecuredCommands.insert("sendmail");
        unsecuredCommands.insert("invite");
        unsecuredCommands.insert("leave");
        unsecuredCommands.insert("join");
        unsecuredCommands.insert("lfg");
        unsecuredCommands.insert("guild invite");
        unsecuredCommands.insert("guild leave");
    }

    for (std::set<std::string>::iterator i = unsecuredCommands.begin(); i != unsecuredCommands.end(); ++i)
    {
        if (text.find(*i) == 0)
        {
            return true;
        }
    }

    return false;
}

// [.bot 命令闸门 2026-10-17 站长口径] 玩家对 bot 说话的"聊天命令"词表。
//   = ChatCommandHandlerStrategy::supported（注册成 action 的那批）
//   ∪ InitReactionTriggers 里的 trigger 词（follow/stay/attack/pull/… 这些在策略里是 trigger 名）
//   ∪ PlayerbotAI::HandleCommand 里内联处理的那几个。
//   只有"以这些词开头"的消息才算 bot 命令，才会过白/黑名单；普通闲聊不受影响。
//   注意：1-2 个字母的短别名（b/s/u/c/e/t/r/q/m/nt/bb/ue/ra/ah/co/nc/de/cs/ll/ss/gb）**不参与闸门**
//   （见 ResolveBotChatCommand 的首词长度判断）—— 它们在普通聊天里太容易误伤，代价是这批别名不受白名单限制。
static const std::set<std::string>& GetKnownBotChatCommands()
{
    static const std::set<std::string> commands = {
        // ChatCommandHandlerStrategy::supported
        "quests", "quest reward", "stats", "leave", "reputation", "log", "los", "drop", "roll", "share",
        "avoid creature", "release", "teleport", "taxi", "repair", "talents", "spells", "react",
        "all", "trainer", "chat", "home", "destroy", "load ai", "list ai", "save ai", "reset ai", "reset strats",
        "reset values", "emote", "buff", "help", "bank", "invite", "join", "lfg", "spell", "rti", "position",
        "summon", "who", "where", "save mana", "formation", "stance", "sendmail", "mail", "outfit", "go", "debug",
        "cdebug", "wts", "hire", "craft", "flag", "range", "give leader", "cheat", "guild invite",
        "guild join", "guild promote", "guild demote", "guild remove", "guild leave", "guild leader", "rtsc",
        "ah bid", "keep", "bg free", "cast", "move style", "jump", "doquest", "skill", "faction", "set value",
        "glyph", "speak",
        // ChatCommandHandlerStrategy::InitReactionTriggers 里的命令词
        "rep", "add all loot", "loot", "items", "inv", "equip", "attack", "attack rti", "pull", "pull rti", "push", "push rti",
        "accept", "follow", "wander", "stay", "guard", "free", "wait for attack time", "pet", "focus heal",
        "follow target", "boost target", "revive target", "buff target", "self res", "flee", "tank attack",
        "grind", "talk", "revive", "runaway", "warning", "max dps", "possible attack targets", "attackers", "ready",
        "clean quest log", "query quest", "query item usage", "trade", "sell", "buy", "buy back", "reward",
        // HandleCommand 内联处理
        "reset", "logout", "logout cancel"
    };
    return commands;
}

// 取消息开头的"最长命令词"（按词边界），空串 = 不是 bot 命令（放行）。
// 首词必须 >= 3 个字符：b/s/u/c/e/t/r/q/m/bb/ah/co/nc/… 这些短别名在普通聊天里太容易误伤，不做闸门。
static std::string ResolveBotChatCommand(const std::string& text)
{
    std::vector<std::string> words;
    std::istringstream ss(text);
    std::string word;
    while (ss >> word)
        words.push_back(word);

    if (words.empty() || words[0].size() < 3)
        return "";

    const std::set<std::string>& known = GetKnownBotChatCommands();

    for (size_t len = words.size(); len >= 1; --len)
    {
        std::string candidate;
        for (size_t i = 0; i < len; ++i)
        {
            if (i)
                candidate += " ";
            candidate += words[i];
        }

        std::string lower = candidate;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });

        if (known.find(lower) != known.end())
            return lower;

        if (len == 1)
            break;
    }

    return "";
}

// Out of combat these commands only query cooldowns. A real spell cooldown
// rejects the request; the update thread may still wait through a short GCD.
static bool ManualCooldownCommandCanQueue(PlayerbotAI* ai, Player* bot, Player* requester,
    uint32 spellId, std::string const& name)
{
    SpellEntry const* spell = sServerFacade.LookupSpellInfo(spellId);
    if (!spell)
        return false;

    uint32 const remainingMs = bot->GetSpellCooldownLeftMs(*spell);
    if (bot->IsInCombat() && !remainingMs)
        return true;

    uint32 const remainingSeconds = (remainingMs + 999) / 1000;
    ai->TellPlayerNoFacing(requester, name + (remainingSeconds
        ? "冷却剩余 " + std::to_string(remainingSeconds) + " 秒。"
        : "已就绪。"), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false, true);
    return false;
}

// [2026-12-11 站长口径] 「开门」是**聊天词**（不是 `.开门` 命令），只开**沙塔斯**传送门 35717；
//   PlayerbotFactory::InitPortalSpells 在法师 bot 登录和技能初始化时补齐缺失传送门。
// [2026-12-06 站长口径] "开门"只让**最近**的法师响应：组里其他法师更近（同距按 GUID 小的优先）时，
//   本 bot 不抢。否则一队多法师会同时开出好几个沙塔斯传送门。
static bool CloserPortalMageExists(Player* bot, Player* requester)
{
    if (!bot || !requester || !requester->GetGroup()) return false;
    float const mine = bot->GetDistance(requester);
    for (GroupReference* ref = requester->GetGroup()->GetFirstMember(); ref; ref = ref->next())
    {
        Player* mate = ref->getSource();
        if (!mate || mate == bot || !mate->IsInWorld() || !mate->IsAlive()
            || mate->IsBeingTeleported() || !mate->GetPlayerbotAI()
            || mate->getClass() != CLASS_MAGE || !mate->HasSpell(35717)) continue;
        if (mate->GetMapId() != bot->GetMapId() || mate->GetInstanceId() != bot->GetInstanceId()) continue;
        if (mate->IsInCombat() || !mate->IsWithinDistInMap(requester, 30.0f)) continue;
        float const other = mate->GetDistance(requester);
        if (other < mine - 0.01f || (std::fabs(other - mine) <= 0.01f && mate->GetGUIDLow() < bot->GetGUIDLow()))
            return true;
    }
    return false;
}

// [2026-12-24 站长口径] “修理机器人”是聊天词：让最近的可安放成员在原地使用
// 工程学修理机器人（74A 型 18232 / 110G 型 34113）。只让一人响应。
static bool CanHandleRepairBotRequest(Player* bot, Player* requester)
{
    auto* ai = bot ? bot->GetPlayerbotAI() : nullptr;
    return ai && !ai->IsRealPlayer() && bot->IsInWorld() && bot->IsAlive()
        && !bot->IsBeingTeleported() && requester && requester->isRealPlayer()
        && requester->IsInWorld() && requester->IsAlive() && bot->GetGroup()
        && bot->GetGroup() == requester->GetGroup() && bot->IsInMap(requester)
        && bot->IsWithinDistInMap(requester, 30.0f)
        && (FindUsableRepairBotItem(bot) || UseAction::CanDeployRepairBot(ai));
}

static bool BetterRepairBotExists(Player* bot, Player* requester)
{
    float const mine = bot->GetDistance(requester);
    bool const mineHasItem = FindUsableRepairBotItem(bot) != nullptr;
    for (GroupReference* ref = requester->GetGroup()->GetFirstMember(); ref; ref = ref->next())
    {
        Player* mate = ref->getSource();
        if (mate == bot || !CanHandleRepairBotRequest(mate, requester))
            continue;
        // Use the same ranking for every candidate, including those that must wait
        // for combat to end. Otherwise both a fighting and idle Bot can queue it.
        if (mate->IsInCombat() != bot->IsInCombat())
        {
            if (!mate->IsInCombat())
                return true;
            continue;
        }
        bool const otherHasItem = FindUsableRepairBotItem(mate) != nullptr;
        if (otherHasItem != mineHasItem)
        {
            if (otherHasItem)
                return true;
            continue;
        }
        float const other = mate->GetDistance(requester);
        if (other < mine || (other == mine && mate->GetGUIDLow() < bot->GetGUIDLow()))
            return true;
    }
    return false;
}

void PlayerbotAI::HandleCommand(uint32 type, const std::string& text, Player& fromPlayer, const uint32 lang, uint64 commandId, uint32 commandPart)
{
    if (!commandId) commandId = Event::NextCommandId();
    std::string filtered = text;
    std::string pullbackCommand = text;
    trim(pullbackCommand);

    if (lang != LANG_ADDON && pullbackCommand == "桌子"
        && (type == CHAT_MSG_PARTY || type == CHAT_MSG_RAID || type == CHAT_MSG_RAID_LEADER
            || type == CHAT_MSG_RAID_WARNING || type == CHAT_MSG_SAY || type == CHAT_MSG_YELL
            || type == CHAT_MSG_WHISPER))
    {
        if (partysupply::IsTableCaster(this, &fromPlayer))
        {
            chatCommands.push(ChatCommandHolder("party table " + std::to_string(fromPlayer.GetObjectGuid().GetRawValue())
                + " " + std::to_string(time(nullptr) + 120) + " " + std::to_string(bot->GetMapId())
                + " " + std::to_string(bot->GetInstanceId()), nullptr, type));
            if (bot->IsInCombat() || fromPlayer.IsInCombat())
                TellPlayerNoFacing(&fromPlayer, "已记下餐桌请求，脱战后施放。", PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, true, false);
        }
        return;
    }

    if (lang != LANG_ADDON && (type == CHAT_MSG_PARTY || type == CHAT_MSG_RAID
        || type == CHAT_MSG_RAID_LEADER || type == CHAT_MSG_RAID_WARNING || type == CHAT_MSG_WHISPER)
        && pullbackCommand == "pullback")
    {
        if (!IsRealPlayer() && IsTank(bot) && fromPlayer.isRealPlayer() && bot->IsAlive()
            && bot->IsInWorld() && fromPlayer.IsInWorld()
            && fromPlayer.IsAlive() && bot->IsInMap(&fromPlayer)
            && bot->GetGroup() && bot->GetGroup() == fromPlayer.GetGroup()
            && (GetMaster() == &fromPlayer || bot->GetGroup()->GetLeaderGuid() == fromPlayer.GetObjectGuid()))
        {
            // Starting a pull changes AI and movement state on the owning thread.
            chatCommands.push(ChatCommandHolder("pullback", &fromPlayer, type, 0, commandId, commandPart));
        }
        return;
    }
    std::string innervateCommand = text;
    trim(innervateCommand);
    // [2026-12-06 站长口径] 真人输入"开门"：最近的法师 bot 在脱战状态下开沙塔斯传送门。
    //   传送门 GO 已在 world DB 里改成任意阵营可用、不再依赖开门法师还在本图
    //   （见 sql/world/20261206_portal_crossfaction.sql）。
    std::string portalCommand = text;
    trim(portalCommand);
    if (lang != LANG_ADDON && portalCommand == "开门"
        && (type == CHAT_MSG_PARTY || type == CHAT_MSG_RAID || type == CHAT_MSG_RAID_LEADER
            || type == CHAT_MSG_RAID_WARNING || type == CHAT_MSG_SAY || type == CHAT_MSG_YELL
            || type == CHAT_MSG_WHISPER))
    {
        if (!IsRealPlayer() && bot->getClass() == CLASS_MAGE && bot->IsAlive() && bot->IsInWorld()
            && bot->HasSpell(35717) && fromPlayer.isRealPlayer() && fromPlayer.IsAlive()
            && fromPlayer.IsInWorld() && bot->GetGroup() && bot->GetGroup() == fromPlayer.GetGroup()
            && bot->IsInMap(&fromPlayer) && bot->IsWithinDistInMap(&fromPlayer, 30.0f)
            && !bot->IsBeingTeleported()
            && !CloserPortalMageExists(bot, &fromPlayer))
        {
            // [2026-12-10 站长口径] 开门与"桌子"同一套：**先记下请求**，战斗中不丢，
            //   脱战后由最近的法师施放（`m_manualPortalUntil` 在非战斗更新里兑现）。
            m_manualPortalUntil = time(nullptr) + 120;
            m_manualPortalOwner = fromPlayer.GetObjectGuid();
            m_manualPortalMap = bot->GetMapId();
            m_manualPortalInstance = bot->GetInstanceId();
            TellPlayer(&fromPlayer, bot->IsInCombat() || fromPlayer.IsInCombat()
                ? "已记下开门请求，脱战后开沙塔斯传送门。"
                : "收到，马上开沙塔斯传送门。");
        }
        return;
    }

    // [2026-12-24 站长口径] “修理机器人”：最近的可用成员原地安放，不移动。
    std::string repairCommand = text;
    trim(repairCommand);
    if (lang != LANG_ADDON && repairCommand == "修理机器人"
        && (type == CHAT_MSG_PARTY || type == CHAT_MSG_RAID || type == CHAT_MSG_RAID_LEADER
            || type == CHAT_MSG_RAID_WARNING || type == CHAT_MSG_SAY || type == CHAT_MSG_YELL
            || type == CHAT_MSG_WHISPER))
    {
        if (CanHandleRepairBotRequest(bot, &fromPlayer) && !BetterRepairBotExists(bot, &fromPlayer))
        {
            m_manualRepairBotUntil = time(nullptr) + 120;
            m_manualRepairBotOwner = fromPlayer.GetObjectGuid();
            m_manualRepairBotMap = bot->GetMapId();
            m_manualRepairBotInstance = bot->GetInstanceId();
            TellPlayer(&fromPlayer, bot->IsInCombat() || fromPlayer.IsInCombat()
                ? "已记下修理机器人请求，脱战后原地安放。"
                : "收到，马上原地放修理机器人。");
        }
        return;
    }

    if (lang != LANG_ADDON && innervateCommand == "激活"
        && (type == CHAT_MSG_PARTY || type == CHAT_MSG_RAID || type == CHAT_MSG_RAID_LEADER
            || type == CHAT_MSG_RAID_WARNING || type == CHAT_MSG_SAY || type == CHAT_MSG_YELL
            || type == CHAT_MSG_WHISPER))
    {
        if (bot->getClass() == CLASS_DRUID && !IsRealPlayer() && bot->IsAlive()
            && bot->HasSpell(29166) && bot->GetGroup() && bot->GetGroup() == fromPlayer.GetGroup()
            && fromPlayer.isRealPlayer() && fromPlayer.IsAlive() && fromPlayer.IsInWorld()
            && fromPlayer.GetMap() == bot->GetMap() && bot->IsWithinDistInMap(&fromPlayer, 30.0f)
            && fromPlayer.GetMaxPower(POWER_MANA) > 0)
        {
            m_manualInnervateUntil = 0;
            if (!ManualCooldownCommandCanQueue(this, bot, &fromPlayer, 29166, "激活"))
                return;

            m_manualInnervateOwner = fromPlayer.GetObjectGuid();
            m_manualInnervateMap = bot->GetMapId();
            m_manualInnervateInstance = bot->GetInstanceId();
            m_manualInnervateUntil = time(nullptr) + 10;
        }
        return;
    }

    std::string powerInfusionCommand = text;
    trim(powerInfusionCommand);
    if (lang != LANG_ADDON && powerInfusionCommand == "灌注"
        && (type == CHAT_MSG_PARTY || type == CHAT_MSG_RAID || type == CHAT_MSG_RAID_LEADER
            || type == CHAT_MSG_RAID_WARNING || type == CHAT_MSG_SAY || type == CHAT_MSG_YELL
            || type == CHAT_MSG_WHISPER))
    {
        if (bot->getClass() == CLASS_PRIEST && !IsRealPlayer() && bot->IsAlive()
            && bot->HasSpell(10060) && bot->GetGroup() && bot->GetGroup() == fromPlayer.GetGroup()
            && fromPlayer.isRealPlayer() && fromPlayer.IsAlive() && fromPlayer.IsInWorld()
            && fromPlayer.GetMap() == bot->GetMap() && bot->IsWithinDistInMap(&fromPlayer, 30.0f)
            && fromPlayer.GetMaxPower(POWER_MANA) > 0)
        {
            m_manualPowerInfusionUntil = 0;
            if (!ManualCooldownCommandCanQueue(this, bot, &fromPlayer, 10060, "灌注"))
                return;

            m_manualPowerInfusionOwner = fromPlayer.GetObjectGuid();
            m_manualPowerInfusionMap = bot->GetMapId();
            m_manualPowerInfusionInstance = bot->GetInstanceId();
            m_manualPowerInfusionUntil = time(nullptr) + 10;
        }
        return;
    }

    // These two literal party/raid commands work without the general command
    // prefix. Only a real member of this bot's own group can request haste.
    std::string hasteCommand = text;
    trim(hasteCommand);
    if ((type == CHAT_MSG_PARTY || type == CHAT_MSG_RAID || type == CHAT_MSG_RAID_LEADER
            || type == CHAT_MSG_RAID_WARNING)
        && lang != LANG_ADDON && (hasteCommand == "英勇" || hasteCommand == "嗜血"))
    {
        if (bot->getClass() == CLASS_SHAMAN && !IsRealPlayer() && bot->IsAlive()
            && bot->GetGroup() && bot->GetGroup() == fromPlayer.GetGroup()
            && (!fromPlayer.GetPlayerbotAI() || fromPlayer.GetPlayerbotAI()->IsRealPlayer()))
        {
            m_manualPartyHasteUntil = 0;
            for (uint32 spellId : { 32182u, 2825u })
            {
                if (!bot->HasSpell(spellId))
                    continue;
                std::string const name = spellId == 32182u ? "英勇" : "嗜血";
                if (!ManualCooldownCommandCanQueue(this, bot, &fromPlayer, spellId, name))
                    return;

                m_manualPartyHasteOwner = fromPlayer.GetObjectGuid();
                m_manualPartyHasteMap = bot->GetMapId();
                m_manualPartyHasteInstance = bot->GetInstanceId();
                m_manualPartyHasteUntil = time(nullptr) + 10;
                break;
            }
        }
        return;
    }

    if (!IsAllowedCommand(filtered) && !GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_INVITE, type != CHAT_MSG_WHISPER, &fromPlayer))
        return;

    if (type == CHAT_MSG_ADDON)
        return;

    if (filtered.find("BOT\t") == 0) //Mangosbot has BOT prefix so we remove that.
        filtered = filtered.substr(4);
    else if (lang == LANG_ADDON) //Other addon messages should not command bots.
        return;

    if (type == CHAT_MSG_SYSTEM)
        return;

    if (filtered.find(sPlayerbotAIConfig.commandSeparator) != std::string::npos)
    {
        std::vector<std::string> commands;
        split(commands, filtered, sPlayerbotAIConfig.commandSeparator.c_str());
        for (std::vector<std::string>::iterator i = commands.begin(); i != commands.end(); ++i)
        {
            HandleCommand(type, *i, fromPlayer, lang, commandId, uint32(i - commands.begin()) + 1);
        }
        return;
    }

    if (!sPlayerbotAIConfig.commandPrefix.empty())
    {
        if (filtered.find(sPlayerbotAIConfig.commandPrefix) != 0)
            return;

        filtered = filtered.substr(sPlayerbotAIConfig.commandPrefix.size());
    }

    if (chatMap.empty())
    {
        chatMap["#w "] = CHAT_MSG_WHISPER;
        chatMap["#p "] = CHAT_MSG_PARTY;
        chatMap["#r "] = CHAT_MSG_RAID;
        chatMap["#a "] = CHAT_MSG_ADDON;
        chatMap["#g "] = CHAT_MSG_GUILD;
    }
    currentChat = std::pair<ChatMsg, time_t>(CHAT_MSG_WHISPER, 0);
    for (std::map<std::string,ChatMsg>::iterator i = chatMap.begin(); i != chatMap.end(); ++i)
    {
        if (filtered.find(i->first) == 0)
        {
            filtered = filtered.substr(3);
            currentChat = std::pair<ChatMsg, time_t>(i->second, time(0) + 3);
            break;
        }
    }

    filtered = chatFilter.Filter(trim((std::string&)filtered));
    if (filtered.empty())
        return;

    if (filtered.substr(0, 6) == "debug ")
    {
        std::string response = HandleRemoteCommand(filtered.substr(6));
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_ADDON, response.c_str(), LANG_ADDON,
                CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());
        sServerFacade.SendPacket(&fromPlayer, data);
        return;
    }

    if (!IsAllowedCommand(filtered) && !GetSecurity()->CheckLevelFor(PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, type != CHAT_MSG_WHISPER, &fromPlayer))
        return;

    // [.bot 命令闸门 2026-10-17 站长口径] 玩家侧的 bot 命令闸门（黑名单 / 白名单 / 目标必须在发令者队伍里）。
    //   `.bot <子命令>` 那条路走 PlayerbotHolder::HandlePlayerbotCommand 里的同一个 CheckPlayerBotCommand。
    //   只有"以已知命令词开头"的消息才过闸门；普通闲聊原样放行。
    //   "do <action>" / "d <action>" 是通用逃生口 ⇒ 按后面的 action 名判。
    {
        std::string gateText = filtered;
        if ((gateText.size() > 2 && gateText.substr(0, 2) == "d ") || (gateText.size() > 3 && gateText.substr(0, 3) == "do "))
        {
            size_t space = gateText.find(' ');
            gateText = gateText.substr(space + 1);
        }

        std::string gateCommand = ResolveBotChatCommand(gateText);
        if (!gateCommand.empty() && (!fromPlayer.GetPlayerbotAI() || fromPlayer.GetPlayerbotAI()->IsRealPlayer()) &&
            !PlayerbotHolder::CheckPlayerBotCommand(&fromPlayer, fromPlayer.GetSession()->GetSecurity(), gateCommand,
                bot->GetName(), bot->GetObjectGuid()))
        {
            return;
        }
    }

    if (type == CHAT_MSG_RAID_WARNING && filtered.find(bot->GetName()) != std::string::npos && filtered.find("award") == std::string::npos)
    {
        ChatCommandHolder cmd("warning", &fromPlayer, type);
        chatCommands.push(cmd);
        return;
    }

    if ((filtered.size() > 2 && filtered.substr(0, 2) == "d ") || (filtered.size() > 3 && filtered.substr(0, 3) == "do "))
    {
        Event event("do", "", &fromPlayer);
        event.SetCommandIdentity(commandId, commandPart);
        std::string action = filtered.substr(filtered.find(" ") + 1);
        DoSpecificAction(action, event);
    }
    if (ChatHelper::parseValue("command", filtered).substr(0, 3) == "do ")
    {
        Event event("do", "", &fromPlayer);
        event.SetCommandIdentity(commandId, commandPart);
        std::string action = ChatHelper::parseValue("command", filtered);
        action = action.substr(3);
        DoSpecificAction(action, event);
    }
    else if (type != CHAT_MSG_WHISPER && filtered.size() > 6 && filtered.substr(0, 6) == "queue ")
    {
        std::string remaining = filtered.substr(filtered.find(" ") + 1);
        int index = 1;
        Group* group = bot->GetGroup();
        if (group)
        {
            for (GroupReference *ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                if (ref->getSource() == master)
                    continue;

                if (ref->getSource() == bot)
                    break;

                index++;
            }
        }
        ChatCommandHolder cmd(remaining, &fromPlayer, type, time(0) + index, commandId, commandPart);
        chatCommands.push(cmd);
    }
    else if (filtered == "reset")
    {
        Reset(true);
    }
    else if (filtered == "logout")
    {
        if (!(bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut()))
        {
            if (type == CHAT_MSG_WHISPER)
                TellPlayer(&fromPlayer, BOT_TEXT("logout_start"));

            if (master && master->GetPlayerbotMgr())
                SetShouldLogOut(true);
        }
    }
    else if (filtered == "logout cancel")
    {
        if (bot->IsStunnedByLogout() || bot->GetSession()->isLogingOut())
        {
            if (type == CHAT_MSG_WHISPER)
                TellPlayer(&fromPlayer, BOT_TEXT("logout_cancel"));

            WorldPacket p;
            bot->GetSession()->HandleLogoutCancelOpcode(p);
            SetShouldLogOut(false);
        }
    }
    else if ((filtered.size() > 5) && (filtered.substr(0, 5) == "wait ") && (filtered.find("wait for attack") == std::string::npos))
    {
        std::string remaining = filtered.substr(filtered.find(" ") + 1);
        uint32 delay = atof(remaining.c_str()) * static_cast<uint32>(IN_MILLISECONDS);
        if (delay > 20000)
        {
            TellPlayer(&fromPlayer, BOT_TEXT("Max wait time is 20 seconds!"));
            return;
        }

        IncreaseAIInternalUpdateDelay(delay);
        isWaiting = true;
        TellPlayer(&fromPlayer, BOT_TEXT2("Waiting for %seconds seconds!", (std::map<std::string, std::string>{ {"%seconds", remaining} })));
        return;
    }
    else
    {
        ChatCommandHolder cmd(filtered, &fromPlayer, type, 0, commandId, commandPart);
        chatCommands.push(cmd);
    }
}

void PlayerbotAI::HandleBotOutgoingPacket(const WorldPacket& packet)
{
    bottrace::Packet(bot, packet);
    ai::the_eye_kaelthas::Observe(bot, packet);
    if (packet.GetOpcode() == SMSG_SPELLNONMELEEDAMAGELOG)
    {
        ai::zuljin::ObserveWindHit(bot, packet);
        // Unit::SendSpellNonMeleeDamageLog broadcasts to both duelists.
        // Read the attacker's own copy only, limited to the scripted pair.
        uint32 const peer = pvp_duel_control::peer.load(std::memory_order_relaxed);
        if (peer && bot && packet.size() >= 30)
        {
            uint32 const trainee = pvp_duel_control::trainee.load(std::memory_order_relaxed);
            uint32 const observer = bot->GetGUIDLow();
            if (trainee && (observer == trainee || observer == peer))
            {
                WorldPacket data(packet);
                data.rpos(0);
                ObjectGuid target, source;
                data >> target.ReadAsPacked();
                data >> source.ReadAsPacked();
                if (source == bot->GetObjectGuid() && target.IsPlayer() &&
                    target.GetCounter() == (observer == trainee ? peer : trainee) &&
                    data.size() - data.rpos() >= 28)
                {
                    pvp_duel_control::SpellDamage event{};
                    event.tick = WorldTimer::getMSTime();
                    event.source = observer;
                    event.target = target.GetCounter();
                    uint8 school, periodic, unused;
                    uint32 flags;
                    data >> event.spell >> event.amount >> school >> event.absorbed >> event.resisted;
                    data >> periodic >> unused >> event.blocked >> flags;
                    event.critical = (flags & SPELL_HIT_TYPE_CRIT) != 0;
                    if (!periodic)
                        pvp_duel_control::damage.Record(event);
                }
            }
        }
    }
    if (packet.GetOpcode() == SMSG_SPELL_GO)
    {
        ai::karathress::ObserveLaunch(bot, packet);
        ai::void_reaver::ObserveLaunch(bot, packet);
    }
    //if (packet.empty())
    //    return;

	switch (packet.GetOpcode())
	{
    case MSG_RAID_READY_CHECK:
        if (packet.size() == sizeof(uint64))
            pendingReadyCheckRequester.store(packet.read<uint64>(0), std::memory_order_relaxed);
        return;
    case MSG_RAID_READY_CHECK_FINISHED:
        pendingReadyCheckRequester.store((std::numeric_limits<uint64>::max)(), std::memory_order_relaxed);
        return;
	case SMSG_SPELL_FAILURE:
	{
		WorldPacket p(packet);
		p.rpos(0);
		ObjectGuid casterGuid;
        p >> casterGuid.ReadAsPacked();
		if (casterGuid != bot->GetObjectGuid())
			return;

		uint32 spellId;
		p >> spellId;
		SpellInterrupted(spellId);
		return;
	}
	case SMSG_SPELL_DELAYED:
	{
		WorldPacket p(packet);
		p.rpos(0);
		ObjectGuid casterGuid;
        p >> casterGuid.ReadAsPacked();

		if (casterGuid != bot->GetObjectGuid())
			return;

		uint32 delaytime;
		p >> delaytime;
		if (delaytime <= 1000)
            IncreaseAIInternalUpdateDelay(delaytime);
		return;
	}
    case SMSG_EMOTE: // do not react to NPC emotes
    {
        WorldPacket p(packet);
        ObjectGuid source;
        uint32 emoteId;
        p.rpos(0);
        p >> emoteId >> source;
        if (source.IsPlayer())
            botOutgoingPacketHandlers.AddPacket(packet);

        return;
    }
    case SMSG_MESSAGECHAT: // do not react to self or if not ready to reply
    {
        if (!AllowActivity())
            return;

        WorldPacket p(packet);
#ifndef MANGOSBOT_ZERO
        if (!p.empty() && (p.GetOpcode() == SMSG_MESSAGECHAT || p.GetOpcode() == SMSG_GM_MESSAGECHAT))
#else
        if (!p.empty() && p.GetOpcode() == SMSG_MESSAGECHAT)
#endif
        {
            p.rpos(0);
            uint8 msgtype, chatTag;
            uint32 lang, textLen, unused;
            ObjectGuid guid1, guid2;
            std::string name, chanName, message;
            p >> msgtype >> lang;

            // filter msg type
            switch (msgtype)
            {
            case CHAT_MSG_CHANNEL:
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
#ifdef MANGOSBOT_TWO
            case CHAT_MSG_PARTY_LEADER:
#endif
            case CHAT_MSG_YELL:
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_GUILD:
                break;
            default:
                return;
                break;
            }

#ifdef MANGOSBOT_ZERO
            switch (msgtype)
            {
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_YELL:
                p >> guid1 >> guid2;
                break;
            case CHAT_MSG_CHANNEL:
                p >> chanName >> unused >> guid1;
                break;
            default:
                p >> guid1;
                break;
            }

            if (guid1.IsEmpty() || p.size() > 0x1000)
                return;

            p >> textLen >> message >> chatTag;
#endif
#ifdef MANGOSBOT_ONE
            p >> guid1 >> unused;
            if (guid1.IsEmpty() || p.size() > 0x1000)
                return;

            switch (msgtype)
            {
            case CHAT_MSG_CHANNEL:
                p >> chanName;
                [[fallthrough]];
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_YELL:
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_GUILD:
                p >> guid2;
                p >> textLen >> message >> chatTag;
                break;
            default:
                break;
            }
#endif
#ifdef MANGOSBOT_TWO
            p >> guid1 >> unused;
            if (guid1.IsEmpty() || p.size() > 0x1000)
                return;

            if (p.GetOpcode() == SMSG_GM_MESSAGECHAT)
            {
                p >> textLen;
                p >> name;
            }

            switch (msgtype)
            {
            case CHAT_MSG_CHANNEL:
                p >> chanName;
                [[fallthrough]];
            case CHAT_MSG_SAY:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_PARTY_LEADER:
            case CHAT_MSG_YELL:
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_GUILD:
                p >> guid2;
                p >> textLen >> message >> chatTag;
                break;
            default:
                break;
            }
#endif

            bool isAiChat = sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3);

            if (m_recordIncommingMessages)
            {
                std::string recievedMessage = message;

                std::string senderName;
                if(!sObjectMgr.GetPlayerNameByGUID(guid1, senderName))
                    senderName = "unknown";

                std::string recievedChatType;

                //Add chat type prefix before recieved message. Ie. for Guilg "guild:".
                switch (msgtype)
                {
                    case CHAT_MSG_SAY:
                        recievedChatType = "says";
                        break;
                    case CHAT_MSG_YELL:
                        recievedChatType = "yells";
                        break;
                    case CHAT_MSG_PARTY:
                        recievedChatType = "party";
                        break;
#ifdef MANGOSBOT_TWO
                    case CHAT_MSG_PARTY_LEADER:
                        recievedChatType = "party leader";
                        break;
#endif
                    case CHAT_MSG_GUILD:
                        recievedChatType = "guild";
                        break;
                    case CHAT_MSG_OFFICER:
                        recievedChatType = "officer";
                        break;
                    case CHAT_MSG_WHISPER:
                        //Get player name for whisper and add "<whispe:" before message.
                        recievedChatType = "whispers";
                        break;
                    case CHAT_MSG_CHANNEL: //Channel needs channel name to be added as prefix, so we add "c:" before channel name.
                        recievedChatType = chanName;
                        break;
                    default:
                        break;
                }

                recievedMessage = "[" + senderName + "] " + recievedChatType + ": " + recievedMessage;

                m_recordedMessages.push_back(recievedMessage);
            }

            if (isAiChat && (lang == LANG_ADDON || message.find("d:") == 0))
                return;

            if (guid1 != bot->GetObjectGuid()) // do not reply to self
            {
                // try to always reply to real player
                time_t lastChat = GetAiObjectContext()->GetValue<time_t>("last said", "chat")->Get();
                bool isPaused = time(0) < lastChat;
                bool shouldReply = false;
                bool isFromFreeBot = false;
                sObjectMgr.GetPlayerNameByGUID(guid1, name);
                uint32 accountId = sObjectMgr.GetPlayerAccountIdByGUID(guid1);
                isFromFreeBot = sPlayerbotAIConfig.IsInRandomAccountList(accountId);
                if (!isFromFreeBot)
                {

                    isFromFreeBot = sPlayerbotAIConfig.IsFreeAltBot(guid1);

                    if (isFromFreeBot)
                    {
                        Player* player = sObjectMgr.GetPlayer(guid1);
                        if (player && player->isRealPlayer())
                            isFromFreeBot = false;
                    }
                }

                bool isMentioned = message.find(bot->GetName()) != std::string::npos;
                

                ChatChannelSource chatChannelSource = GetChatChannelSource(bot, msgtype, chanName);

                if (!isAiChat || isFromFreeBot)
                {
                    // random bot speaks, chat CD
                    if ((isFromFreeBot || isAiChat) && isPaused)
                        return;

                    // BG: react only if mentioned or if not channel and real player spoke
                    if (bot->InBattleGround() && !(isMentioned || (msgtype != CHAT_MSG_CHANNEL && !isFromFreeBot)))
                        return;

                    if (HasRealPlayerMaster() && guid1 != GetMaster()->GetObjectGuid())
                        return;

                    if (lang == LANG_ADDON)
                        return;

                    if (boost::algorithm::istarts_with(message, sPlayerbotAIConfig.toxicLinksPrefix)
                        && (GetChatHelper()->ExtractAllItemIds(message).size() > 0 || GetChatHelper()->ExtractAllQuestIds(message).size() > 0)
                        && sPlayerbotAIConfig.toxicLinksRepliesChance)
                    {
                        if (urand(0, 50) > 0 || urand(1, 100) > sPlayerbotAIConfig.toxicLinksRepliesChance)
                        {
                            return;
                        }
                    }
                    else if ((GetChatHelper()->ExtractAllItemIds(message).count(19019) && sPlayerbotAIConfig.thunderfuryRepliesChance))
                    {
                        if (urand(0, 60) > 0 || urand(1, 100) > sPlayerbotAIConfig.thunderfuryRepliesChance)
                        {
                            return;
                        }
                    }
                    else
                    {
                        if (isFromFreeBot && urand(0, 20))
                            return;

                        if (msgtype == CHAT_MSG_GUILD && (!sPlayerbotAIConfig.guildRepliesRate || urand(1, 100) >= sPlayerbotAIConfig.guildRepliesRate))
                            return;

                        if (!isFromFreeBot)
                        {
                            if (!isMentioned && urand(0, 4))
                                return;
                        }
                        else
                        {
                            if (urand(0, 20 + 10 * isMentioned))
                                return;
                        }
                    }
                }

                MANGOS_ASSERT(!message.empty());     
                QueueChatResponse(msgtype, guid1, ObjectGuid(), message, chanName, name, isAiChat);
                GetAiObjectContext()->GetValue<time_t>("last said", "chat")->Set(time(0) + urand(5, 25));

                return;
            }

            if (isAiChat)
            {
                ChatChannelSource chatChannelSource = bot->GetPlayerbotAI()->GetChatChannelSource(bot, msgtype, chanName);

                std::string llmChannel;

                if (!sPlayerbotAIConfig.llmGlobalContext)
                    llmChannel = ((chatChannelSource == ChatChannelSource::SRC_WHISPER) ? name : std::to_string(chatChannelSource));

                AiObjectContext* context = aiObjectContext;
                std::string llmContext = AI_VALUE(std::string, "manual string::llmcontext" + llmChannel);
                llmContext = llmContext + " " + bot->GetName() + ":" + message;
                PlayerbotLLMInterface::LimitContext(llmContext, llmContext.size());
                SET_AI_VALUE(std::string, "manual string::llmcontext" + llmChannel, llmContext);
            }
        }

        return;
    }
    case SMSG_MOVE_KNOCK_BACK: // handle knockbacks
    {
        if (!sPlayerbotAIConfig.useKnockback)
            return;

        WorldPacket p(packet);
        p.rpos(0);

        ObjectGuid guid;
        uint32 counter;
        float vcos, vsin, horizontalSpeed, verticalSpeed = 0.f;

        p >> guid.ReadAsPacked() >> counter >> vcos >> vsin >> horizontalSpeed >> verticalSpeed;
        verticalSpeed = -verticalSpeed;

        // stop casting
        InterruptSpell(false);

        // A new forced knockback replaces an existing fall; ordinary AI stops
        // must not cancel gravity, but this movement has its own trajectory.
        if (bot->movespline->IsFalling() &&
            bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FALL_MOTION_TYPE)
        {
            bot->InterruptMoving(true);
            bot->GetMotionMaster()->Clear(false, true);
            bot->GetMotionMaster()->MoveIdle();
        }
        // stop movement
        StopMoving();

        float timeToLand, distToLand, maxHeight;
        bool goodLanding = true;
        float angleRadian = (vsin > 0) ? acos(vcos) : -acos(vcos);
        float angle = angleRadian;
        std::vector<WorldPosition> path;
        WorldPosition dest_calculated = JumpAction::CalculateJumpParameters(WorldPosition(bot), bot, angle, verticalSpeed, horizontalSpeed, timeToLand, distToLand, maxHeight, goodLanding, path, 200.f);
        bool jumpInPlace = horizontalSpeed == 0.f;
        if (!dest_calculated)
        {
            sLog.outDetail("Knockback fail to calculate");
            return;
        }

        // set fall height for fall damage calculations
        bot->SetFallInformation(0, maxHeight);

        // fix height
        if (goodLanding)
        {
            float ox = dest_calculated.getX();
            float oy = dest_calculated.getY();
            float oz = dest_calculated.getZ();
            bot->UpdateAllowedPositionZ(ox, oy, oz);
            // set to fall after land if not at the ground
            if (fabs(oz - dest_calculated.getZ()) > 5.0f)
            {
                SetFallAfterJump();
            }
            else
            {
                dest_calculated = WorldPosition(dest_calculated.getMapId(), ox, oy, oz);
            }

        }
        else
            SetFallAfterJump();


        // add moveflags
#ifdef MANGOSBOT_ZERO
        bot->m_movementInfo.SetMovementFlags(MOVEFLAG_JUMPING);
        bot->m_movementInfo.AddMovementFlag(MOVEFLAG_BACKWARD);
#else
        bot->m_movementInfo.SetMovementFlags(MOVEFLAG_FALLING);
        bot->m_movementInfo.AddMovementFlag(MOVEFLAG_BACKWARD);
#endif

        // send ack
        WorldPacket ack(CMSG_MOVE_KNOCK_BACK_ACK);
        bot->m_movementInfo.jump.cosAngle = vcos;
        bot->m_movementInfo.jump.sinAngle = vsin;
        bot->m_movementInfo.jump.zspeed = -verticalSpeed;
        bot->m_movementInfo.jump.xyspeed = horizontalSpeed;
#ifdef MANGOSBOT_TWO
        ack << bot->GetObjectGuid().WriteAsPacked();
#else
        ack << bot->GetObjectGuid();
#endif
        ack << uint32(0);
        ack << bot->m_movementInfo;
        bot->GetSession()->HandleMoveKnockBackAck(ack);

        // write jump time
        uint32 curTime = sWorld.GetCurrentMSTime();
        jumpTime = curTime + sWorld.GetAverageDiff() + (uint32)(timeToLand * static_cast<uint32>(IN_MILLISECONDS)) + 1000;
        SetJumpDestination(dest_calculated);

        // set highest jump point to relocate
        WorldPosition highestPoint = dest_calculated;
        for (auto& point : path)
        {
            if (point.getZ() > highestPoint.getZ())
                highestPoint = point;
        }

        bot->Relocate(highestPoint.getX(), highestPoint.getY(), highestPoint.getZ());
        //bot->m_movementInfo.ChangePosition(dest_calculated.getX(), dest_calculated.getY(), dest_calculated.getZ(), bot->GetOrientation());
        sLog.outDetail("%s: KNOCKBACK x: %f, y: %f, z: %f, time: %f, dist: %f, maxHeight: %f inPlace: %u, landTime: %u", bot->GetName(), dest_calculated.getX(), dest_calculated.getY(), dest_calculated.getZ(), timeToLand, distToLand, maxHeight, jumpInPlace, jumpTime);
        return;
    }
	default:
		botOutgoingPacketHandlers.AddPacket(packet);
	}
}

void PlayerbotAI::SpellInterrupted(uint32 spellid)
{
    LastSpellCast& lastSpell = aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get();
    if (!spellid || lastSpell.id != spellid)
        return;

    time_t now = time(0);
    if (now <= lastSpell.time)
        return;

    // [2026-10-17 站长口径：让 bot 自己做] 施法被中断后不要挂起整个 AI（原来按 StartRecoveryTime
    // 等 1.5 秒，期间连走位/躲地板/换目标都停了，观感就是"放完技能发呆"）。现在只等一个 reactDelay，
    // 让 bot 自己的移动/躲避策略继续跑；重复施法由核心的 GCD 拒绝，不会刷屏。
    SetAIInternalUpdateDelay(sPlayerbotAIConfig.reactDelay);

    // [BOT-METRICS 2026-10-17] 记录被中断法术的 GCD 长度（ms），用于量化 GCD 挂起对生存的影响。
    sPlayerbotAIConfig.logEvent(this, "bm_gcd_wait", std::to_string(CalculateGlobalCooldown(lastSpell.id)));

    lastSpell.id = 0;
}

int32 PlayerbotAI::CalculateGlobalCooldown(uint32 spellid)
{
    if (!spellid)
        return 0;

    int32 globalCooldown = 0;
    SpellEntry const* spellEntry = sSpellTemplate.LookupEntry<SpellEntry>(spellid);
    if (spellEntry)
    {
        globalCooldown = spellEntry->StartRecoveryTime;
    }

    return globalCooldown;
}

void PlayerbotAI::HandleMasterIncomingPacket(const WorldPacket& packet)
{
    masterIncomingPacketHandlers.AddPacket(packet);
}

void PlayerbotAI::HandleMasterOutgoingPacket(const WorldPacket& packet)
{
    masterOutgoingPacketHandlers.AddPacket(packet);
}

void PlayerbotAI::ChangeEngine(BotState type)
{
    Engine* engine = engines[(uint8)type];

    if (currentEngine != engine)
    {
        if (sPlayerbotAIConfig.hasLog("bot_states.csv"))
        {
            Engine* previous = currentEngine;

            std::ostringstream out;
            out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
            out << bot->GetName() << ",";
            out << (previous == engines[(uint8)BotState::BOT_STATE_COMBAT] ? "combat" :
                    previous == engines[(uint8)BotState::BOT_STATE_NON_COMBAT] ? "non-combat" :
                    previous == engines[(uint8)BotState::BOT_STATE_DEAD] ? "dead" :
                    previous == engines[(uint8)BotState::BOT_STATE_REACTION] ? "reaction" : "none")
                << ",";
            switch (type)
            {
            case BotState::BOT_STATE_COMBAT: out << "combat"; break;
            case BotState::BOT_STATE_NON_COMBAT: out << "non-combat"; break;
            case BotState::BOT_STATE_DEAD: out << "dead"; break;
            case BotState::BOT_STATE_REACTION: out << "reaction"; break;
            default: out << "?"; break;
            }
            out << ",";
            out << (bot->IsInCombat() ? "combat" : "safe") << ",";
            out << (!sServerFacade.IsAlive(bot) ? (bot->GetCorpse() ? "ghost" : "dead") : "alive") << ",";
            ObjectGuid target = aiObjectContext->GetValue<ObjectGuid>("current target")->Get();
            if (Unit* t = GetUnit(target))
                out << t->GetName();
            out << ",";
            WorldPosition(bot).printWKT(out);

            sPlayerbotAIConfig.log("bot_states.csv", out.str().c_str());
        }

        currentEngine = engine;
        currentState = type;
        ReInitCurrentEngine();

        switch (type)
        {
        case BotState::BOT_STATE_COMBAT:
            sLog.outDebug( "=== %s COMBAT ===", bot->GetName());
            break;
        case BotState::BOT_STATE_NON_COMBAT:
            sLog.outDebug( "=== %s NON-COMBAT ===", bot->GetName());
            break;
        case BotState::BOT_STATE_DEAD:
            sLog.outDebug( "=== %s DEAD ===", bot->GetName());
            break;
        case BotState::BOT_STATE_REACTION:
            sLog.outDebug("=== %s REACTION ===", bot->GetName());
            break;
        default: break;
        }
    }
}


bool PlayerbotAI::TryAutoAttack()
{
    uint32 groupId = autoAttackGroup.load();
    if (!groupId)
        return false;
    Group* group = bot->GetGroup();
    if (!group || group->GetId() != groupId)
    {
        autoAttackGroup.compare_exchange_strong(groupId, 0);
        return false;
    }

    if (!bot->IsAlive() || bot->IsMounted() || !CanMove() ||
        HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT) ||
        (IsHeal(bot) && !HasStrategy("offdps", BotState::BOT_STATE_COMBAT)))
        return false;

    auto const hasLiveTarget = [this](Unit* target)
    {
        return target && IsSafe(target) && target->IsInWorld() && target->IsAlive()
            && target->IsInMap(bot) && bot->CanAttack(target)
            && PossibleAttackTargetsValue::AllowsTarget(target, bot);
    };
    if (hasLiveTarget(bot->GetVictim()) ||
        hasLiveTarget(GetUnit(aiObjectContext->GetValue<ObjectGuid>("current target")->Get())))
        return false;

    if (PullStrategy* pull = PullStrategy::Get(this); pull && pull->HasTarget())
        return false;
    time_t const now = time(nullptr);
    if (now < nextAutoAttackScan)
        return false;
    nextAutoAttackScan = now + 1;

    Unit* closest = nullptr;
    float closestDistance = sPlayerbotAIConfig.sightDistance;
    // Aggressive acquisition is centered on the bot, including when an earlier
    // fight still holds combat state. Formation range must not hide nearby enemies.
    std::list<Unit*> targets;
    MaNGOS::AnyUnitInObjectRangeCheck check(bot, closestDistance);
    MaNGOS::UnitListSearcher<MaNGOS::AnyUnitInObjectRangeCheck> searcher(targets, check);
    Cell::VisitAllObjects(bot, searcher, closestDistance);
    for (Unit* target : targets)
    {
        if (!target || !IsSafe(target) || target->GetTypeId() != TYPEID_UNIT ||
            static_cast<Creature*>(target)->IsCivilian() || !bot->CanAttackOnSight(target) ||
            !PossibleTargetsValue::IsValid(target, bot, false, true) ||
            !target->IsVisibleForOrDetect(bot, bot->GetCamera().GetBody(), true) ||
            !PossibleAttackTargetsValue::AllowsDamageTarget(target, bot)
            || dpsfsm::IsSkippedDamageTarget(bot, target))
            continue;
        float const distance = bot->GetDistance(target);
        if (distance >= closestDistance || distance > bot->GetAttackDistance(target) ||
            !bot->IsWithinLOSInMap(target, true) || AttackAction::WaitingForTankThreat(this, bot, target) ||
            !PossibleAttackTargetsValue::CanReachTarget(target, bot))
            continue;
        closestDistance = distance;
        closest = target;
    }
    AttackAction attack(this, "autoattack");
    return closest && attack.AttackOrdered(GetMaster(), closest);
}

void PlayerbotAI::DoNextAction(bool min)
{
    if (!bot->IsInWorld() || bot->IsBeingTeleported() || (GetMaster() && GetMaster()->IsBeingTeleported()))
    {
        SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        return;
    }

    // if in combat but stuck with old data - clear targets
    if (currentEngine == engines[(uint8)BotState::BOT_STATE_NON_COMBAT] && sServerFacade.IsInCombat(bot))
    {
        if (aiObjectContext->GetValue<ObjectGuid>("current target")->Get() != NULL ||
            aiObjectContext->GetValue<ObjectGuid>("attack target")->Get() != ObjectGuid() ||
            aiObjectContext->GetValue<ObjectGuid>("dps target")->Get() != NULL)
        {
            Reset();
        }
    }

    // left combat after a Reset() kept the combat start time - clear it so the next fight starts fresh
    if (currentEngine == engines[(uint8)BotState::BOT_STATE_NON_COMBAT] && !sServerFacade.IsInCombat(bot) && aiObjectContext->GetValue<time_t>("combat start time")->Get())
    {
        aiObjectContext->GetValue<time_t>("combat start time")->Set(0);
    }

    bool minimal = !AllowActivity();

    currentEngine->DoNextAction(NULL, 0, (minimal || min), bot->IsTaxiFlying());

    // Common lifecycle maintenance runs after either FSM state below.
}

void PlayerbotAI::FinishDecision(bool fsmOwned)
{
    bool const minimal = !AllowActivity();
    if (fsmOwned && minimal) return;
    if (!bot->IsInWorld()) //Teleport out of bg
        return;

    if (minimal)
    {
        if (!MovementAction::MinimalMove(this) && !bot->isAFK() && !bot->InBattleGround() && !HasRealPlayerMaster())
            bot->ToggleAFK();

        SetAIInternalUpdateDelay(sPlayerbotAIConfig.passiveDelay);
        return;
    }
    else if (bot->isAFK())
        bot->ToggleAFK();


    Group *group = bot->GetGroup();

    //Remove bot masters not in our group.
    if (master && master != bot && !HasActivePlayerMaster() && (!group || group->GetLeaderGuid() != master->GetObjectGuid()))
    {
        master = IsRealPlayer() ? bot : nullptr;
        SetMaster(master);
        ResetStrategies();
    }

    // test BG master set
    if ((!master || !HasActivePlayerMaster()) && group && !IsRealPlayer())
    {
        //Ideally we want to have the leader as master.
        Player* newMaster = GetGroupMaster();
        Player* playerMaster = nullptr;

        //Are there any non-bot players in the group?
        if (!newMaster || newMaster->GetPlayerbotAI())
            for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
            {
                Player* member = gref->getSource();

                if (!member)
                    continue;

                if (member == bot)
                    continue;

                if (member == newMaster)
                    continue;

                if (!member->IsInWorld())
                    continue;

                if (!member->IsInGroup(bot, true))
                    continue;

                //Do not make bots your master if they are nog group leader.
                if (member->GetPlayerbotAI() && !bot->InBattleGround())
                    continue;

                if (bot->InBattleGround())
                    continue;

                // same BG
                if (bot->InBattleGround() && bot->GetBattleGround()->GetTypeId() == BATTLEGROUND_AV && !member->GetPlayerbotAI() && member->InBattleGround() && bot->GetMapId() == member->GetMapId())
                {
                    // TODO disable move to objective if have master in bg
                    continue;

                    if (!group->SameSubGroup(bot, member))
                        continue;

                    if (member->GetLevel() < bot->GetLevel())
                        continue;

                    // follow real player only if he has more honor/arena points
                    bool isArena = false;
#ifndef MANGOSBOT_ZERO
                    if (bot->GetBattleGround()->IsArena())
                        isArena = true;
#endif
                    if (isArena)
                    {
                        if (group->IsLeader(member->GetObjectGuid()))
                        {
                            playerMaster = member;
                            break;
                        }
                        else
                            continue;
                    }
                    else
                    {
#ifndef MANGOSBOT_ZERO
                        uint32 honorpts = member->GetHonorPoints();
                        if (bot->GetHonorPoints() && honorpts < bot->GetHonorPoints())
                            continue;
#else
                        if (bot->GetHonorRankInfo().rank >= member->GetHonorRankInfo().rank)
                            continue;
#endif
                    }

                    playerMaster = member;
                    continue;
                }

                newMaster = member;
                break;
            }

        if (!newMaster && playerMaster)
        {
            newMaster = playerMaster;
        }

        if (newMaster && (!master || master != newMaster) && bot != newMaster)
        {
            master = newMaster;
            SetMaster(newMaster);
            ResetStrategies();

            if (sRandomPlayerbotMgr.IsFreeBot(bot))
            {
                std::string defaultMovementStrategy = GetDefaultMovementStrategy();
                ChangeStrategy("+" + defaultMovementStrategy, BotState::BOT_STATE_NON_COMBAT);
            }

            if (GetMaster() == GetGroupMaster())
            {
                TellPlayer(master, BOT_TEXT("hello_follow"));
            }
            else
            {
                TellPlayer(master, BOT_TEXT("hello"));
            }
        }
    }

    // fix bots in BG not having proper strategies
#ifdef MANGOSBOT_ZERO
    if (bot->InBattleGround() && !HasStrategy("battleground", BotState::BOT_STATE_NON_COMBAT))
        ResetStrategies();
#else
    if ((bot->InBattleGround() && (!bot->IsBeingTeleported() && !bot->InArena()) && !HasStrategy("battleground", BotState::BOT_STATE_NON_COMBAT)) || ((!bot->IsBeingTeleported()&&bot->InArena()) && !HasStrategy("arena", BotState::BOT_STATE_NON_COMBAT)))
        ResetStrategies();
#endif

    if (master && master->IsInWorld())
	{
        // Bot movement never inherits a master's walking mode.
        bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_WALK_MODE);

        if (master->IsSitState() && aiInternalUpdateDelay < 1000)
        {
            if (!sServerFacade.isMoving(bot) && sServerFacade.GetDistance2d(bot, master) < 10.0f)
                bot->SetStandState(UNIT_STAND_STATE_SIT);
        }
        else if (aiInternalUpdateDelay < 1000)
            bot->SetStandState(UNIT_STAND_STATE_STAND);

        if (!group && sRandomPlayerbotMgr.IsFreeBot(bot) && !IsRealPlayer())
        {
            bot->GetPlayerbotAI()->SetMaster(nullptr);
        }
	}
	else if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_WALK_MODE)) bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_WALK_MODE);
    else if ((aiInternalUpdateDelay < 1000) && bot->IsSitState()) bot->SetStandState(UNIT_STAND_STATE_STAND);

#ifndef MANGOSBOT_ZERO
    if (bot->IsFlying() && !bot->IsFreeFlying())
    {
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING2);
#endif
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_CAN_FLY))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_CAN_FLY);
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_LEVITATING);
    }
#endif

    if (bot->IsTaxiFlying())
    {
        return;
    }


}

void PlayerbotAI::ReInitCurrentEngine()
{
    // [heal 2026-10-19 站长口径] 状态切换（combat↔noncombat↔dead↔reaction）会走到这里。
    //   原来是**无条件** InterruptSpell() ⇒ 一条还在读、而且目标依然缺血的治疗会被无缘无故掐掉
    //   （观感就是"治疗自己打断自己、加不上血"）。
    //   注意：这**不影响**预读打断 —— 那是由策略 HealInterruptStrategy + HealTargetFullHealthTrigger
    //   主动判定的（目标已满 / 这一发只会溢出），优先级和判据都不动。
    if (!IsResurrectingPartyMember())
        InterruptSpell(true, /*keepUsefulHeals*/ true);
    currentEngine->Init();
}

void PlayerbotAI::ChangeStrategy(const std::string& names, BotState type)
{
    if(type == BotState::BOT_STATE_ALL)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            Engine* engine = engines[i];
            if (engine)
            {
                engine->ChangeStrategy(names);
            }
        }
    }
    else
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            engine->ChangeStrategy(names);
        }
    }
}

void PlayerbotAI::PrintStrategies(Player* requester, BotState type)
{
    if (type == BotState::BOT_STATE_ALL)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            Engine* engine = engines[i];
            if (engine)
            {
                engine->PrintStrategies(requester, BotStateToString(BotState(i)));
            }
        }
    }
    else
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            engine->PrintStrategies(requester, BotStateToString(type));
        }
    }
}

void PlayerbotAI::ClearStrategies(BotState type)
{
    if (type == BotState::BOT_STATE_ALL)
    {
        for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
        {
            Engine* engine = engines[i];
            if (engine)
            {
                engine->removeAllStrategies();
            }
        }
    }
    else
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            engine->removeAllStrategies();
        }
    }
}

std::list<std::string_view> PlayerbotAI::GetStrategies(BotState type)
{
    // Can't get all strategies for all engines
    if (type != BotState::BOT_STATE_ALL)
    {
        Engine* engine = engines[(uint8)type];
        if (engine)
        {
            return engine->GetStrategies();
        }
    }

    return std::list<std::string_view>();
}

bool PlayerbotAI::CanDoSpecificAction(const std::string& name, bool isUseful, bool isPossible)
{
    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        Engine* engine = engines[i];
        if(engine)
        {
            if(engine->CanExecuteAction(name, isUseful, isPossible))
            {
                return true;
            }
        }
    }

    return false;
}

bool PlayerbotAI::DoSpecificAction(const std::string& name, Event event, bool silent)
{
    Player* requester = event.getOwner();
    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        Engine* engine = engines[i];
        if(engine)
        {
            ActionResult res = engine->ExecuteAction(name, event);
            switch (res)
            {
                case ACTION_RESULT_OK:
                {
                    if (!silent)
                    {
                        PlaySound(TEXTEMOTE_NOD);
                    }

                    return true;
                }

                case ACTION_RESULT_IMPOSSIBLE:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": impossible";
                        TellError(requester, out.str());
                        PlaySound(TEXTEMOTE_NO);
                    }

                    return false;
                }

                case ACTION_RESULT_USELESS:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": useless";
                        TellError(requester, out.str());
                        PlaySound(TEXTEMOTE_NO);
                    }

                    return false;
                }

                case ACTION_RESULT_FAILED:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": failed";
                        TellError(requester, out.str());
                    }

                    return false;
                }

                default:
                {
                    if (!silent)
                    {
                        std::ostringstream out;
                        out << name << ": unknown action";
                        TellError(requester, out.str());
                    }

                    return false;
                }
            }
        }
        else
        {
            if (!silent)
            {
                std::ostringstream out;
                out << name << ": engine not ready";
                TellError(requester, out.str());
            }
        }
    }

    return false;
}

bool PlayerbotAI::PlaySound(uint32 emote)
{
    if (EmotesTextSoundEntry const* soundEntry = FindTextSoundEmoteFor(emote, bot->getRace(), bot->getGender()))
    {
        if (!EmoteActionBase::AllowFeedback(this, emote))
            return false;
        bot->PlayDistanceSound(soundEntry->SoundId);
        return true;
    }

    return false;
}

bool PlayerbotAI::PlayEmote(uint32 emote)
{
    if (!EmoteActionBase::AllowFeedback(this, emote))
        return false;
    WorldPacket data(SMSG_TEXT_EMOTE);
    data << (TextEmotes)emote;
    data << urand(0, EmoteAction::GetNumberOfEmoteVariants((TextEmotes)emote, bot->getRace(), bot->getGender()) - 1);
    data << ((master && (sServerFacade.GetDistance2d(bot, master) < 30.0f) && urand(0, 1)) ? master->GetObjectGuid() : (bot->GetSelectionGuid() && urand(0, 1)) ? bot->GetSelectionGuid() : ObjectGuid());
    bot->GetSession()->HandleTextEmoteOpcode(data);

    return false;
}

bool PlayerbotAI::ContainsStrategy(StrategyType type)
{
    for (uint8 i = 0 ; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        if(engines[i])
        {
            if (engines[i]->ContainsStrategy(type))
            {
                return true;
            }
        }
    }

    return false;
}

bool PlayerbotAI::HasStrategy(const std::string& name, BotState type)
{
    // Can't check the strategy for all engines at once
    if(type != BotState::BOT_STATE_ALL)
    {
        const uint8 typeIndex = (uint8)type;
        if (engines[typeIndex])
        {
            return engines[typeIndex]->HasStrategy(name);
        }
    }

    return false;
}

void PlayerbotAI::InitializeGroupBehavior(Player* inviter)
{
    if (!inviter) return;
    if (bot->isAFK()) bot->ToggleAFK();
    bool const freeBot = sRandomPlayerbotMgr.IsFreeBot(bot);
    if (freeBot) SetMaster(inviter);
    // Resolve defaults AFTER the real owner and verified specialization are set.
    // Both normal invites and .添加 enter this exact combat/movement initialization.
    // A new group must not inherit an override from the previous group.
    aiObjectContext->GetValue<GuidPosition>("manual follow target")->Set(GuidPosition());
    aiObjectContext->GetValue<ObjectGuid>("follow target")->Reset();
    ResetStrategies();
    if (freeBot) ChangeStrategy("+" + GetDefaultMovementStrategy(), BotState::BOT_STATE_NON_COMBAT);
    ChangeStrategy("-lfg,-bg", BotState::BOT_STATE_NON_COMBAT);
    Reset();
    if (PlayerbotAI* masterAI = inviter->GetPlayerbotAI())
    {
        Formation* formation = masterAI->GetAiObjectContext()->GetValue<Formation*>("formation")->Get();
        FormationValue* value = (FormationValue*)GetAiObjectContext()->GetValue<Formation*>("formation");
        if (formation && value) value->Load(formation->getName());
    }
    sRandomPlayerbotMgr.RememberHumanGroup(bot->GetGroup(), inviter);
}

void PlayerbotAI::ResetStrategies(bool autoLoad)
{
    // [2026-12-06 站长口径] **随机天赋的 bot 一个都不保留**：先做天赋体检/重刷，再重排策略。
    //   这样 `AiFactory` 按天赋页加的专精策略、DPS FSM 的 spec 判定都基于正确的 premade 天赋
    //   （线上 264 个 70 级法师只有 32 个有 premade specLink，其余随机混合；火法因此没有强化灼烧，
    //   整场只放火球、不补灼烧）。失败日志由 `RepairPremadeTalents()` 内部 60 秒节流。
    {
        std::string talentError;
        playerbot::RepairPremadeTalents(bot, talentError);
    }

#ifdef GenerateBotTests
    std::map<uint8, std::vector<std::string>> testStrategies;
    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        for (std::string_view strat : engines[i]->GetStrategies())
        {
            if (strat.rfind("test::", 0) == 0)
                testStrategies[i].push_back(std::string(strat));
        }
    }
#endif

    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        engines[i]->initMode = true;
        engines[i]->removeAllStrategies();
    }

    AiFactory::AddDefaultCombatStrategies(bot, this, engines[(uint8)BotState::BOT_STATE_COMBAT]);
    AiFactory::AddDefaultNonCombatStrategies(bot, this, engines[(uint8)BotState::BOT_STATE_NON_COMBAT]);
    AiFactory::AddDefaultDeadStrategies(bot, this, engines[(uint8)BotState::BOT_STATE_DEAD]);
    AiFactory::AddDefaultReactionStrategies(bot, this, reactionEngine);

    StanceValue* stanceValue = (StanceValue*)aiObjectContext->GetValue<Stance*>("stance");

    if (stanceValue)
    {
        if (IsTank(bot))
            stanceValue->Load("turnback");
        else if (!IsRanged(bot))
            stanceValue->Load("behind");
        else
            stanceValue->Load("near");
    }

    if (autoLoad && HasPlayerRelation()) sPlayerbotDbStore.Load(this);

    if (bot->GetGroup() && !IsGroupLeader())
        engines[(uint8)BotState::BOT_STATE_NON_COMBAT]->ChangeStrategy("+follow,-wander");
    aiObjectContext->GetValue<ObjectGuid>("follow target")->Reset();

    // A prepared specialization survives saved strategy loads and master changes.
    playerbot::EnforceBotSpecializationStrategies(bot);

#ifdef GenerateBotTests
    for (auto& [state, strats] : testStrategies)
    {
        for (const auto& strat : strats)
            engines[state]->addStrategy(strat);
    }
#endif

    for (uint8 i = 0; i < (uint8)BotState::BOT_STATE_ALL; i++)
    {
        engines[i]->initMode = false;
        engines[i]->Init();
    }
}

bool PlayerbotAI::IsRanged(Player* player, bool inGroup)
{
    PlayerbotAI* botAi = player->GetPlayerbotAI();
    if (botAi)
    {
        bool isRanged = botAi->ContainsStrategy(STRATEGY_TYPE_RANGED);
        if (inGroup || isRanged)
            return isRanged;
    }

    switch (player->getClass())
    {
    case CLASS_PALADIN:
    case CLASS_WARRIOR:
    case CLASS_ROGUE:
#ifdef MANGOSBOT_TWO
    case CLASS_DEATH_KNIGHT:
#endif
        return false;
    case CLASS_DRUID:
        return !HasAnyAuraOf(player, "cat form", "bear form", "dire bear form", NULL);
    }
    return true;
}

bool PlayerbotAI::IsMelee(Player* player, bool inGroup)
{
    return !IsRanged(player, inGroup);
}

bool PlayerbotAI::IsTank(Player* player, bool inGroup)
{
    PlayerbotAI* botAi = player->GetPlayerbotAI();
    if (botAi)
    {
        bool isTank = botAi->ContainsStrategy(STRATEGY_TYPE_TANK);
        if (inGroup || isTank)
            return isTank;
    }

    BotRoles botRoles = AiFactory::GetPlayerRoles(player);

    return (botRoles & BOT_ROLE_TANK) != 0;
}

// [2026-11-12 站长口径] 真人队长在队时，机器人**不主动开怪**：
//   以前坦克 FSM 的 Pickup 会对"没人打"的站桩怪直接起手（远程拉/嘲讽），
//   在真人带的队里表现成"机器人抢着拉怪"，和人类队长的节奏打架。
bool PlayerbotAI::GroupLedByHuman()
{
    Player* bot = GetBot();
    if (!bot)
        return false;

    Group* group = bot->GetGroup();
    if (!group)
        return false;

    ObjectGuid const leaderGuid = group->GetLeaderGuid();
    if (leaderGuid.IsEmpty() || leaderGuid == bot->GetObjectGuid())
        return false;

    Player* leader = sObjectMgr.GetPlayer(leaderGuid);
    return leader && !leader->GetPlayerbotAI();
}

bool PlayerbotAI::IsHeal(Player* player, bool inGroup)
{
    PlayerbotAI* botAi = player->GetPlayerbotAI();
    if (botAi)
    {
        bool isHeal = botAi->ContainsStrategy(STRATEGY_TYPE_HEAL);
        if (inGroup || isHeal)
            return isHeal;
    }

    BotRoles botRoles = AiFactory::GetPlayerRoles(player);

    return (botRoles & BOT_ROLE_HEALER) != 0;
}

namespace MaNGOS
{

    class UnitByGuidInRangeCheck
    {
    public:
        UnitByGuidInRangeCheck(WorldObject const* obj, ObjectGuid guid, float range) : i_obj(obj), i_range(range), i_guid(guid) {}
        WorldObject const& GetFocusObject() const { return *i_obj; }
        bool operator()(Unit* u)
        {
            return u->GetObjectGuid() == i_guid && i_obj->IsWithinDistInMap(u, i_range);
        }
    private:
        WorldObject const* i_obj;
        float i_range;
        ObjectGuid i_guid;
    };

    class GameObjectByGuidInRangeCheck
    {
    public:
        GameObjectByGuidInRangeCheck(WorldObject const* obj, ObjectGuid guid, float range) : i_obj(obj), i_range(range), i_guid(guid) {}
        WorldObject const& GetFocusObject() const { return *i_obj; }
        bool operator()(GameObject* u)
        {
            if (u && i_obj->IsWithinDistInMap(u, i_range) && sServerFacade.isSpawned(u) && u->GetGOInfo() && u->GetObjectGuid() == i_guid)
                return true;

            return false;
        }
    private:
        WorldObject const* i_obj;
        float i_range;
        ObjectGuid i_guid;
    };

};


Unit* PlayerbotAI::GetUnit(ObjectGuid guid)
{
    if (!guid)
        return NULL;

    Map* map = bot->GetMap();
    if (!map)
        return NULL;

    return sObjectAccessor.GetUnit(*bot, guid);
}

Unit* PlayerbotAI::GetUnit(CreatureDataPair const* creatureDataPair)
{
    if (!creatureDataPair)
        return NULL;

    ObjectGuid guid(HIGHGUID_UNIT, creatureDataPair->second.id, creatureDataPair->first);

    if (!guid)
        return NULL;

    Map* map = sMapMgr.FindMap(creatureDataPair->second.mapid);

    if (!map)
        return NULL;

    return map->GetUnit(guid);
}


Creature* PlayerbotAI::GetCreature(ObjectGuid guid) const
{
    if (!guid)
        return NULL;

    Map* map = bot->GetMap();
    if (!map)
        return NULL;

    return map->GetCreature(guid);
}

Creature* PlayerbotAI::GetAnyTypeCreature(ObjectGuid guid) const
{
    if (!guid)
        return NULL;

    Map* map = bot->GetMap();
    if (!map)
        return NULL;

    return map->GetAnyTypeCreature(guid);
}

GameObject* PlayerbotAI::GetGameObject(ObjectGuid guid)
{
    if (!guid)
        return NULL;

    Map* map = bot->GetMap();
    if (!map)
        return NULL;

    return map->GetGameObject(guid);
}

GameObject* PlayerbotAI::GetGameObject(GameObjectDataPair const* gameObjectDataPair)
{
    if (!gameObjectDataPair)
        return NULL;

    ObjectGuid guid(HIGHGUID_GAMEOBJECT, gameObjectDataPair->second.id, gameObjectDataPair->first);

    if (!guid)
        return NULL;

    Map* map = sMapMgr.FindMap(gameObjectDataPair->second.mapid);

    if (!map)
        return NULL;

    return map->GetGameObject(guid);
}

WorldObject* PlayerbotAI::GetWorldObject(ObjectGuid guid)
{
    if (!guid)
        return NULL;

    Map* map = bot->GetMap();
    if (!map)
        return NULL;

    return map->GetWorldObject(guid);
}

std::vector<Player*> PlayerbotAI::GetPlayersInGroup()
{
    std::vector<Player*> members;

    Group* group = bot->GetGroup();

    if (!group)
        return members;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();

        if (member->GetPlayerbotAI() && !member->GetPlayerbotAI()->IsRealPlayer())
            continue;

        members.push_back(ref->getSource());
    }

    return members;
}

void PlayerbotAI::DropQuest(uint32 questIdToDrop)
{
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        if (questId == questIdToDrop)
        {
            bot->SetQuestSlot(slot, 0);

            //We ignore unequippable quest items in this case, its' still be equipped
            bot->TakeQuestSourceItem(questId, false);

            bot->SetQuestStatus(questId, QUEST_STATUS_NONE);
            bot->getQuestStatusMap()[questId].m_rewarded = false;

            //TODO should probably also remove quest items?

            return;
        }
    }
}

std::vector<const Quest*> PlayerbotAI::GetAllCurrentQuests()
{
    std::vector<const Quest*> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        result.push_back(sObjectMgr.GetQuestTemplate(questId));
    }

    return result;
}

std::vector<const Quest*> PlayerbotAI::GetCurrentIncompleteQuests()
{
    std::vector<const Quest*> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        QuestStatus status = bot->GetQuestStatus(questId);
        if (status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
        {
            result.push_back(sObjectMgr.GetQuestTemplate(questId));
        }
    }

    return result;
}

std::set<uint32> PlayerbotAI::GetAllCurrentQuestIds()
{
    std::set<uint32> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        result.insert(questId);
    }

    return result;
}

std::set<uint32> PlayerbotAI::GetCurrentIncompleteQuestIds()
{
    std::set<uint32> result;

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
        {
            continue;
        }

        QuestStatus status = bot->GetQuestStatus(questId);
        if (status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
        {
            result.insert(questId);
        }
    }

    return result;
}

const Quest* PlayerbotAI::GetCurrentIncompleteQuestWithId(uint32 pQuestId)
{
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        if (pQuestId == questId && status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
            return sObjectMgr.GetQuestTemplate(questId);
    }

    return nullptr;
}

bool PlayerbotAI::HasCurrentIncompleteQuestWithId(uint32 pQuestId)
{
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        if (pQuestId == questId && status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_NONE)
            return true;
    }

    return false;
}

/*
* @return vector of pair<quest, count>
*/
std::vector<std::pair<const Quest*, uint32>> PlayerbotAI::GetCurrentQuestsRequiringItemId(uint32 itemId)
{
    std::vector<std::pair<const Quest*, uint32>> result;

    if (!itemId)
    {
        return result;
    }

    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 questId = bot->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;

        QuestStatus status = bot->GetQuestStatus(questId);
        const Quest* quest = sObjectMgr.GetQuestTemplate(questId);
        for (uint8 i = 0; i < std::size(quest->ReqItemId); ++i)
        {
            if (quest->ReqItemId[i] == itemId)
            {
                result.push_back(std::pair(quest, quest->ReqItemCount[i]));
                break;
            }
        }
    }

    return result;
}

const AreaTableEntry* PlayerbotAI::GetCurrentArea()
{
    return GetAreaEntryByAreaID(sServerFacade.GetAreaId(bot));
}

const AreaTableEntry* PlayerbotAI::GetCurrentZone()
{
    return GetAreaEntryByAreaID(sTerrainMgr.GetZoneId(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ()));
}

/*
* @return localized area_name
*/
std::string PlayerbotAI::GetLocalizedAreaName(const AreaTableEntry* entry)
{
    return entry->area_name[BroadcastHelper::GetLocale()];
}

bool PlayerbotAI::IsInCapitalCity()
{
    AreaTableEntry const* current_area = GetAreaEntryByAreaID(sServerFacade.GetAreaId(bot));
    if (!current_area)
    {
        return false;
    }
    return current_area->flags & AREA_FLAG_CAPITAL;
}

ChatChannelSource PlayerbotAI::GetChatChannelSource(Player* bot, uint32 type, std::string channelName)
{
    if (type == CHAT_MSG_CHANNEL)
    {
        if (channelName == "World")
        {
            return ChatChannelSource::SRC_WORLD;
        }
        else
        {
            ChannelMgr* cMgr = channelMgr(bot->GetTeam());
            if (!cMgr)
            {
                return ChatChannelSource::SRC_UNDEFINED;
            }

            const Channel* channel = cMgr->GetChannel(channelName, bot);

            if (channel)
            {
                switch (channel->GetChannelId())
                {
                case ChatChannelId::GENERAL:
                {
                    return ChatChannelSource::SRC_GENERAL;
                }
                case ChatChannelId::TRADE:
                {
                    return ChatChannelSource::SRC_TRADE;
                }
                case ChatChannelId::LOCAL_DEFENSE:
                {
                    return ChatChannelSource::SRC_LOCAL_DEFENSE;
                }
                case ChatChannelId::WORLD_DEFENSE:
                {
                    return ChatChannelSource::SRC_WORLD_DEFENSE;
                }
                case ChatChannelId::LOOKING_FOR_GROUP:
                {
                    return ChatChannelSource::SRC_LOOKING_FOR_GROUP;
                }
                case ChatChannelId::GUILD_RECRUITMENT:
                {
                    return ChatChannelSource::SRC_GUILD_RECRUITMENT;
                }
                default:
                    return ChatChannelSource::SRC_UNDEFINED;
                }
            }
        }
    }
    else
    {
        switch (type)
        {
        case CHAT_MSG_WHISPER:
        {
            return ChatChannelSource::SRC_WHISPER;
        }
        case CHAT_MSG_SAY:
        {
            return ChatChannelSource::SRC_SAY;
        }
        case CHAT_MSG_YELL:
        {
            return ChatChannelSource::SRC_YELL;
        }
        case CHAT_MSG_GUILD:
        {
            return ChatChannelSource::SRC_GUILD;
        }
        case CHAT_MSG_PARTY:
#ifdef MANGOSBOT_TWO
        case CHAT_MSG_PARTY_LEADER:
#endif
        {
            return ChatChannelSource::SRC_PARTY;
        }
        case CHAT_MSG_RAID:
        case CHAT_MSG_RAID_LEADER:
        {
            return ChatChannelSource::SRC_RAID;
        }
        case CHAT_MSG_EMOTE:
        {
            return ChatChannelSource::SRC_EMOTE;
        }
        case CHAT_MSG_TEXT_EMOTE:
        {
            return ChatChannelSource::SRC_TEXT_EMOTE;
        }
        default:
            return ChatChannelSource::SRC_UNDEFINED;
        }
    }

    return ChatChannelSource::SRC_UNDEFINED;
}

bool PlayerbotAI::SayToGuild(std::string msg, bool likePlayer)
{
    if (msg.empty())
    {
        return false;
    }

    if (bot->GetGuildId())
    {
        if (Guild* guild = sGuildMgr.GetGuildById(bot->GetGuildId()))
        {

            for (auto& player : sRandomPlayerbotMgr.GetPlayers())
            {
                if (player.second->GetGuildId() == bot->GetGuildId())
                {
                    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
                        sPlayerbotAIConfig.llmBotToBotChatChance))
                    {
                        WorldPacket packet_template(CMSG_MESSAGECHAT);

                        uint32 lang = LANG_UNIVERSAL;

                        packet_template << CHAT_MSG_GUILD;
                        packet_template << LANG_UNIVERSAL;
                        packet_template << msg;

                        std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

                        bot->GetSession()->QueuePacket(std::move(packetPtr));
                        return true;
                    }
                    break;
                }
            }
            if (!guild->HasRankRight(bot->GetRank(), GR_RIGHT_GCHATSPEAK))
            {
                return false;
            }

            guild->BroadcastToGuild(bot->GetSession(), msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToWorld(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    //no zone
    if (Channel* worldChannel = cMgr->GetChannel("World", bot))
    {
        worldChannel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
        return true;
    }

    return false;
}

bool PlayerbotAI::SayToGeneral(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    AreaTableEntry const* current_zone = GetCurrentZone();
    if (!current_zone)
    {
        return false;
    }

    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone
        if (channel && channel->GetChannelId() == ChatChannelId::GENERAL
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(current_zone)))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToTrade(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    //can only be used in major cities (bugged in TBC, players only join City versions if they logout/login within a city)
    if (!IsInCapitalCity())
    {
        return false;
    }

#ifndef MANGOSBOT_ZERO
    //Workaround for TBC - just reroute to General chat (if bot is in city)
    //Trade and GuildRecruitment channels are broken in TBC
    //Currently in magons TBC, if you switch zones, then you join "Trade - <zone>" and "GuildRecruitment - <zone>"
    //which is a core bug, should be "Trade - City" and "GuildRecruitment - City" in both 1.12 and TBC
    //but if you (actual player) logout in a city and log back in - you join "City" versions
    return SayToGeneral(msg);
#else
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        if (channel && channel->GetChannelId() == ChatChannelId::TRADE
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(GetAreaEntryByAreaID(ImportantAreaId::CITY))))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
#endif
}

bool PlayerbotAI::SayToLFG(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

#ifndef MANGOSBOT_ZERO
    //Workaround for TBC - just reroute to General chat
    //LFG requires to be joined in LFG queue, so no point in using it
    return SayToGeneral(msg);
#else
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone
        if (channel && channel->GetChannelId() == ChatChannelId::LOOKING_FOR_GROUP)
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
#endif
}

bool PlayerbotAI::SayToLocalDefense(std::string msg)
{
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    AreaTableEntry const* current_zone = GetCurrentZone();
    if (!current_zone)
    {
        return false;
    }

    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone
        if (channel && channel->GetChannelId() == ChatChannelId::LOCAL_DEFENSE
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(current_zone)))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToWorldDefense(std::string msg)
{
#ifdef MANGOSBOT_ZERO
    //check if 11 honor rank
    if (bot->GetHonorRankInfo().rank < 11)
    {
        return false;
    }
#endif
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        if (channel && channel->GetChannelId() == ChatChannelId::WORLD_DEFENSE)
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::SayToGuildRecruitment(std::string msg)
{
    //check for bot's level? level 60?
    if (msg.empty())
    {
        return false;
    }

    ChannelMgr* cMgr = channelMgr(bot->GetTeam());
    if (!cMgr)
    {
        return false;
    }

    //can only be used in major cities
    if (!IsInCapitalCity())
    {
        return false;
    }

#ifndef MANGOSBOT_ZERO
    //Workaround for TBC - just reroute to General chat (if bot is in city)
    //Trade and GuildRecruitment channels are broken in TBC
    //Currently in magons TBC, if you switch zones, then you join "Trade - <zone>" and "GuildRecruitment - <zone>"
    //which is a core bug, should be "Trade - City" and "GuildRecruitment - City" in both 1.12 and TBC
    //but if you (actual player) logout in a city and log back in - you join "City" versions
    return SayToGeneral(msg);
#else
    for (auto const& [key, channel] : cMgr->GetChannels())
    {
        //check for current zone (can only be used in major cities)
        if (channel && channel->GetChannelId() == ChatChannelId::GUILD_RECRUITMENT
            && boost::algorithm::contains(channel->GetName(), GetLocalizedAreaName(GetAreaEntryByAreaID(ImportantAreaId::CITY))))
        {
            channel->Say(bot, msg.c_str(), LANG_UNIVERSAL);
            return true;
        }
    }

    return false;
#endif
}

bool PlayerbotAI::SayToParty(std::string msg, bool likePlayer)
{
    if (!bot->GetGroup())
    {
        return false;
    }

    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
        sPlayerbotAIConfig.llmBotToBotChatChance))
    {
        for (auto reciever : GetPlayersInGroup())
        {
            if (likePlayer || reciever->isRealPlayer())
            {
                WorldPacket packet_template(CMSG_MESSAGECHAT);

                uint32 lang = LANG_UNIVERSAL;

                packet_template << CHAT_MSG_PARTY;
                packet_template << LANG_UNIVERSAL;
                packet_template << msg;

                std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

                bot->GetSession()->QueuePacket(std::move(packetPtr));
                return true;
            }
        }
    }

    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_PARTY, msg.c_str(), LANG_UNIVERSAL, CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());

    for (auto reciever : GetPlayersInGroup())
    {
        sServerFacade.SendPacket(reciever, data);
    }

    return true;
}

bool PlayerbotAI::SayToRaid(std::string msg)
{
    if (!bot->GetGroup() || !bot->GetGroup()->IsRaidGroup())
    {
        return false;
    }

    WorldPacket data;
    ChatHandler::BuildChatPacket(data, CHAT_MSG_RAID, msg.c_str(), LANG_UNIVERSAL, CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());

    for (auto reciever : GetPlayersInGroup())
    {
        sServerFacade.SendPacket(reciever, data);
    }

    return true;
}

bool PlayerbotAI::Yell(std::string msg, bool likePlayer)
{
    uint32 lang = LANG_UNIVERSAL;
    if (bot->GetTeam() == ALLIANCE)
    {
        lang =  LANG_COMMON;
    }
    else
    {
        lang = LANG_ORCISH;
    }

    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
        sPlayerbotAIConfig.llmBotToBotChatChance))
    {
        if (likePlayer || this->HasPlayerNearby(sWorld.getConfig(CONFIG_FLOAT_LISTEN_RANGE_YELL)))
        {
            WorldPacket packet_template(CMSG_MESSAGECHAT);

            packet_template << CHAT_MSG_YELL;
            packet_template << lang;
            packet_template << msg;

            std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

            bot->GetSession()->QueuePacket(std::move(packetPtr));
            return true;
        }
    }

    bot->Yell(msg, lang);

    return true;
}

bool PlayerbotAI::Say(std::string msg, bool likePlayer)
{
    uint32 lang = LANG_UNIVERSAL;
    if (bot->GetTeam() == ALLIANCE)
    {
        lang =  LANG_COMMON;
    }
    else
    {
        lang = LANG_ORCISH;
    }

    if (likePlayer || (sPlayerbotAIConfig.llmEnabled > 0 && (HasStrategy("ai chat", BotState::BOT_STATE_NON_COMBAT) || sPlayerbotAIConfig.llmEnabled == 3) &&
        sPlayerbotAIConfig.llmBotToBotChatChance))
    {
        if (likePlayer || this->HasPlayerNearby(sWorld.getConfig(CONFIG_FLOAT_LISTEN_RANGE_SAY)))
        {

            WorldPacket packet_template(CMSG_MESSAGECHAT);

            packet_template << CHAT_MSG_SAY;
            packet_template << lang;
            packet_template << msg;

            std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(packet_template));

            bot->GetSession()->QueuePacket(std::move(packetPtr));
            return true;
        }
    }

    bot->Say(msg, lang);

    return true;
}

bool PlayerbotAI::Whisper(std::string msg, std::string receiverName, bool likePlayer)
{
    ObjectGuid receiver = sObjectMgr.GetPlayerGuidByName(receiverName);
    Player* rPlayer = sObjectMgr.GetPlayer(receiver);

    if (!rPlayer)
    {
        return false;
    }

    if (rPlayer == bot)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, msg.c_str(), LANG_UNIVERSAL, bot->GetChatTag(), bot->GetObjectGuid(), bot->GetName());
        rPlayer->GetSession()->SendPacket(data);

        return true;
    }

    if (bot->GetTeam() == ALLIANCE)
    {
        bot->Whisper(msg, LANG_COMMON, receiver);
    }
    else
    {
        bot->Whisper(msg, LANG_ORCISH, receiver);
    }

    return true;
}

bool PlayerbotAI::TellPlayerNoFacing(Player* player, std::string text, PlayerbotSecurityLevel securityLevel, bool isPrivate, bool noRepeat, bool ignoreSilent)
{
    if(!player)
        return false;

    if (!ignoreSilent && HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT))
        return false;

    time_t lastSaid = whispers[text];
    if (!noRepeat || !lastSaid || (time(0) - lastSaid) >= sPlayerbotAIConfig.repeatDelay / 1000)
    {
        whispers[text] = time(0);

        if (m_recordMessages)
        {
            m_recordedMessages.push_back(text);
        }

        std::vector<Player*> recievers;

        ChatMsg type = CHAT_MSG_SYSTEM;

        if (!isPrivate && bot->GetGroup())
        {
            recievers = GetPlayersInGroup();
            if(!recievers.empty())
            {
                type = bot->GetGroup()->IsRaidGroup() ? CHAT_MSG_RAID : CHAT_MSG_PARTY;
            }
        }

        if (type == CHAT_MSG_SYSTEM && HasRealPlayerMaster())
            type = CHAT_MSG_WHISPER;

        if (type == CHAT_MSG_SYSTEM && (sPlayerbotAIConfig.randomBotSayWithoutMaster || HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT)))
            type = CHAT_MSG_SAY;

        if (type == CHAT_MSG_SYSTEM && player->isRealPlayer())
            type = CHAT_MSG_WHISPER;

        if ((sPlayerbotAIConfig.hasLog("chat_log.csv") && HasStrategy("debug log", BotState::BOT_STATE_NON_COMBAT)) || HasStrategy("debug logname", BotState::BOT_STATE_NON_COMBAT))
        {
            std::ostringstream out;
            out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
            out << bot->GetName() << ",";
            out << std::fixed << std::setprecision(2);

            out << std::to_string(bot->getRace()) << ",";
            out << std::to_string(bot->getClass()) << ",";
            float subLevel = GetLevelFloat();

            out << subLevel << ",";
            out << std::fixed << std::setprecision(2);
            WorldPosition(bot).printWKT(out);

            out << type << ",";
            out << text;

            if (HasStrategy("debug logname", BotState::BOT_STATE_NON_COMBAT))
            {
                std::string fileName = "chat_log_";
                fileName += bot->GetName();
                fileName += ".csv";
                if (!sPlayerbotAIConfig.isLogOpen(fileName))
                    sPlayerbotAIConfig.openLog(fileName, "a", true);
                sPlayerbotAIConfig.log(fileName, out.str().c_str());
            }
            else
                sPlayerbotAIConfig.log("chat_log.csv", out.str().c_str());
        }

        WorldPacket data;

        switch (type)
        {
            case CHAT_MSG_SAY:
            {
                bot->Say(text, (bot->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                return true;
            }

            case CHAT_MSG_RAID:
            {
                this->SayToRaid(text.c_str());

                return true;
            }
            case CHAT_MSG_PARTY:
            {
                SayToParty(text.c_str());

                return true;
            }

            case CHAT_MSG_WHISPER:
            {
                if (!IsTellAllowed(player, securityLevel))
                    return false;

                if (!HasRealPlayerMaster() && !player->isRealPlayer())
                    return false;

                whispers[text] = time(0);

                if (currentChat.second >= time(0))
                   type = currentChat.first;

                if (type == CHAT_MSG_ADDON)
                {
                    text = "BOT\t" + text;

                    ChatHandler::BuildChatPacket(data, type == CHAT_MSG_ADDON ? CHAT_MSG_PARTY : type, text.c_str(), type == CHAT_MSG_ADDON ? LANG_ADDON : LANG_UNIVERSAL, CHAT_TAG_NONE, bot->GetObjectGuid(), bot->GetName());
                    sServerFacade.SendPacket(player, data);
                    return true;
                }

                this->Whisper(text, player->GetName());
                return true;
            }

            default:
                return true;
        }
    }

    return true;
}

bool PlayerbotAI::TellError(Player* player, std::string text, PlayerbotSecurityLevel securityLevel, bool ignoreSilent)
{
    if (!IsTellAllowed(player, securityLevel) || !IsSafe(player) || player->GetPlayerbotAI())
        return false;

    if (!ignoreSilent && HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT))
        return false;

    PlayerbotMgr* mgr = player->GetPlayerbotMgr();
    if (mgr) mgr->TellError(bot->GetName(), text);

    return false;
}

bool PlayerbotAI::IsTellAllowed(Player* player, PlayerbotSecurityLevel securityLevel)
{
    if (!player || player->IsBeingTeleported())
        return false;

    if (!GetSecurity()->CheckLevelFor(securityLevel, true, player))
        return false;

    if (sPlayerbotAIConfig.whisperDistance && !bot->GetGroup() && sRandomPlayerbotMgr.IsFreeBot(bot) &&
            player->GetSession()->GetSecurity() < SEC_GAMEMASTER &&
            (bot->GetMapId() != player->GetMapId() || sServerFacade.GetDistance2d(bot, player) > sPlayerbotAIConfig.whisperDistance))
        return false;

    return true;
}

bool PlayerbotAI::TellPlayer(Player* player, std::string text, PlayerbotSecurityLevel securityLevel, bool isPrivate, bool ignoreSilent)
{
    if (!TellPlayerNoFacing(player, text, securityLevel, isPrivate, ignoreSilent))
        return false;

    if (player && !player->IsBeingTeleported() && !sServerFacade.isMoving(bot) && !sServerFacade.IsInCombat(bot) && bot->GetMapId() == player->GetMapId() && !bot->IsTaxiFlying() && !bot->IsFlying())
    {
        if (!sServerFacade.IsInFront(bot, player, sPlayerbotAIConfig.sightDistance, EMOTE_ANGLE_IN_FRONT))
            sServerFacade.SetFacingTo(bot, player);

        bot->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
    }

    return true;
}

bool IsRealAura(Player* bot, Aura const* aura, Unit* unit)
{
    if (!aura)
        return false;

    if (!sServerFacade.IsHostileTo(unit, bot))
        return true;

    uint32 stacks = aura->GetStackAmount();
    if (stacks >= aura->GetSpellProto()->StackAmount)
        return true;

    if (aura->GetCaster() == bot || IsPositiveSpell(aura->GetSpellProto()) || aura->IsAreaAura())
        return true;

    return false;
}

bool PlayerbotAI::HasAura(std::string name, Unit* unit, bool maxStack, bool checkIsOwner, int maxAuraAmount, bool hasMyAura, int minDuration, int auraTypeId)
{
    if (!unit)
        return false;

    std::wstring wnamepart;

    std::vector<uint32> ids = chatHelper.SpellIds(name);

    if (ids.empty())
    {
        //sLog.outError("Please add %s to spell list", name.c_str());
        if (!Utf8toWStr(name, wnamepart))
            return 0;

        wstrToLower(wnamepart);
    }

    int auraAmount = 0;

	for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; auraType++)
	{
        if (auraTypeId != TOTAL_AURAS && auraType != auraTypeId)
            continue;

		Unit::AuraList const& auras = unit->GetAurasByType((AuraType)auraType);

        if (auras.empty())
            continue;

        for (Unit::AuraList::const_iterator i = auras.begin(); i != auras.end(); ++i)
        {
            Aura* aura = *i;
            if (!aura)
                continue;

            if (ids.empty())
            {
                const std::string auraName = aura->GetSpellProto()->SpellName[0];
                if (auraName.empty() || auraName.length() != wnamepart.length() || !Utf8FitTo(auraName, wnamepart))
                    continue;
            }
            else
            {
                if (std::find(ids.begin(), ids.end(), aura->GetSpellProto()->Id) == ids.end())
                    continue;
            }

			if (IsRealAura(bot, aura, unit))
            {
                if (hasMyAura && aura->GetHolder())
                {
                    if (aura->GetHolder()->GetCasterGuid() == bot->GetObjectGuid())
                        return true;
                    else
                        continue;
                }

                if (checkIsOwner && aura->GetHolder())
                {
                    if (aura->GetHolder()->GetCasterGuid() != bot->GetObjectGuid())
                        continue;
                }

                uint32 maxStackAmount = aura->GetSpellProto()->StackAmount;
                uint32 maxProcCharges = aura->GetSpellProto()->procCharges;

                if (maxStack)
                {
                    if (maxStackAmount && aura->GetStackAmount() >= maxStackAmount)
                        auraAmount++;

                    if (maxProcCharges && aura->GetHolder()->GetAuraCharges() >= maxProcCharges)
                        auraAmount++;
                }
                else
                    auraAmount++;

                bool minDurationPassed = true;

                if (minDuration > 0)
                {
                    int32 auraDuration = aura->GetHolder()->GetAuraDuration();
                    minDurationPassed = minDuration <= auraDuration;
                }

                if (maxAuraAmount < 0 && minDurationPassed)
                    return auraAmount > 0;
            }
		}
    }

    if (maxAuraAmount >= 0)
    {
        return auraAmount == maxAuraAmount || (auraAmount > 0 && auraAmount <= maxAuraAmount);
    }

    return false;
}

bool PlayerbotAI::HasAura(uint32 spellId, Unit* unit, bool checkOwner)
{
    Aura* aura = GetAura(spellId, unit, checkOwner);
    return aura != nullptr;
}

Aura* PlayerbotAI::GetAura(uint32 spellId, Unit* unit, bool checkIsOwner)
{
    Aura* aura = nullptr;
    if (spellId != 0 && unit)
    {
        for (uint32 effect = EFFECT_INDEX_0; effect <= EFFECT_INDEX_2; effect++)
        {
            Aura* auraTmp = ((Unit*)unit)->GetAura(spellId, (SpellEffectIndex)effect);
            if (IsRealAura(bot, auraTmp, (Unit*)unit))
            {
                if (checkIsOwner)
                {
                    if (aura->GetHolder() && aura->GetHolder()->GetCasterGuid() == bot->GetObjectGuid())
                    {
                        aura = auraTmp;
                        break;
                    }
                }
                else
                {
                    aura = auraTmp;
                    break;
                }
            }
        }
    }

    return aura;
}

Aura* PlayerbotAI::GetAura(std::string name, Unit* unit, bool checkIsOwner)
{
    if (!name.empty() && unit)
    {
        std::wstring wnamepart;
        std::vector<uint32> ids = chatHelper.SpellIds(name);

        if (ids.empty())
        {
            //sLog.outError("Please add %s to spell list", name.c_str());
            if (!Utf8toWStr(name, wnamepart))
                return 0;

            wstrToLower(wnamepart);
        }

        for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; auraType++)
        {
            Unit::AuraList const& auras = unit->GetAurasByType((AuraType)auraType);

            if (auras.empty())
                continue;

            for (Unit::AuraList::const_iterator i = auras.begin(); i != auras.end(); ++i)
            {
                Aura* aura = *i;
                if (!aura)
                    continue;

                if (ids.empty())
                {
                    const std::string auraName = aura->GetSpellProto()->SpellName[0];
                    if (auraName.empty() || auraName.length() != wnamepart.length() || !Utf8FitTo(auraName, wnamepart))
                        continue;
                }
                else
                {
                    if (std::find(ids.begin(), ids.end(), aura->GetSpellProto()->Id) == ids.end())
                        continue;
                }

                if (IsRealAura(bot, aura, unit))
                {
                    if (checkIsOwner && aura->GetHolder())
                    {
                        if (aura->GetHolder()->GetCasterGuid() == bot->GetObjectGuid())
                        {
                            return aura;
                        }
                    }
                    else
                    {
                        return aura;
                    }
                }
            }
        }
    }

    return nullptr;
}

std::vector<Aura*> PlayerbotAI::GetAuras(Unit* unit, bool allAuras, bool positive)
{
    std::vector<Aura*> outAuras;
    for (uint32 auraType = SPELL_AURA_BIND_SIGHT; auraType < TOTAL_AURAS; auraType++)
    {
        Unit::AuraList const& auras = unit->GetAurasByType((AuraType)auraType);

        if (auras.empty())
            continue;

        for (Unit::AuraList::const_iterator i = auras.begin(); i != auras.end(); ++i)
        {
            Aura* aura = *i;
            if (aura)
            {
                if (allAuras || (positive && aura->IsPositive()) || (!positive && !aura->IsPositive()))
                {
                    outAuras.push_back(aura);
                }
            }
        }
    }

    return outAuras;
}

bool PlayerbotAI::HasAnyAuraOf(Unit* player, ...)
{
    if (!player)
        return false;

    va_list vl;
    va_start(vl, player);

    const char* cur;
    do {
        cur = va_arg(vl, const char*);
        if (cur && HasAura(cur, player)) {
            va_end(vl);
            return true;
        }
    }
    while (cur);

    va_end(vl);
    return false;
}

bool PlayerbotAI::GetSpellRange(std::string name, float* maxRange, float* minRange, Unit const* target)
{
    // Copied from Spell::GetMinMaxRange
    const uint32 spellId = aiObjectContext->GetValue<uint32>("spell id", name)->Get();
    if(spellId)
    {
        const SpellEntry* spellInfo = sServerFacade.LookupSpellInfo(spellId);
        if (spellInfo)
        {
            const SpellRangeEntry* spellRangeEntry = sServerFacade.LookupSpellRangeEntry(spellInfo->rangeIndex);
            if(spellRangeEntry)
            {
                float spellMinRange = 0.0f, spellMaxRange = 0.0f, rangeMod = 0.0f;
                if (spellRangeEntry->Flags & SPELL_RANGE_FLAG_MELEE)
                {
                    rangeMod = bot->GetCombinedCombatReach(target ? target : bot, true);
                }
                else
                {
                    float meleeRange = 0.0f;
                    if (spellRangeEntry->Flags & SPELL_RANGE_FLAG_RANGED)
                    {
                        meleeRange = bot->GetCombinedCombatReach(target ? target : bot, true);
                    }

                    spellMinRange = spellRangeEntry->minRange + meleeRange;
                    spellMaxRange = spellRangeEntry->maxRange;
                    if (target)
                    {
                        rangeMod = bot->GetCombinedCombatReach(target, false);
                        if (spellMinRange > 0.0f && !(spellRangeEntry->Flags & SPELL_RANGE_FLAG_RANGED))
                            spellMinRange += rangeMod;
                    }
                }

                if (spellInfo->HasAttribute(SPELL_ATTR_USES_RANGED_SLOT))
                {
                    if (Item* rangedWeapon = bot->GetWeaponForAttack(RANGED_ATTACK))
                    {
                        spellMaxRange *= rangedWeapon->GetProto()->RangedModRange * 0.01f;
                    }
                }

                if (Player* modOwner = bot->GetSpellModOwner())
                {
                    modOwner->ApplySpellMod(spellInfo->Id, SPELLMOD_RANGE, spellMaxRange);
                }

                spellMaxRange += rangeMod;

                if(maxRange)
                {
                    *maxRange = spellMaxRange;
                }

                if(minRange)
                {
                    *minRange = spellMinRange;
                }

                return true;
            }
        }
    }

    return false;
}

uint32 PlayerbotAI::GetSpellCastDuration(Spell* spell)
{
    uint32 spellDuration = 0;
    if(spell)
    {
        const SpellEntry* const pSpellInfo = spell->m_spellInfo;
        spellDuration = spell->GetCastTime();
        if (IsChanneledSpell(pSpellInfo))
        {
            int32 duration = GetSpellDuration(pSpellInfo);
            if (duration > 0)
            {
                spellDuration += duration;
            }
        }

        spellDuration = ceil(spellDuration);

        // fix Feign Death
        if (pSpellInfo->Id == 5384)
        {
            spellDuration = 1000;
        }
        // fix cannibalize
        else if (pSpellInfo->Id == 20577)
        {
            spellDuration = 10000;
        }

        uint32 globalCooldown = CalculateGlobalCooldown(pSpellInfo->Id);
        if (spellDuration < (int32)globalCooldown)
        {
            spellDuration = globalCooldown;
        }
    }

    return spellDuration + sPlayerbotAIConfig.reactDelay;
}

bool PlayerbotAI::HasSpell(std::string name) const
{
    return HasSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get());
}

bool PlayerbotAI::HasSpell(uint32 spellid) const
{
    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid))
    {
        return true;
    }
    else if (bot->HasSpell(spellid))
    {
        return true;
    }

    return false;
}

bool PlayerbotAI::CanCastSpell(std::string name, Unit* target, uint8 effectMask, Item* itemTarget, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    return CanCastSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get(), target, 0, true, itemTarget, ignoreRange, ignoreInCombat, ignoreMount, checkResult);
}

// [2026-10-24 站长口径] 施法观测：每 bot 一个环形缓冲（最近 6 次）
static std::map<uint64, std::deque<uint32>> s_lastCasts;
static std::mutex s_lastCastsMutex;

void PlayerbotAI::RecordSpellCast(ObjectGuid guid, uint32 spellId)
{
    if (!spellId)
        return;
    {
        std::lock_guard<std::mutex> lock(s_lastCastsMutex);
        auto& dq = s_lastCasts[guid.GetRawValue()];
        dq.push_back(spellId);
        if (dq.size() > 6)
            dq.pop_front();
    }
    // [2026-10-29 战斗取证] 技能释放计数（含失败尝试）：查"到底有没有在放技能"
    if (Player* p = sObjectMgr.GetPlayer(guid))
    {
        if (PlayerbotAI* actorAI = p->GetPlayerbotAI()) actorAI->m_skillTick.NoteSuccess();
        if (!p->isRealPlayer())
        {
            ++p->botCasts;
            ++p->botSpellCounts[spellId];
        }
    }
}

std::vector<uint32> PlayerbotAI::LastSpellCasts(ObjectGuid guid)
{
    std::lock_guard<std::mutex> lock(s_lastCastsMutex);
    std::vector<uint32> out;
    auto it = s_lastCasts.find(guid.GetRawValue());
    if (it != s_lastCasts.end())
        out.assign(it->second.begin(), it->second.end());
    return out;
}

// Both legacy party actions and emergency casts probe here. Reject
// before interrupting a heal, and check again at emission for direct actions.
static bool HoldBotLayOnHands(Player* bot, Unit* patient, uint32 spellId)
{
    switch (spellId)
    {
        case 633: case 2800: case 10310: case 27154: break;
        default: return false;
    }
    if (patient && patient != bot && (patient->GetTypeId() != TYPEID_PLAYER
        || !PlayerbotAI::IsTank(static_cast<Player*>(patient)))) return true;
    // A healer keeps the mana for sustained healing until below 20%.
    return PlayerbotAI::IsHeal(bot) && bot->GetPower(POWER_MANA) * 5u >= bot->GetMaxPower(POWER_MANA);
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, Unit* target, uint8 effectMask, bool checkHasSpell, Item* itemTarget, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    if (!IsRealPlayer() && (dpsfsm::IsForbiddenRankOneHeal(spellid) || HoldBotLayOnHands(bot, target, spellid)))
    {
        if (checkResult) *checkResult = SPELL_FAILED_SPELL_UNAVAILABLE;
        return false;
    }
    if (BotDispelBacklashRisk(bot, target ? target : bot, sServerFacade.LookupSpellInfo(spellid)))
    {
        if (checkResult) *checkResult = SPELL_FAILED_BAD_TARGETS;
        return false;
    }
    if (!spellid)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid) && pet->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_CAST_OK;
        }

        return true;
    }

    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        // Spells that can be casted while out of control
        const std::list<uint32> ignoreOutOfControllSpells = { 642, 1020, 1499, 1953, 7744, 11958, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
        if (std::find(ignoreOutOfControllSpells.begin(), ignoreOutOfControllSpells.end(), spellid) == ignoreOutOfControllSpells.end())
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_NOT_IN_CONTROL;
            }

            return false;
        }
    }

    if (!target)
        target = bot;

    if (checkHasSpell && !HasSpell(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!bot->IsSpellReady(spellid))
    {
        SpellEntry const* rejected = sServerFacade.LookupSpellInfo(spellid);
        if (bot->GetMapId() == 565 && std::getenv("BOT_KARA_AUDIT") && rejected
            && healingpause::RestoresHealth(rejected) && ai::encountergroup::IsAssignedTank(bot, target))
        {
            uint32 spellMs = 0, categoryMs = 0, gcdMs = 0;
            bool permanent = false;
            bot->GetCooldownRemainingMs(*rejected, spellMs, categoryMs, gcdMs, permanent);
            sLog.outString("[MAULGAR-HEAL-GATE] tick=%u bot=%u patient=%u spell=%u gate=readiness spell_ms=%u category_ms=%u gcd_ms=%u permanent=%u",
                WorldTimer::getMSTime(), bot->GetGUIDLow(), target->GetGUIDLow(), spellid,
                spellMs, categoryMs, gcdMs, uint32(permanent));
        }
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_READY;
        }

        return false;
    }

	SpellEntry const *spellInfo = sServerFacade.LookupSpellInfo(spellid);
	if (!spellInfo)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!IsRealPlayer() && !dpsfsm::DungeonFrostNovaAllowed(bot, spellInfo))
    {
        if (checkResult) *checkResult = SPELL_FAILED_SPELL_UNAVAILABLE;
        return false;
    }

    if (healingpause::RestoresHealth(spellInfo))
    {
        bool const paused = healingpause::Active(this);
        bool const threatHold = !paused && target && bot->IsFriend(target)
            && !ai::bosshealing::Allows(bot, bot, target, spellInfo, effectMask ? effectMask : 0x7);
        if (paused || threatHold)
        {
            if (std::getenv("BOT_KARA_AUDIT"))
                sLog.outString("[HEAL-REJECT] tick=%u instance=%u bot=%u spell=%u target=%u phase=admission gate=%s",
                    WorldTimer::getMSTime(), bot->GetInstanceId(), bot->GetGUIDLow(), spellid,
                    target ? target->GetGUIDLow() : 0u, paused ? "healing-pause" : "healing-threat");
            if (bot->GetMapId() == 565 && std::getenv("BOT_KARA_AUDIT"))
                sLog.outString("[MAULGAR-HEAL-GATE] tick=%u bot=%u patient=%u spell=%u gate=%s phase=admission",
                    WorldTimer::getMSTime(), bot->GetGUIDLow(), target->GetGUIDLow(), spellid,
                    paused ? "healing-pause" : "healing-threat");
            if (checkResult) *checkResult = SPELL_FAILED_NOT_READY;
            return false;
        }
    }
    if (BotSpellReflectionRisk(bot, target, spellInfo) || BotDispelBacklashRisk(bot, target, spellInfo))
    {
        if (checkResult) *checkResult = SPELL_FAILED_BAD_TARGETS;
        return false;
    }

    // already active next melee swing spell
    if (IsNextMeleeSwingSpell(spellInfo))
    {
        Spell* autorepeatSpell = bot->GetCurrentSpell(CURRENT_MELEE_SPELL);
        if (autorepeatSpell)
        {
            if (autorepeatSpell->m_spellInfo->Id == spellInfo->Id)
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_SPELL_IN_PROGRESS;
                }

                return false;
            }
        }
    }

	if (!itemTarget)
	{
        // Consider neutral spells (spells that are neither positive or negative (e.g. feign death, hunter traps, ...)
        const std::list<uint32> neutralSpells = { 1499, 5384, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
        const bool neutralSpell = std::find(neutralSpells.begin(), neutralSpells.end(), spellid) != neutralSpells.end();
        if(!neutralSpell)
        {
            // A dual-target dispel defaults to friendly when queried without
            // a target. A charmed raid member is currently hostile.
            bool const positiveSpell = partycontrol::CharmedMember(bot, target)
                && IsSpellHaveEffect(spellInfo, SPELL_EFFECT_DISPEL)
                ? IsPositiveSpell(spellInfo, bot, target) : IsPositiveSpell(spellInfo);
            if (positiveSpell && sServerFacade.IsHostileTo(bot, target))
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_TARGET_ENEMY;
                }

                return false;
            }

            if (!positiveSpell && sServerFacade.IsFriendlyTo(bot, target))
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_TARGET_FRIENDLY;
                }
                
                return false;
            }
        }

        bool damage = false;
        for (int32 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
        {
            // direct damage
            if (spellInfo->Effect[(SpellEffectIndex)i] == SPELL_EFFECT_SCHOOL_DAMAGE)
            {
                damage = true;
                break;
            }
            // periodic damage
            if (spellInfo->Effect[(SpellEffectIndex)i] == SPELL_EFFECT_APPLY_AURA && spellInfo->EffectBasePoints[i] >= 0)
            {
                if (spellInfo->EffectApplyAuraName[i] == SPELL_AURA_PERIODIC_DAMAGE)
                {
                    damage = true;
                    break;
                }
            }
        }

        bool const precastBanish = ai::targetadmission::CanPrecastBanish(bot, bot, spellInfo, target);
        bool immune = target->IsImmuneToSpell(spellInfo, false, effectMask, bot);
        if (!damage)
        {
            if (!immune)
            {
                for (int32 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
                    immune = target->IsImmuneToSpellEffect(spellInfo, SpellEffectIndex(i), false);
            }

            if (immune && !precastBanish)
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_IMMUNE;
                }

                return false;
            }
        }
        else
        {
            if (!immune)
                immune = target->IsImmuneToDamage(GetSpellSchoolMask(spellInfo));
                
            if (immune)
            {
                if (checkResult)
                {
                    *checkResult = SPELL_FAILED_IMMUNE;
                }

                return false;
            }
        }

        if (!ignoreRange && bot != target && sServerFacade.GetDistance2d(bot, target) > sPlayerbotAIConfig.sightDistance)
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_OUT_OF_RANGE;
            }

            return false;
        }
	}

	ObjectGuid oldSel = bot->GetSelectionGuid();
	//bot->SetSelectionGuid(target->GetObjectGuid());
	Spell *spell = new Spell(bot, spellInfo, false);

    spell->m_targets.setUnitTarget(target);
    // [2026-10-24 崩溃修] 只使用调用方**明确传入**的物品指针。
    //   原来会回落到 AI 值 "item for spell"，那个缓存可能在物品被消耗/销毁后变成野指针，
    //   随后 SpellCastTargets::setItemTarget 里解引用 ⇒ SIGSEGV（崩溃栈已确认两次）。
    spell->SetCastItem(itemTarget);
    spell->m_targets.setItemTarget(itemTarget);

    SpellCastResult result = spell->CheckCast(true);
    delete spell;
	//if (oldSel)
	//	bot->SetSelectionGuid(oldSel);

    if (checkResult)
    {
        *checkResult = result;
    }

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        case SPELL_FAILED_OUT_OF_RANGE:
        case SPELL_FAILED_LINE_OF_SIGHT:
            return ignoreRange;
        case SPELL_FAILED_AFFECTING_COMBAT:
            return ignoreInCombat;
        case SPELL_FAILED_NOT_MOUNTED:
            // The actual cast dismounts; a capability probe must not mutate movement.
            return ignoreMount || (!IsRealPlayer() && !bot->IsTaxiFlying());
        default:
            return false;
    }
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, GameObject* goTarget, uint8 effectMask, bool checkHasSpell, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    if (!spellid)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid) && pet->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_CAST_OK;
        }

        return true;
    }

    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        // Spells that can be casted while out of control
        const std::list<uint32> ignoreOutOfControllSpells = { 642, 1020, 1499, 1953, 7744, 11958, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
        if (std::find(ignoreOutOfControllSpells.begin(), ignoreOutOfControllSpells.end(), spellid) == ignoreOutOfControllSpells.end())
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_NOT_IN_CONTROL;
            }

            return false;
        }
    }

    if (checkHasSpell && !HasSpell(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!bot->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_READY;
        }

        return false;
    }

    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellid);
    if (!spellInfo)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!IsRealPlayer() && !dpsfsm::DungeonFrostNovaAllowed(bot, spellInfo))
    {
        if (checkResult) *checkResult = SPELL_FAILED_SPELL_UNAVAILABLE;
        return false;
    }

    bool damage = false;
    for (int32 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
    {
        if (spellInfo->Effect[(SpellEffectIndex)i] == SPELL_EFFECT_SCHOOL_DAMAGE)
        {
            damage = true;
            break;
        }
    }

    if (sServerFacade.GetDistance2d(bot, goTarget) > sPlayerbotAIConfig.sightDistance)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_OUT_OF_RANGE;
        }

        return false;
    }

    //ObjectGuid oldSel = bot->GetSelectionGuid();
    bot->SetSelectionGuid(goTarget->GetObjectGuid());
    Spell* spell = new Spell(bot, spellInfo, false);

    spell->m_targets.setGOTarget(goTarget);
    spell->SetCastItem(aiObjectContext->GetValue<Item*>("item for spell", spellid)->Get());
    spell->m_targets.setItemTarget(spell->GetCastItem());

    SpellCastResult result = spell->CheckCast(true);
    delete spell;
    //if (oldSel)
    //    bot->SetSelectionGuid(oldSel);

    if (checkResult)
    {
        *checkResult = result;
    }

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        case SPELL_FAILED_OUT_OF_RANGE:
            return ignoreRange;
        case SPELL_FAILED_AFFECTING_COMBAT:
            return ignoreInCombat;
        case SPELL_FAILED_NOT_MOUNTED:
            // The actual cast dismounts; a capability probe must not mutate movement.
            return ignoreMount || (!IsRealPlayer() && !bot->IsTaxiFlying());
        default:
            return false;
    }
}

bool PlayerbotAI::CanCastSpell(uint32 spellid, float x, float y, float z, uint8 effectMask, bool checkHasSpell, Item* itemTarget, bool ignoreRange, bool ignoreInCombat, bool ignoreMount, SpellCastResult* checkResult)
{
    if (!spellid)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellid) && pet->IsSpellReady(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_CAST_OK;
        }

        return true;
    }

    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        // Spells that can be casted while out of control
        const std::list<uint32> ignoreOutOfControllSpells = { 642, 1020, 1499, 1953, 7744, 11958, 13795, 13809, 13813, 14302, 14303, 14304, 14305, 14310, 14311, 14316, 14317, 27023, 27025, 34600, 49055, 49056, 49066, 49067 };
        if (std::find(ignoreOutOfControllSpells.begin(), ignoreOutOfControllSpells.end(), spellid) == ignoreOutOfControllSpells.end())
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_NOT_IN_CONTROL;
            }

            return false;
        }
    }

    if (checkHasSpell && !HasSpell(spellid))
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellid);
    if (!spellInfo)
    {
        if (checkResult)
        {
            *checkResult = SPELL_FAILED_NOT_KNOWN;
        }

        return false;
    }

    if (!IsRealPlayer() && !dpsfsm::DungeonFrostNovaAllowed(bot, spellInfo))
    {
        if (checkResult) *checkResult = SPELL_FAILED_SPELL_UNAVAILABLE;
        return false;
    }

    if (!itemTarget)
    {
        if (sqrt(bot->GetDistance(x,y,z)) > sPlayerbotAIConfig.sightDistance)
        {
            if (checkResult)
            {
                *checkResult = SPELL_FAILED_OUT_OF_RANGE;
            }

            return false;
        }
    }

    Spell* spell = new Spell(bot, spellInfo, false);

    spell->m_targets.setDestination(x, y, z);
    // [2026-10-24 崩溃修] 只使用调用方**明确传入**的物品指针。
    //   原来会回落到 AI 值 "item for spell"，那个缓存可能在物品被消耗/销毁后变成野指针，
    //   随后 SpellCastTargets::setItemTarget 里解引用 ⇒ SIGSEGV（崩溃栈已确认两次）。
    spell->SetCastItem(itemTarget);
    spell->m_targets.setItemTarget(itemTarget);

    SpellCastResult result = spell->CheckCast(true);
    delete spell;

    if (checkResult)
    {
        *checkResult = result;
    }

    switch (result)
    {
        case SPELL_FAILED_NOT_INFRONT:
        case SPELL_FAILED_NOT_STANDING:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_TRY_AGAIN:
        case SPELL_CAST_OK:
            return true;
        case SPELL_FAILED_OUT_OF_RANGE:
            return ignoreRange;
        case SPELL_FAILED_AFFECTING_COMBAT:
            return ignoreInCombat;
        case SPELL_FAILED_NOT_MOUNTED:
            // The actual cast dismounts; a capability probe must not mutate movement.
            return ignoreMount || (!IsRealPlayer() && !bot->IsTaxiFlying());
        default:
            return false;
    }
}

uint8 PlayerbotAI::GetHealthPercent(const Unit& target) const
{
   return (static_cast<float>(target.GetHealth()) / target.GetMaxHealth()) * 100;
}

uint8 PlayerbotAI::GetHealthPercent() const
{
   return GetHealthPercent(*bot);
}

uint8 PlayerbotAI::GetManaPercent(const Unit& target) const
{
   return target.GetPowerPercent();
}

uint8 PlayerbotAI::GetManaPercent() const
{
   return GetManaPercent(*bot);
}

// Short preparation buffs wait for their FSM preparation window.
static void NotePreparationDeferred(Player* bot, std::string const& detail)
{
    static std::mutex s_mutex;
    static std::unordered_map<uint32, std::pair<uint32, uint32>> s_stat;   // guid -> (上次打印 ms, 期间被拒次数)
    uint32 const nowMs = WorldTimer::getMSTime();
    uint32 const guid = bot ? bot->GetGUIDLow() : 0;

    std::lock_guard<std::mutex> lock(s_mutex);
    auto& e = s_stat[guid];
    ++e.second;
    if (!e.first || WorldTimer::getMSTimeDiff(e.first, nowMs) >= 10000)
    {
        e.first = nowMs ? nowMs : 1;
        sLog.outError("[FSM-PREP-DEFER] bot=%s preparation deferred %u times (last %s)",
            bot ? bot->GetName() : "?", e.second, detail.c_str());
        e.second = 0;
    }
}

bool PreparationActionListener::Before(Action* action, const Event& event)
{
    return !ai || !action || !ai::dpsfsm::DeferEngineFormAction(ai, action->getName());
}

static bool NeedsStationaryCast(Player* bot, SpellEntry const* info, Spell* spell)
{
    return GetSpellCastTime(info, bot, spell, false) > 0
        || (IsChanneledSpell(info) && GetSpellDuration(info) > 0);
}

bool PlayerbotAI::CastSpell(std::string name, Unit* target, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    MotionMaster::MovementScope spellMovement(*bot->GetMotionMaster(), MovementOwner::Combat, true);
    bool result = CastSpell(aiObjectContext->GetValue<uint32>("spell id", name)->Get(), target, itemTarget, waitForSpell, outSpellDuration);
    if (result)
    {
        aiObjectContext->GetValue<time_t>("last spell cast time", name)->Set(time(0));
    }

    return result;
}

// [2026-10-29 实测] 旧写法在**函数作用域退出时无条件记录**，于是被拦下来的施法也算一次：
//   实测 "arms 40 秒 621~1204 次施法"、"惩戒骑审判 375 次" 全是尝试次数。
//   现在拆成两层：CastSpell 只在**真正成功**时记账，实际逻辑在 CastSpellBody 里。
bool PlayerbotAI::CastSpell(uint32 spellId, Unit* target, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    MotionMaster::MovementScope spellMovement(*bot->GetMotionMaster(), MovementOwner::Combat, true);
    if (m_skillTick.Issued())
    {
        botcasttrace::Record(bot, spellId, target ? target->GetGUIDLow() : 0, "ai-skill-already-issued");
        return false;
    }
    if (ai::dpsfsm::DeferEngineShortPreparation(this, spellId))
    {
        botcasttrace::Record(bot, spellId, target ? target->GetGUIDLow() : 0, "ai-defer-engine-preparation");
        NotePreparationDeferred(bot, "spell=" + std::to_string(spellId));
        return false;
    }

    bool const ok = CastSpellBody(spellId, target, itemTarget, waitForSpell, outSpellDuration);
    if (ok && spellId && bot)
        PlayerbotAI::RecordSpellCast(bot->GetObjectGuid(), spellId);
    return ok;
}

bool PlayerbotAI::CastSpellBody(uint32 spellId, Unit* target, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    auto reject = [&](char const* reason, int32 result = -1, Spell const* cast = nullptr)
    {
        botcasttrace::Record(bot, spellId, target ? target->GetGUIDLow() : 0, reason, result, cast);
        return false;
    };
    if (!spellId)
        return false;

    if (!IsRealPlayer() && dpsfsm::IsForbiddenRankOneHeal(spellId))
        return reject("ai-forbidden-spell-rank");
    if (!IsRealPlayer() && HoldBotLayOnHands(bot, target, spellId))
        return reject("ai-lay-on-hands-policy");

    if (!target)
        target = bot;

    const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);
    if (!pSpellInfo || !ai::targetadmission::AllowsDispelTarget(bot, pSpellInfo, target,
        uint8((1u << MAX_EFFECT_INDEX) - 1))) return reject("ai-spell-or-target-admission");

    if (!IsRealPlayer() && !itemTarget && ai::leotheras::ReserveMana(bot,target,pSpellInfo))
        return reject("leotheras-inner-mana");
    if (!IsRealPlayer() && !targetadmission::IsManualOpening(bot, bot, sServerFacade.LookupSpellInfo(spellId), target)
        && !interrupts::AllowsSpellUse(this, spellId, target))
        return reject("ai-interrupt-policy");

    if (!IsRealPlayer() && !dpsfsm::CanStartDamageArea(bot, sServerFacade.LookupSpellInfo(spellId), target))
        return reject("ai-damage-area-policy");

    if (BotSpellReflectionRisk(bot, target, sServerFacade.LookupSpellInfo(spellId))
        || BotDispelBacklashRisk(bot, target, sServerFacade.LookupSpellInfo(spellId)))
        return reject("ai-reflection-or-backlash-risk");

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellId))
    {
        return CastPetSpell(spellId, target);
    }

    aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
    aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    MotionMaster &mm = *bot->GetMotionMaster();

    if (bot->IsTaxiFlying() || (bot->IsFlying() && !ai::encountercombat::GravityFlight(bot)))
        return reject("ai-in-flight");

	//bot->clearUnitState(UNIT_STAT_CHASE);
	//bot->clearUnitState(UNIT_STAT_FOLLOW);

	bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        botcasttrace::Record(bot, spellId, target->GetGUIDLow(), "ai-standing-up");
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

	ObjectGuid oldSel = bot->GetSelectionGuid();
	bot->SetSelectionGuid(target->GetObjectGuid());

    WorldObject* faceTo = target;
    if (!sServerFacade.IsInFront(bot, faceTo, sPlayerbotAIConfig.sightDistance, CAST_ANGLE_IN_FRONT)
        && !dpsfsm::KeepTankFacing(bot, target))
    {
        sServerFacade.SetFacingTo(bot, faceTo);
        if (!HasRealPlayerMaster())
        {
            botcasttrace::Record(bot, spellId, target->GetGUIDLow(), "ai-facing-correction");
            failWithDelay = true;
        }
    }

    if (failWithDelay)
    {
        if(waitForSpell)
        {
            SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        }

        if(outSpellDuration)
        {
            *outSpellDuration = sPlayerbotAIConfig.globalCoolDown;
        }

        return reject("ai-wait-for-posture");
    }

    Spell *spell = new Spell(bot, pSpellInfo, false);

    SpellCastTargets targets;
    if ((pSpellInfo->Targets & TARGET_FLAG_ITEM) || spellId == 1804)
    {
        spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get());
        targets.setItemTarget(spell->GetCastItem());

        if (bot->GetTradeData())
        {
            bot->GetTradeData()->SetSpell(spellId);
			delete spell;
            return true;
        }
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        if (aoe.coord_x != 0)
            targets.setDestination(aoe.coord_x, aoe.coord_y, aoe.coord_z);
        else if (target && target->GetObjectGuid() != bot->GetObjectGuid())
            targets.setDestination(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setDestination(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }
    else
    {
        targets.setUnitTarget(target);
    }

    if (spellId == 1953) // simulate blink coordinates
    {
        float angle = bot->GetOrientation();
        float distance = 20.0f;
        float fx = bot->GetPositionX() + cos(angle) * distance;
        float fy = bot->GetPositionY() + sin(angle) * distance;
        float fz = bot->GetPositionZ();

        float ox, oy, oz;
        bot->GetPosition(ox, oy, oz);
//#ifdef MANGOSBOT_TWO
//        bot->GetMap()->GetHitPosition(ox, oy, oz + max_height, fx, fy, fz, bot->GetPhaseMask(), -0.5f);
//#else
//        bot->GetMap()->GetHitPosition(ox, oy, oz + 2.0f, fx, fy, fz, -0.5f);
//#endif
        bot->UpdateAllowedPositionZ(fx, fy, fz);
        targets.setDestination(fx, fy, fz);
    }

    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
        GameObject* go = GetGameObject(loot.guid);
        if (go && sServerFacade.isSpawned(go))
        {
            targets.setGOTarget(go);
            faceTo = go;
        }
        else
        {
            Unit* creature = GetUnit(loot.guid);
            if (creature)
            {
                targets.setUnitTarget(creature);
                faceTo = creature;
            }
        }
    }

    // Fail the cast if the bot is moving and the spell is a casting/channeled spell
    bool const stationaryCast = NeedsStationaryCast(bot, pSpellInfo, spell);
    if (stationaryCast && ai::combatmovement::EscapePending(bot))
    {
        spell->cancel();
        return false;
    }
    if (stationaryCast && sServerFacade.isMoving(bot))
    {
        // always fail when jumping
        if (IsJumping() || bot->IsFalling())
        {
            reject("ai-jumping-or-falling", -1, spell);
            spell->cancel();
            return false;
        }

        StopMoving();

        // Inspect the actual post-stop state, not whether a real master is
        // nearby. If movement has not settled, retry on a later normal update;
        // do not inject a synthetic GCD or count this as a successful skill.
        if (sServerFacade.isMoving(bot))
        {
            reject("ai-still-moving", -1, spell);
            spell->cancel();
            return false;
        }
    }

    for (uint32 j = 0; j < MAX_EFFECT_INDEX; ++j)
    {
        uint8 slot = 0;
        switch (pSpellInfo->Effect[j])
        {
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT1: slot = 0; break;
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT2: slot = 1; break;
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT3: slot = 2; break;
        case SPELL_EFFECT_SUMMON_OBJECT_SLOT4: slot = 3; break;
        default: continue;
        }

        if (ObjectGuid guid = bot->m_ObjectSlotGuid[slot])
        {
            if (GameObject* obj = bot ? bot->GetMap()->GetGameObject(guid) : nullptr)
            {
                //Object is not mine because I created an object with same guid on different map. 
                //Make object mine, remove it from my list and give it back to the original owner.
                if (obj->GetOwnerGuid() != bot->GetObjectGuid())
                {
                    ObjectGuid ownerGuid = obj->GetOwnerGuid();
                    obj->SetOwnerGuid(bot->GetObjectGuid());
                    obj->SetLootState(GO_JUST_DEACTIVATED);

                    bot->RemoveGameObject(obj, false, pSpellInfo->Id != obj->GetSpellId());
                    bot->m_ObjectSlotGuid[slot].Clear();

                    obj->SetOwnerGuid(ownerGuid);
                }
            }
        }
    }


    SpellCastResult spellSuccess = bottrace::Start(spell, &targets);

    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        if (!spell->m_targets.getItemTarget())
        {
            LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
            if (!loot.IsLootPossible(bot))
            {
                spell->cancel();
                //delete spell;
                return false;
            }
        }
    }

    if (spellSuccess != SPELL_CAST_OK)
        return reject("ai-native-rejected", spellSuccess, spell);

    PlayAttackEmote(6);

    if(waitForSpell)
    {
        WaitForSpellCast(spell);
    }

    if(outSpellDuration)
    {
        *outSpellDuration = GetSpellCastDuration(spell);
    }

    if (spell->GetCastTime() || (IsChanneledSpell(pSpellInfo) && GetSpellDuration(pSpellInfo) > 0))
        aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, target->GetObjectGuid(), time(0));

    aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    // [2026-10-30 站长口径] **战斗中不要来回换目标**：每次施法都把选择对象改回旧的（常是 bot 自己）
    //   会把 `UNIT_FIELD_TARGET` 指向不可攻击的单位，下一次 `Unit::_UpdateAutoRepeatSpell()` 就会
    //   `InterruptSpell(CURRENT_AUTOREPEAT_SPELL)` ⇒ 自动射击被打断、再重挂（每挂最多一发）。
    //   正确做法：战斗中保持对准当前 victim；只有**不在战斗**或没有 victim 时才恢复旧选择。
    if (bot->IsInCombat() && bot->GetVictim())
        bot->SetSelectionGuid(bot->GetVictim()->GetObjectGuid());
    else if (oldSel)
        bot->SetSelectionGuid(oldSel);

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::formatSpell(pSpellInfo) << " spellid " << pSpellInfo->Id;
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return true;
}

bool PlayerbotAI::CastSpell(uint32 spellId, GameObject* goTarget, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    MotionMaster::MovementScope spellMovement(*bot->GetMotionMaster(), MovementOwner::Combat, true);
    if (m_skillTick.Issued()) return false;
    if (!spellId)
        return false;

    // [2026-10-31 站长口径] 状态机独占施法：引擎这一 tick 的施法被拒（见 NotePreparationDeferred 上面的说明）。
    if (ai::dpsfsm::DeferEngineShortPreparation(this, spellId))
    {
        NotePreparationDeferred(bot, "spell=" + std::to_string(spellId));
        return false;
    }

    aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
    aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    MotionMaster& mm = *bot->GetMotionMaster();

    if (bot->IsFlying() || bot->IsTaxiFlying())
        return false;

    //bot->clearUnitState(UNIT_STAT_CHASE);
    //bot->clearUnitState(UNIT_STAT_FOLLOW);

    bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

    WorldObject* faceTo = goTarget;
    if (!sServerFacade.IsInFront(bot, faceTo, sPlayerbotAIConfig.sightDistance, CAST_ANGLE_IN_FRONT))
    {
        sServerFacade.SetFacingTo(bot, faceTo);
        //failWithDelay = true;
    }

    if (failWithDelay)
    {
        if (waitForSpell)
        {
            SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        }

        if (outSpellDuration)
        {
            *outSpellDuration = sPlayerbotAIConfig.globalCoolDown;
        }

        return false;
    }

    const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);
    Spell* spell = new Spell(bot, pSpellInfo, false);

    SpellCastTargets targets;
    if (pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        if (aoe.coord_x != 0)
            targets.setDestination(aoe.coord_x, aoe.coord_y, aoe.coord_z);
        else if (goTarget && goTarget->GetObjectGuid() != bot->GetObjectGuid())
            targets.setDestination(goTarget->GetPositionX(), goTarget->GetPositionY(), goTarget->GetPositionZ());
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setDestination(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }

    targets.setGOTarget(goTarget);
    spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get());
    targets.setItemTarget(spell->GetCastItem());

    if (goTarget->GetGoType() == GAMEOBJECT_TYPE_CHEST)
    {
        auto context = GetAiObjectContext();
        AI_VALUE(LootObjectStack*, "available loot")->Add(goTarget->GetObjectGuid());
    }

    if (spellId == 1953) // simulate blink coordinates
    {
        float angle = bot->GetOrientation();
        float distance = 20.0f;
        float fx = bot->GetPositionX() + cos(angle) * distance;
        float fy = bot->GetPositionY() + sin(angle) * distance;
        float fz = bot->GetPositionZ();

        float ox, oy, oz;
        bot->GetPosition(ox, oy, oz);
        //#ifdef MANGOSBOT_TWO
        //        bot->GetMap()->GetHitPosition(ox, oy, oz + max_height, fx, fy, fz, bot->GetPhaseMask(), -0.5f);
        //#else
        //        bot->GetMap()->GetHitPosition(ox, oy, oz + 2.0f, fx, fy, fz, -0.5f);
        //#endif
        bot->UpdateAllowedPositionZ(fx, fy, fz);
        targets.setDestination(fx, fy, fz);
    }

    // Fail the cast if the bot is moving and the spell is a casting/channeled spell
    bool const stationaryCast = NeedsStationaryCast(bot, pSpellInfo, spell);
    if (stationaryCast && ai::combatmovement::EscapePending(bot))
    {
        spell->cancel();
        return false;
    }
    if (stationaryCast && sServerFacade.isMoving(bot))
    {
        // always fail when jumping
        if (IsJumping() || bot->IsFalling())
        {
            spell->cancel();
            return false;
        }

        StopMoving();

        // Inspect the actual post-stop state, not whether a real master is
        // nearby. If movement has not settled, retry on a later normal update;
        // do not inject a synthetic GCD or count this as a successful skill.
        if (sServerFacade.isMoving(bot))
        {
            spell->cancel();
            return false;
        }
    }

    SpellCastResult spellSuccess = bottrace::Start(spell, &targets);
    if (spellSuccess != SPELL_CAST_OK)
        return false;

    PlayAttackEmote(6);

    if (waitForSpell)
    {
        WaitForSpellCast(spell);
    }

    if (outSpellDuration)
    {
        *outSpellDuration = GetSpellCastDuration(spell);
    }

    if (spell->GetCastTime() || (IsChanneledSpell(pSpellInfo) && GetSpellDuration(pSpellInfo) > 0))
        aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, goTarget->GetObjectGuid(), time(0));

    aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::formatSpell(pSpellInfo) << " spellid " << pSpellInfo->Id;
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return (m_skillTick.NoteSuccess(), true);
}

bool PlayerbotAI::CastSpell(uint32 spellId, float x, float y, float z, Item* itemTarget, bool waitForSpell, uint32* outSpellDuration)
{
    MotionMaster::MovementScope spellMovement(*bot->GetMotionMaster(), MovementOwner::Combat, true);
    if (m_skillTick.Issued()) return false;
    if (!spellId)
        return false;

    if (!IsRealPlayer() && !dpsfsm::CanStartDamageArea(bot, sServerFacade.LookupSpellInfo(spellId), x, y, z))
        return false;

    // [2026-10-31 站长口径] 状态机独占施法：引擎这一 tick 的施法被拒（见 NotePreparationDeferred 上面的说明）。
    if (ai::dpsfsm::DeferEngineShortPreparation(this, spellId))
    {
        NotePreparationDeferred(bot, "spell=" + std::to_string(spellId));
        return false;
    }

    Pet* pet = bot->GetPet();
    if (pet && pet->HasSpell(spellId))
    {
        return CastPetSpell(spellId, nullptr);
    }

    aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
    aiObjectContext->GetValue<time_t>("stay time")->Set(0);

    MotionMaster& mm = *bot->GetMotionMaster();

    if (bot->IsFlying() || bot->IsTaxiFlying())
        return false;

    bot->clearUnitState(UNIT_STAT_CHASE);
    bot->clearUnitState(UNIT_STAT_FOLLOW);

    bool failWithDelay = false;
    if (!bot->IsStandState())
    {
        bot->SetStandState(UNIT_STAND_STATE_STAND);
        failWithDelay = true;
    }

    ObjectGuid oldSel = bot->GetSelectionGuid();

    if (!sServerFacade.isMoving(bot)) sServerFacade.SetFacingTo(bot, bot->GetAngleAt(bot->GetPositionX(), bot->GetPositionY(), x, y));

    if (failWithDelay)
    {
        if (waitForSpell)
        {
            SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        }

        if (outSpellDuration)
        {
            *outSpellDuration = sPlayerbotAIConfig.globalCoolDown;
        }

        return false;
    }

    const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);
    Spell* spell = new Spell(bot, pSpellInfo, false);

    SpellCastTargets targets;
    if ((pSpellInfo->Targets & TARGET_FLAG_ITEM) || spellId == 1804)
    {
        spell->SetCastItem(itemTarget ? itemTarget : aiObjectContext->GetValue<Item*>("item for spell", spellId)->Get());
        targets.setItemTarget(spell->GetCastItem());

        if (bot->GetTradeData())
        {
            bot->GetTradeData()->SetSpell(spellId);
            delete spell;
            return (m_skillTick.NoteSuccess(), true);
        }
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation aoe = aiObjectContext->GetValue<WorldLocation>("aoe position")->Get();
        targets.setDestination(x, y, z);
    }
    else if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setDestination(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
    }
    else
    {
        return false;
    }

    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        return false;
    }

    // Fail the cast if the bot is moving and the spell is a casting/channeled spell
    bool const stationaryCast = NeedsStationaryCast(bot, pSpellInfo, spell);
    if (stationaryCast && ai::combatmovement::EscapePending(bot))
    {
        spell->cancel();
        return false;
    }
    if (stationaryCast && sServerFacade.isMoving(bot))
    {
        // always fail when jumping
        if (IsJumping() || bot->IsFalling())
        {
            spell->cancel();
            return false;
        }

        StopMoving();

        // Inspect the actual post-stop state, not whether a real master is
        // nearby. If movement has not settled, retry on a later normal update;
        // do not inject a synthetic GCD or count this as a successful skill.
        if (sServerFacade.isMoving(bot))
        {
            spell->cancel();
            return false;
        }
    }

    if (bottrace::Start(spell, &targets) != SPELL_CAST_OK) return false;
    if (pSpellInfo->Effect[0] == SPELL_EFFECT_OPEN_LOCK ||
        pSpellInfo->Effect[0] == SPELL_EFFECT_SKINNING)
    {
        if (!spell->m_targets.getItemTarget())
        {
            LootObject loot = *aiObjectContext->GetValue<LootObject>("loot target");
            if (!loot.IsLootPossible(bot))
            {
                spell->cancel();
                //delete spell;
                return false;
            }
        }
    }

    if (waitForSpell)
    {
        WaitForSpellCast(spell);
    }

    if (outSpellDuration)
    {
        *outSpellDuration = GetSpellCastDuration(spell);
    }

    aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, bot->GetObjectGuid(), time(0));
    aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    if (oldSel)
        bot->SetSelectionGuid(oldSel);

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::formatSpell(pSpellInfo) << " spellid " << pSpellInfo->Id;
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return (m_skillTick.NoteSuccess(), true);
}

bool PlayerbotAI::CastPetSpell(uint32 spellId, Unit* target)
{
    if (BotDispelBacklashRisk(bot, target ? target : bot, sServerFacade.LookupSpellInfo(spellId)))
        return false;
    Pet* pet = bot->GetPet();
    if (pet && spellId && pet->HasSpell(spellId))
    {
        auto IsAutocastActive = [&pet, &spellId]() -> bool
        {
            for (AutoSpellList::iterator i = pet->m_autospells.begin(); i != pet->m_autospells.end(); ++i)
            {
                if (*i == spellId)
                {
                    return true;
                }
            }

            return false;
        };

        // Send pet spell action packet
        uint8 flag = ACT_PASSIVE;
        if (IsAutocastable(spellId))
        {
            flag = IsAutocastActive() ? ACT_ENABLED : ACT_DISABLED;
        }

        uint32 command = (flag << 24) | spellId;

        WorldPacket data(CMSG_PET_ACTION);
        data << pet->GetObjectGuid();
        data << command;
        data << (target ? target->GetObjectGuid() : ObjectGuid());
        bot->GetSession()->HandlePetAction(data);
        return true;
    }

    return false;
}

bool PlayerbotAI::CanCastVehicleSpell(uint32 spellId, Unit* target)
{
#ifdef MANGOSBOT_TWO
    if (!spellId)
        return false;

    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (!transportInfo || !transportInfo->IsOnVehicle())
        return false;

    Unit* vehicle = (Unit*)transportInfo->GetTransport();

    // do not allow if no spells
    VehicleSeatEntry const* seat = transportInfo ? vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat()) : nullptr;
    if (seat && !seat->HasFlag(SEAT_FLAG_CAN_CAST))
        return false;

    bool canControl = seat ? (seat->HasFlag(SEAT_FLAG_CAN_CONTROL)) : false;

    if (!vehicle)
        return false;

    Unit* spellTarget = target;

    if (!spellTarget)
        spellTarget = vehicle;

    if (!spellTarget)
        return false;

#ifdef MANGOS
    if (vehicle->HasSpellCooldown(spellId))
        return false;
#endif
#ifdef CMANGOS
    if (!vehicle->IsSpellReady(spellId))
        return false;
#endif

    SpellEntry const* spellInfo = sServerFacade.LookupSpellInfo(spellId);
    if (!spellInfo)
        return false;

    // check BG siege position set in BG Tactics
    PositionEntry siegePos = GetAiObjectContext()->GetValue<ai::PositionMap&>("position")->Get()["bg siege"];

    // do not cast spell on self if spell is location based
    if (!(siegePos.isSet() || spellTarget != vehicle) && spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        return false;

    uint32 CastingTime = !IsChanneledSpell(spellInfo) ? GetSpellCastTime(spellInfo, vehicle) : GetSpellDuration(spellInfo);

    if (CastingTime && vehicle->IsMoving())
        return false;

    if (vehicle != spellTarget && sServerFacade.GetDistance2d(vehicle, spellTarget) > 120.0f)
        return false;

    if (!target && siegePos.isSet())
    {
        if (sServerFacade.GetDistance2d(vehicle, siegePos.x, siegePos.y) > 120.0f)
            return false;
    }

    Spell* spell = new Spell(vehicle, spellInfo, false);

    WorldLocation dest;
    if (siegePos.isSet())
        dest = WorldLocation(bot->GetMapId(), siegePos.x, siegePos.y, siegePos.z, 0);
    else if (spellTarget != vehicle)
        dest = WorldLocation(spellTarget->GetMapId(), spellTarget->GetPosition());

    if (spellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        spell->m_targets.setDestination(dest.coord_x, dest.coord_y, dest.coord_z);
    else if (spellTarget != vehicle)
    {
        spell->m_targets.setUnitTarget(spellTarget);
    }

    SpellCastResult result = spell->CheckCast(true);
    delete spell;

    switch (result)
    {
    case SPELL_FAILED_NOT_INFRONT:
    case SPELL_FAILED_NOT_STANDING:
    case SPELL_FAILED_UNIT_NOT_INFRONT:
    case SPELL_FAILED_MOVING:
    case SPELL_FAILED_TRY_AGAIN:
    case SPELL_CAST_OK:
        return true;
    default:
        return false;
    }
#endif
    return false;
}

bool PlayerbotAI::CastVehicleSpell(uint32 spellId, Unit* target, float projectileSpeed, bool needTurn)
{
#ifdef MANGOSBOT_TWO
    if (!spellId)
        return false;

    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (!transportInfo || !transportInfo->IsOnVehicle())
        return false;

    Unit* vehicle = (Unit*)transportInfo->GetTransport();

    // do not allow if no spells
    VehicleSeatEntry const* seat = transportInfo ? vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat()) : nullptr;
    if (!seat->HasFlag(SEAT_FLAG_CAN_CAST))
        return false;

    bool canControl = seat ? (seat->HasFlag(SEAT_FLAG_CAN_CONTROL)) : false;
    bool canTurn = seat ? (seat->HasFlag(SEAT_FLAG_ALLOW_TURNING)) : false;

    if (!vehicle)
        return false;

    Unit* spellTarget = target;

    if (!spellTarget)
        spellTarget = vehicle;

    if (!spellTarget)
        return false;

    SpellEntry const* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);

    // check BG siege position set in BG Tactics
    PositionEntry siegePos = GetAiObjectContext()->GetValue<ai::PositionMap&>("position")->Get()["bg siege"];
    if (!target && siegePos.isSet())
    {
        if (sServerFacade.GetDistance2d(vehicle, siegePos.x, siegePos.y) > 120.0f)
            return false;
    }

    // do not cast spell on self if spell is location based
    if (!(siegePos.isSet() || spellTarget != vehicle) && pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
        return false;

    if (canControl)
    {
        //aiObjectContext->GetValue<LastMovement&>("last movement")->Get().Set(NULL);
        //aiObjectContext->GetValue<time_t>("stay time")->Set(0);
    }

    MotionMaster& mm = *vehicle->GetMotionMaster();

    //bot->clearUnitState(UNIT_STAT_CHASE);
    //bot->clearUnitState(UNIT_STAT_FOLLOW);

    //ObjectGuid oldSel = bot->GetSelectionGuid();
    //bot->SetSelectionGuid(target->GetObjectGuid());

    // turn vehicle if target is not in front
    bool failWithDelay = false;
    if (spellTarget != vehicle && (canControl || canTurn) && needTurn)
    {
        if (!sServerFacade.IsInFront(vehicle, spellTarget, 100.0f, CAST_ANGLE_IN_FRONT))
        {
            vehicle->SetFacingToObject(spellTarget);
            failWithDelay = true;
        }
    }

    if (siegePos.isSet() && (canControl || canTurn))
    {
        vehicle->SetFacingTo(vehicle->GetAngle(siegePos.x, siegePos.y));
    }

    if (failWithDelay)
    {
        SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        return false;
    }

    Spell* spell = new Spell(vehicle, pSpellInfo, false);

    SpellCastTargets targets;
    if ((spellTarget != vehicle || siegePos.isSet()) && pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION)
    {
        WorldLocation dest;
        if (spellTarget != vehicle)
            dest = WorldLocation(spellTarget->GetMapId(), spellTarget->GetPosition());
        else if (siegePos.isSet())
            dest = WorldLocation(bot->GetMapId(), siegePos.x + frand(-5.0f, 5.0f), siegePos.y + frand(-5.0f, 5.0f), siegePos.z, 0.0f);
        else
            return false;

        targets.setDestination(dest.coord_x, dest.coord_y, dest.coord_z);
        targets.setSpeed(projectileSpeed);
        float distanceToDest = sqrt(vehicle->GetPosition().GetDistance(Position(dest.coord_x, dest.coord_y, dest.coord_z, 0.0f)));
        float elev = 0.01f;
        if (distanceToDest < 25.0f)
            elev = 0.04f;
        else if (distanceToDest < 55.0f)
            elev = 0.22f;
        else if (distanceToDest < 85.0f)
            elev = 0.42f;
        else if (distanceToDest < 95.0f)
            elev = 0.70f;
        else if (distanceToDest < 110.0f)
            elev = 0.88f;
        else
            elev = 1.0f;

        targets.setElevation(elev);
    }
    if (pSpellInfo->Targets & TARGET_FLAG_SOURCE_LOCATION)
    {
        targets.setSource(vehicle->GetPositionX(), vehicle->GetPositionY(), vehicle->GetPositionZ());
    }

    if (target && !(pSpellInfo->Targets & TARGET_FLAG_DEST_LOCATION))
    {
        targets.setUnitTarget(spellTarget);
    }

#ifdef MANGOS
    spell->prepare(&targets);
#endif
#ifdef CMANGOS
    if (bottrace::Start(spell, &targets) != SPELL_CAST_OK) return false;
#endif

    if (canControl && !vehicle->IsStopped() && spell->GetCastTime())
    {
        vehicle->StopMoving();
        SetAIInternalUpdateDelay(sPlayerbotAIConfig.globalCoolDown);
        spell->cancel();
        //delete spell;
        return false;
    }

    WaitForSpellCast(spell);

    //aiObjectContext->GetValue<LastSpellCast&>("last spell cast")->Get().Set(spellId, target->GetObjectGuid(), time(0));
    //aiObjectContext->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();

    if (HasStrategy("debug spell", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Casting " << ChatHelper::formatSpell(pSpellInfo) << " spellid " << pSpellInfo->Id;
        TellPlayerNoFacing(GetMaster() ? GetMaster() : bot, out);
    }

    return true;
#endif
    return false;
}

bool PlayerbotAI::IsInVehicle(bool canControl, bool canCast, bool canAttack, bool canTurn, bool fixed, std::string vehicleName)
{
#ifdef MANGOSBOT_TWO
    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (!transportInfo || !transportInfo->GetTransport() || !transportInfo->IsOnVehicle())
        return false;

    // get vehicle
    Unit* vehicle = (Unit*)transportInfo->GetTransport();
    if (!vehicle || !vehicle->IsAlive())
        return false;

    if (!vehicleName.empty())
    {
        std::wstring wnamepart;

        if (!Utf8toWStr(vehicleName, wnamepart))
            return 0;

        wstrToLower(wnamepart);
        char firstSymbol = tolower(vehicleName[0]);
        int spellLength = wnamepart.length();

        const char* name = vehicle->GetName();
        if (tolower(name[0]) != firstSymbol || strlen(name) != spellLength || !Utf8FitTo(name, wnamepart))
            return false;
    }

    if (!vehicle->GetVehicleInfo())
        return false;

    // get seat
    VehicleSeatEntry const* seat = vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat());
    if (!seat)
        return false;

    if (!(canControl || canCast || canAttack || canTurn || fixed))
        return true;

    if (canControl)
        return seat->HasFlag(SEAT_FLAG_CAN_CONTROL) && (vehicle->GetVehicleInfo()->GetVehicleEntry()->m_flags & VEHICLE_FLAG_FIXED_POSITION) == 0;

    if (canCast)
        return seat->HasFlag(SEAT_FLAG_CAN_CAST);

    if (canAttack)
        return seat->HasFlag(SEAT_FLAG_CAN_ATTACK);

    if (canTurn)
        return seat->HasFlag(SEAT_FLAG_ALLOW_TURNING);

    if (fixed)
        return vehicle->GetVehicleInfo()->GetVehicleEntry()->m_flags & VEHICLE_FLAG_FIXED_POSITION;

#endif
    return false;
}

void PlayerbotAI::WaitForSpellCast(Spell *spell)
{
    SetAIInternalUpdateDelay(GetSpellCastDuration(spell));
}

bool PlayerbotAI::IsOpeningPrecast()
{
    return dpsfsm::IsOpeningHealCast(bot);
}

bool PlayerbotAI::IsResurrectingPartyMember()
{
    if (bot->IsInCombat() || !bot->GetGroup())
        return false;
    Spell* spell = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!spell || spell->getState() == SPELL_STATE_FINISHED)
        return false;
    for (uint32 effect : spell->m_spellInfo->Effect)
        if (effect == SPELL_EFFECT_RESURRECT || effect == SPELL_EFFECT_RESURRECT_NEW)
        {
            Unit* target = GetUnit(spell->m_targets.getUnitTargetGuid());
            return target && bot->IsInGroup(target) && target->IsInMap(bot) && target->GetDeathState() == CORPSE;
        }
    return false;
}

bool PlayerbotAI::IsCurrentHealUseful()
{
    // The FSM owns late overheal cancellation. Emergency escape still uses
    // explicit core interruption/movement, rather than this maintenance guard.
    if (dpsfsm::OwnsCurrentHealCast(bot))
        return true;

    // [precast 2026-10-19 站长口径] 判据覆盖**所有**治疗技能：普通读条 + 引导，且用统一的 IsHealSpell。
    //   与 HealTargetFullHealthTrigger（预读打断）同一口径：目标已满 / 这一发过半溢出 ⇒ "不需要读完"。
    static CurrentSpellTypes const kCastSlots[] = { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL };

    for (CurrentSpellTypes slot : kCastSlots)
    {
        Spell* currentSpell = bot->GetCurrentSpell(slot);
        if (!currentSpell || currentSpell->getState() != SPELL_STATE_CASTING)
            continue;

        if (!PlayerbotAI::IsHealSpell(currentSpell->m_spellInfo))
            continue;

        Unit* target = currentSpell->m_targets.getUnitTarget();
        if (!target || !target->IsInWorld())
            continue;

        uint32 const needHeal = target->GetMaxHealth() - target->GetHealth();
        if (!needHeal)
            continue;   // 目标已满 ⇒ 该掐（与预读打断同一口径）

        // 这一发几乎全是溢出（能溢出掉一半以上）⇒ 也算"不需要读完"
        uint32 const healValue = currentSpell->GetDamage();
        if (healValue > needHeal && float(needHeal * 100.0f) / healValue < 50.0f)
            continue;

        return true;
    }

    return false;
}

void PlayerbotAI::InterruptSpell(bool withMeleeAndAuto, bool keepUsefulHeals)
{
    // [heal 2026-10-19] 只拦"目标依然缺血"的治疗，其它施法一律照旧打断。
    //   预读打断（HealInterruptStrategy）走的是"interrupt current spell"动作，
    //   最终调用的是 InterruptSpell(false)（keepUsefulHeals 默认 false），因此不受影响。
    if (keepUsefulHeals && IsCurrentHealUseful())
        return;

    for (int type = CURRENT_MELEE_SPELL; type < CURRENT_CHANNELED_SPELL; type++)
    {
        if (!withMeleeAndAuto)
        {
            if (type == CURRENT_MELEE_SPELL || type == CURRENT_AUTOREPEAT_SPELL)
                continue;
        }
        Spell* currentSpell = bot->GetCurrentSpell((CurrentSpellTypes)type);
        if (currentSpell && currentSpell->CanBeInterrupted())
        {
            bot->InterruptSpell((CurrentSpellTypes)type);
            SpellInterrupted(currentSpell->m_spellInfo->Id);
        }
    }
}

bool PlayerbotAI::RemoveAura(const std::string& name)
{
    const Aura* aura = GetAura(name, bot);
    if (aura)
    {
        const uint32 spellId = aura->GetSpellProto()->Id;
        if (spellId > 0)
        {
            bot->RemoveAurasDueToSpell(spellId);
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, std::string spell)
{
    uint32 spellid = aiObjectContext->GetValue<uint32>("spell id", spell)->Get();
    return IsInterruptableSpellCasting(target, spellid);
}

bool PlayerbotAI::IsInterruptableSpellCasting(Unit* target, uint32 spellId, uint8 effectMask)
{
    if (!encountertactics::InterruptWindowOpen(target)
        || ai::partycontrol::Pending(bot, bot, target, ai::partycontrol::StopsCast)) return false;
    if (!encountertactics::InterruptAllowed(target)) return false;
    if (!spellId || !target || !target->IsNonMeleeSpellCasted(false, false, true))
        return false;

    SpellEntry const *spellInfo = sServerFacade.LookupSpellInfo(spellId);
    if (!spellInfo)
        return false;

    for (uint8 i = EFFECT_INDEX_0; i <= EFFECT_INDEX_2; i++)
    {
        if (!(effectMask & (1 << i)))
            continue;

        // Only the effect that can stop this cast must land. Damage or other
        // secondary-effect immunity must not hide a usable interrupt/stun.
        bool const control = spellInfo->Effect[i] == SPELL_EFFECT_APPLY_AURA
            && (spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_STUN
                || spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_FEAR
                || spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_CONFUSE);
        bool const interrupt = spellInfo->Effect[i] == SPELL_EFFECT_INTERRUPT_CAST
            || (spellInfo->Effect[i] == SPELL_EFFECT_APPLY_AURA
                && (spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_SILENCE
                    || spellInfo->EffectApplyAuraName[i] == SPELL_AURA_MOD_PACIFY_SILENCE));
        if (!control && !(interrupt && target->IsInterruptible()))
            continue;

        if (!target->IsImmuneToSpell(spellInfo, false, (1 << SpellEffectIndex(i)), bot)
            && !target->IsImmuneToSpellEffect(spellInfo, SpellEffectIndex(i), false))
            return true;
    }

	return false;
}

// Dispel selection is random within a type: another removable debuff does not
// make a target carrying a backlash aura safe to cleanse.
static bool BotDispelBacklashAura(SpellEntry const* aura)
{
    if (!aura) return false;
    switch (aura->Id)
    {
        // All auras bound to spell_unstable_affliction, including NPC versions.
        case 30108: case 30404: case 30405:
        case 34438: case 34439: case 35183:
        // Huhuran's poison deals 3000 instead of 500 when dispelled early.
        case 26180:
            return true;
        default:
            return false;
    }
}

static uint32 BotDispelBacklashMask(Unit* target)
{
    uint32 mask = 0;
    if (target)
        for (auto const& pair : target->GetSpellAuraHolderMap())
        {
            SpellAuraHolder const* holder = pair.second;
            SpellEntry const* aura = holder->GetSpellProto();
            if (!holder->IsPositive() && BotDispelBacklashAura(aura))
                mask |= GetDispellMask(DispelType(aura->Dispel));
        }
    return mask;
}

static bool BotDispelBacklashRisk(Player* caster, Unit* target, SpellEntry const* spell)
{
    if (!caster || !target || !spell || !sServerFacade.IsFriendlyTo(caster, target))
        return false;
    uint32 dispelMask = 0;
    for (uint8 effect = 0; effect < MAX_EFFECT_INDEX; ++effect)
        if (spell->Effect[effect] == SPELL_EFFECT_DISPEL)
            dispelMask |= GetDispellMask(DispelType(spell->EffectMiscValue[effect]));
    return dispelMask && (dispelMask & BotDispelBacklashMask(target));
}

bool PlayerbotAI::HasAuraToDispel(Unit* target, uint32 dispelType)
{
    bool isFriend = sServerFacade.IsFriendlyTo(bot, target);
    if (!isFriend && targetpolicy::IgnoresDecur(PossibleAttackTargetsValue::IgnoreModeOf(target)))
        return false;
    if (isFriend && (BotDispelBacklashMask(target) & GetDispellMask(DispelType(dispelType))))
        return false;
    if (!dispelpolicy::AllowsMask(bot, target, GetDispellMask(DispelType(dispelType))))
        return false;
	for (uint32 type = SPELL_AURA_NONE; type < TOTAL_AURAS; ++type)
	{
		Unit::AuraList const& auras = target->GetAurasByType((AuraType)type);
		for (Unit::AuraList::const_iterator itr = auras.begin(); itr != auras.end(); ++itr)
		{
			const Aura* aura = *itr;
			const SpellEntry* entry = aura->GetSpellProto();
			uint32 spellId = entry->Id;

			// [2026-12-10 站长口径] "不驱散"统一走 `DispelPolicy.h` 热加载规则表：
			//   灼烧土地（30129）这类地面 DoT 是走出去而不是驱散；同类只加表行，不动代码。
            if ((isFriend && dispelpolicy::RepeatingSnare(target, entry)) || dispelpolicy::Ignored(entry, aura->GetCasterGuid()))
				continue;

			bool isPositiveSpell = IsPositiveSpell(spellId);
            bool isPositiveAuraEffect = IsPositiveAuraEffect(entry, aura->GetEffIndex());
			if ((isPositiveSpell || isPositiveAuraEffect) && isFriend)
				continue;

			if (!isPositiveSpell && !isFriend)
				continue;

			if (sPlayerbotAIConfig.dispelAuraDuration && aura->GetAuraDuration() && aura->GetAuraDuration() < (int32)sPlayerbotAIConfig.dispelAuraDuration)
			    return false;

			if (canDispel(entry, dispelType))
				return true;
		}
	}
	return false;
}

#ifndef WIN32
inline int strcmpi(const char* s1, const char* s2)
{
    for (; *s1 && *s2 && (toupper(*s1) == toupper(*s2)); ++s1, ++s2);
    return *s1 - *s2;
}
#endif

bool PlayerbotAI::canDispel(const SpellEntry* entry, uint32 dispelType)
{
    if (entry->Dispel != dispelType)
        return false;

    // [2026-12-10 站长口径] "不值得驱散"统一查 `DispelPolicy.h` 的热加载规则表
    //   （`ai_playerbot_boss_rule (dispel_ignore)`：法术 id / 来源 entry / 法术名三条件任一命中即跳过）。
    return !dispelpolicy::Ignored(entry, ObjectGuid());
}

bool PlayerbotAI::IsHealSpell(const SpellEntry* spell)
{
    if (!spell)
        return false;

    // Holy Light/Flash of Light（圣骑士这两个技能在 TBC 的效果类型不是统一的 HEAL，靠图标兜底）
    if (spell->SpellFamilyName == SPELLFAMILY_PALADIN)
    {
        if (spell->SpellIconID == 70 ||
            spell->SpellIconID == 242)
            return true;
    }

    for (uint8 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        switch (spell->Effect[i])
        {
            case SPELL_EFFECT_HEAL:
            case SPELL_EFFECT_HEAL_MAX_HEALTH:
            // [precast 2026-10-19 站长口径] "预读打断应该对所有治疗技能都起效"：
            //   机械治疗 / 百分比治疗此前漏判（TBC 枚举里没有 RAID 区域光环，团队治疗走 PARTY/FRIEND）
            case SPELL_EFFECT_HEAL_MECHANICAL:
            case SPELL_EFFECT_HEAL_PCT:
                return true;
            case SPELL_EFFECT_APPLY_AURA:
            case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
            case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
            case SPELL_EFFECT_APPLY_AREA_AURA_PET:
            {
                switch (spell->EffectApplyAuraName[i])
                {
                    case SPELL_AURA_PERIODIC_HEAL:
                        return true;
                }
                break;
            }
        }
    }
    return false;
}

bool PlayerbotAI::IsMiningNode(const GameObject* go)
{
    if (go)
    {
        const GameObjectInfo* goInfo = go->GetGOInfo();
        if (goInfo)
        {
            const LockEntry* lockInfo = sLockStore.LookupEntry(goInfo->GetLockId());
            if (lockInfo)
            {
                for (int i = 0; i < 8; ++i)
                {
                    if (lockInfo->Type[i] == LOCK_KEY_SKILL)
                    {
                        const uint32 skillId = SkillByLockType(LockType(lockInfo->Index[i]));
                        if (skillId == SKILL_MINING)
                        {
                            return true;
                        }
                    }
                }
            }
        }
    }

    return false;
}

bool PlayerbotAI::IsHerb(const GameObject* go)
{
    if (go)
    {
        const GameObjectInfo* goInfo = go->GetGOInfo();
        if (goInfo)
        {
            const LockEntry* lockInfo = sLockStore.LookupEntry(goInfo->GetLockId());
            if (lockInfo)
            {
                for (int i = 0; i < 8; ++i)
                {
                    if (lockInfo->Type[i] == LOCK_KEY_SKILL)
                    {
                        const uint32 skillId = SkillByLockType(LockType(lockInfo->Index[i]));
                        if (skillId == SKILL_HERBALISM)
                        {
                            return true;
                        }
                    }
                }
            }
        }
    }

    return false;
}

bool PlayerbotAI::HasSpellItems(uint32 spellId, const Item* castItem) const
{
    const SpellEntry* spellEntry = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
    if (spellEntry)
    {
        if (HasCheat(BotCheatMask::item))
        {
            return true;
        }
        else
        {
            if (!bot->CanNoReagentCast(spellEntry))
            {
                for (uint32 i = 0; i < MAX_SPELL_REAGENTS; ++i)
                {
                    if (spellEntry->Reagent[i] <= 0)
                    {
                        continue;
                    }

                    uint32 itemid = spellEntry->Reagent[i];
                    uint32 itemcount = spellEntry->ReagentCount[i];

                    // if CastItem is also spell reagent
                    if (castItem && castItem->GetEntry() == itemid)
                    {
                        const ItemPrototype* proto = castItem->GetProto();
                        if (!proto)
                        {
                            return false;
                        }

                        for (uint8 s = 0; s < MAX_ITEM_PROTO_SPELLS; ++s)
                        {
                            // CastItem will be used up and does not count as reagent
                            int32 charges = castItem->GetSpellCharges(s);
                            if (proto->Spells[s].SpellCharges < 0 && abs(charges) < 2)
                            {
                                ++itemcount;
                                break;
                            }
                        }
                    }

                    if (!bot->HasItemCount(itemid, itemcount))
                    {
                        return false;
                    }
                }
            }

            // check totem-item requirements (items presence in inventory)
            uint32 totems = MAX_SPELL_TOTEMS;
            for (auto i : spellEntry->Totem)
            {
                if (i != 0)
                {
                    if (bot->HasItemCount(i, 1))
                    {
                        totems -= 1;
                    }
                }
                else
                {
                    totems -= 1;
                }
            }

            if (totems != 0)
            {
                return false;
            }
        }
    }

    return false;
}

void PlayerbotAI::DurabilityLoss(Item* item, double percent)
{
    if (item)
    {
        const uint32 pCurrDurability = item->GetUInt32Value(ITEM_FIELD_DURABILITY);
        const uint32 pMaxDurability = item->GetUInt32Value(ITEM_FIELD_MAXDURABILITY);
        if (pMaxDurability)
        {
            if (!HasCheat(BotCheatMask::repair))
            {
                // Break item
                uint32 pDurabilityLoss = std::max(uint32(pMaxDurability * percent), 1U);
                bot->DurabilityPointsLoss(item, pDurabilityLoss);
            }
            else if (pCurrDurability < pMaxDurability)
            {
                // Repair if broken
#ifdef MANGOSBOT_ZERO
                bot->DurabilityRepair(item->GetPos(), false, 0.0f);
#else
                bot->DurabilityRepair(item->GetPos(), false, 0.0f, false);
#endif
            }
        }
    }
}

bool IsAlliance(uint8 race)
{
    return race == RACE_HUMAN || race == RACE_DWARF || race == RACE_NIGHTELF ||
#ifndef MANGOSBOT_ZERO
           race == RACE_DRAENEI ||
#endif
           race == RACE_GNOME;
}

uint32 PlayerbotAI::GetFixedBotNumber(BotTypeNumber typeNumber, uint32 maxNum, float cyclePerMin, bool ignoreGuid)
{
    uint8 seedNumber = uint8(typeNumber);
    std::mt19937 rng(seedNumber);
    uint32 randseed = rng();                                       //Seed random number
    uint32 randnum = randseed;                                     //Semi-random.
    
    if (!ignoreGuid)
        randnum += bot->GetGUIDLow();                              //but fixed number for each bot.

    if (cyclePerMin > 0)
    {
        uint32 cycle = floor(WorldTimer::getMSTime() / (1000));    //Semi-random number adds 1 each second.
        cycle = cycle * cyclePerMin / 60;                          //Cycles cyclePerMin per minute.
        randnum += cycle;                                          //Make the random number cylce.
    }
    randnum = (randnum % (maxNum+1));                              //Loops the randomnumber at maxNum. Bassically removes all the numbers above 99.
    return randnum;                                                //Now we have a number unique for each bot between 0 and maxNum that increases by cyclePerMin.
}

GrouperType PlayerbotAI::GetGrouperType()
{
    // Permanent public bots wait for players; autonomous parties would occupy
    // the fixed recruitment pool. Explicit simulation reservations still work.
    if (!IsRealPlayer() && sPlayerbotAIConfig.IsInRandomAccountList(accountId)
        && sRandomPlayerbotMgr.GetValue(bot, "always") == uint32(BotAlwaysOnline::ACTIVE)
        && !simscenario::IsBotReserved(bot->GetGUIDLow()))
        return GrouperType::SOLO;

    AiObjectContext* context = GetAiObjectContext();
    int32 grouperOverride = AI_VALUE2(int32, "manual saved int", "grouper override");

    if (grouperOverride >= 0)
        return GrouperType(grouperOverride);

    uint32 maxGroupType = sPlayerbotAIConfig.randomBotRaidNearby ? 100 : 95;
    uint32 grouperNumber = GetFixedBotNumber(BotTypeNumber::GROUPER_TYPE_NUMBER, maxGroupType, 0);

    //20% solo
    //50% member
    //20% leader
    //10% raider

    if (grouperNumber < 20 && !HasRealPlayerMaster())
        return GrouperType::SOLO;
    if (grouperNumber < 75)
        return GrouperType::MEMBER;
    if (grouperNumber < 80 || bot->GetLevel() < 3)
        return GrouperType::LEADER_2;
    if (grouperNumber < 85 || bot->GetLevel() < 5)
        return GrouperType::LEADER_3;
    if (grouperNumber < 90 || bot->GetLevel() < 7)
        return GrouperType::LEADER_4;
    if (grouperNumber <= 95 || bot->GetLevel() < 9)
        return GrouperType::LEADER_5;
#ifdef MANGOSBOT_ZERO
    if (grouperNumber <= 97)
        return GrouperType::RAIDER_20;
#else
    if (grouperNumber <= 97)
        return GrouperType::RAIDER_10;
#endif
   return GrouperType::RAIDER_MAX;
}

GuilderType PlayerbotAI::GetGuilderType()
{
    AiObjectContext* context = GetAiObjectContext();
    int32 guilderOverride = AI_VALUE2(int32, "manual saved int", "guilder override");

    if (guilderOverride >= 0)
        return GuilderType(guilderOverride);

    uint32 grouperNumber = GetFixedBotNumber(BotTypeNumber::GUILDER_TYPE_NUMBER, 100, 0);

    if (grouperNumber < 20 && !HasRealPlayerMaster())
        return GuilderType::SOLO;
    if (grouperNumber < 30)
        return GuilderType::TINY;
    if (grouperNumber < 40)
        return GuilderType::SMALL;
    if (grouperNumber < 60)
        return GuilderType::MEDIUM;
    if (grouperNumber < 80)
        return GuilderType::LARGE;

    return GuilderType::MASSIVE;
}

uint32 PlayerbotAI::GetMaxPreferedGuildSize()
{
    uint32 maxSize = (uint8)GetGuilderType();

    if (!bot->GetGuildId()) return maxSize;

    Guild* guild =sGuildMgr.GetGuildById(bot->GetGuildId());

    uint32 maxRank = guild->GetRanksSize();

    MemberSlot* botMember = guild->GetMemberSlot(bot->GetObjectGuid());

    if (!botMember->RankId) return maxSize;

    uint32 memberMod = (botMember->RankId * 20) / maxRank;

    return (maxSize * (100 - memberMod)) / 100;
}

bool PlayerbotAI::HasPlayerNearby(WorldPosition pos, float range)
{
    if (!range)
        range = pos.getVisibilityDistance();

    float sqRange = range * range;
    bool nearPlayer = false;
    for (auto& i : sRandomPlayerbotMgr.GetPlayers())
    {
        Player* player = i.second;
        if (!player->IsGameMaster() || player->isGMVisible())
        {
            if (player->GetMapId() != bot->GetMapId())
                continue;

            if (pos.sqDistance(WorldPosition(player)) < sqRange)
                nearPlayer = true;

            // if player is far check farsight/cinematic camera
            Camera& viewPoint = player->GetCamera();
            WorldObject* viewObj = viewPoint.GetBody();
            if (viewObj && viewObj != player)
            {
                if (pos.sqDistance(WorldPosition(viewObj)) < sqRange)
                    nearPlayer = true;
            }
        }
    }

    return nearPlayer;
}

bool PlayerbotAI::HasPlayerNearby(float range)
{
    return HasPlayerNearby(bot, range);
}

bool PlayerbotAI::HasManyPlayersNearby(uint32 trigerrValue, float range)
{
    float sqRange = range * range;
    uint32 found = 0;

    for (auto& i : sRandomPlayerbotMgr.GetPlayers())
    {
        Player* player = i.second;
        if ((!player->IsGameMaster() || player->isGMVisible()) && sServerFacade.GetDistance2d(player, bot) < sqRange)
        {
            found++;

            if (found >= trigerrValue)
                return true;
        }
    }
    return false;
}

bool PlayerbotAI::ChannelHasRealPlayer(std::string channelName)
{
    if (ChannelMgr* cMgr = channelMgr(bot->GetTeam()))
    {

        if (Channel* chn = cMgr->GetChannel(channelName, bot))
        {
            ChannelAcces* chna = reinterpret_cast<ChannelAcces*>(chn);

            for (auto& player : sRandomPlayerbotMgr.GetPlayers())
                if (chna->IsOn(player.second->GetObjectGuid()))
                    return true;
        }
    }

    return false;
}

/*
enum ActivityType
{
    GRIND_ACTIVITY = 1,
    RPG_ACTIVITY = 2,
    TRAVEL_ACTIVITY = 3,
    OUT_OF_PARTY_ACTIVITY = 4,
    PACKET_ACTIVITY = 5,
    DETAILED_MOVE_ACTIVITY = 6,
    PARTY_ACTIVITY = 7
    ALL_ACTIVITY = 8
};

   General function to check if a bot is allowed to be active or not.
   This function should be checked first before doing heavy-workload.


*/

ActivePiorityType PlayerbotAI::GetPriorityType()
{
    //First priority - priorities disabled or has player master. Always active.
    if (sPlayerbotAIConfig.disableActivityPriorities || HasRealPlayerMaster())
        return ActivePiorityType::HAS_REAL_PLAYER_MASTER;

    //Self bot in a group with a bot master.
    if (IsRealPlayer())
        return ActivePiorityType::IS_REAL_PLAYER;

    Group* group = bot->GetGroup();
    if (group)
    {
        for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->getSource();

            if (!member || !member->IsInWorld())
                continue;

            if (member == bot)
                continue;

            if (!member->GetPlayerbotAI() || (member->GetPlayerbotAI() && member->GetPlayerbotAI()->HasRealPlayerMaster()))
                return ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER;
        }
    }

    if (bot->IsBeingTeleported()) //We might end up in a bg so stay active.
        return ActivePiorityType::IN_BATTLEGROUND;

    if (WorldPosition(bot).isBg())
        return ActivePiorityType::IN_BATTLEGROUND;

    AiObjectContext* context = GetAiObjectContext();

#ifdef GenerateBotTests
    if (AI_VALUE2(bool, "manual bool", "is running test"))
        return ActivePiorityType::IS_RUNNING_TEST;
#endif

    if (!WorldPosition(bot).isOverworld())
    {
        if (!sPlayerbotAIConfig.enableMinimalMove)
            return ActivePiorityType::IN_INSTANCE;
        else
        {
            LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
            if (lastMove.lastPath.empty())
                return ActivePiorityType::IN_INSTANCE;
        }
    }

    if (HasPlayerNearby())
        return ActivePiorityType::VISIBLE_FOR_PLAYER;

    if (sPlayerbotAIConfig.guildOrderAlwaysActive && bot->IsInWorld() && bot->GetGuildId())
    {
        AiObjectContext* context = GetAiObjectContext();
        GuildOrder guildOrder = AI_VALUE(GuildOrder, "guild order");
        if (guildOrder.IsValid())
            return ActivePiorityType::IS_ALWAYS_ACTIVE;
    }

    if (sServerFacade.IsInCombat(bot))
        return ActivePiorityType::IN_COMBAT;

    if (HasPlayerNearby(WorldPosition(bot).getVisibilityDistance() + sPlayerbotAIConfig.reactDistance))
        return ActivePiorityType::NEARBY_PLAYER;

    if (sPlayerbotAIConfig.IsFreeAltBot(bot) || HasStrategy("travel once", BotState::BOT_STATE_NON_COMBAT))
        return ActivePiorityType::IS_ALWAYS_ACTIVE;

    if (bot->InBattleGroundQueue())
        return ActivePiorityType::IN_BG_QUEUE;

    bool isLFG = false;
#ifdef MANGOSBOT_TWO
    /*if (group)
    {
    if (sLFGMgr.GetQueueInfo(group->GetObjectGuid()))
    {
    isLFG = true;
    }
    }
    if (sLFGMgr.GetQueueInfo(bot->GetObjectGuid()))
    {
    isLFG = true;
    }*/
#endif

    if (isLFG)
        return ActivePiorityType::IN_LFG;

    if (sPlayerbotAIConfig.enableMinimalMove)
    {
        AiObjectContext* context = GetAiObjectContext();
        LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");
        if (lastMove.lastPath.empty() && !urand(0, 5))
            return ActivePiorityType::NO_PATH;
    }

    //If has real players - slow down continents without player
    //This means we first disable bots in a different continent/area.
    if (sRandomPlayerbotMgr.GetPlayers().empty())
        return ActivePiorityType::IN_EMPTY_SERVER;

    // friends always active
    for (auto& i : sRandomPlayerbotMgr.GetPlayers())
    {
        Player* player = i.second;
        if (!player || !player->IsInWorld())
            continue;

        if (player->GetSocial()->HasFriend(bot->GetObjectGuid()))
            return ActivePiorityType::PLAYER_FRIEND;
    }

    // real guild always active if member+
    if (IsInRealGuild())
        return ActivePiorityType::PLAYER_GUILD;

    if (bot->IsBeingTeleported() || !bot->IsInWorld() || !bot->GetMap()->HasRealPlayers())
        return ActivePiorityType::IN_INACTIVE_MAP;

    if (!bot->GetMap()->HasActiveZone(bot->GetZoneId()))
        return ActivePiorityType::IN_ACTIVE_MAP;

    return ActivePiorityType::IN_ACTIVE_AREA;
}

//Returns the lower and upper bracket for bots to be active.
//Ie. 10,20 means all bots in this bracket will be inactive below 10% activityMod, all bots in this bracket will be active above 20% activityMod and scale between those values.
std::pair<uint32, uint32> PlayerbotAI::GetPriorityBracket(ActivePiorityType type)
{
    switch (type)
    {
    case ActivePiorityType::HAS_REAL_PLAYER_MASTER:
    case ActivePiorityType::IS_REAL_PLAYER:
    case ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER:
    case ActivePiorityType::VISIBLE_FOR_PLAYER:
    case ActivePiorityType::IN_BATTLEGROUND:
    case ActivePiorityType::IS_RUNNING_TEST:
        return { 0,0 };
    case ActivePiorityType::IN_INSTANCE:
        return { 0,5 };
    case ActivePiorityType::IS_ALWAYS_ACTIVE:
        return { 0,0 };
    case ActivePiorityType::IN_COMBAT:
    {
        if (sPlayerbotAIConfig.limitCombatActivity)
            return { 99,100 };

        return { 0,10 };
    }
    case ActivePiorityType::IN_BG_QUEUE:
        return { 0,20 };
    case ActivePiorityType::IN_LFG:
        return { 0,30 };
    case ActivePiorityType::NEARBY_PLAYER:
        return { 0,40 };
    case ActivePiorityType::PLAYER_FRIEND:
    case ActivePiorityType::PLAYER_GUILD:
        return { 0,50 };
    case ActivePiorityType::NO_PATH:
        return { 50, 99};
    case ActivePiorityType::IN_ACTIVE_AREA:
    case ActivePiorityType::IN_EMPTY_SERVER:
        return { 50,100 }; //Note lower 100 means multiply by activity percentage.
    case ActivePiorityType::IN_ACTIVE_MAP:
        return { 70,100 };
    case ActivePiorityType::IN_INACTIVE_MAP:
        return { 80,100 };
    default :
        return { 90, 100 };
    }

    return { 90, 100 };
}

bool PlayerbotAI::AllowActive(ActivityType activityType)
{
    ActivePiorityType type = GetPriorityType();

    if (activityType == DETAILED_MOVE_ACTIVITY)
    {
        switch (type)
        {
        case ActivePiorityType::HAS_REAL_PLAYER_MASTER:
        case ActivePiorityType::IS_REAL_PLAYER:
        case ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER:
        case ActivePiorityType::IN_INSTANCE:
        case ActivePiorityType::VISIBLE_FOR_PLAYER:
        case ActivePiorityType::IN_COMBAT:
        case ActivePiorityType::NEARBY_PLAYER:
        case ActivePiorityType::IS_RUNNING_TEST:
            return true;
            break;
        case ActivePiorityType::IS_ALWAYS_ACTIVE:
        case ActivePiorityType::IN_BG_QUEUE:
        case ActivePiorityType::IN_LFG:
        case ActivePiorityType::PLAYER_FRIEND:
        case ActivePiorityType::PLAYER_GUILD:
        case ActivePiorityType::NO_PATH:
        case ActivePiorityType::IN_ACTIVE_AREA:
        case ActivePiorityType::IN_EMPTY_SERVER:
        case ActivePiorityType::IN_ACTIVE_MAP:
        case ActivePiorityType::IN_INACTIVE_MAP:
        default:
            break;
        }
    }
    else if (activityType == REACT_ACTIVITY)
    {
        switch (type)
        {
        case ActivePiorityType::HAS_REAL_PLAYER_MASTER:
        case ActivePiorityType::IS_REAL_PLAYER:
        case ActivePiorityType::IN_GROUP_WITH_REAL_PLAYER:
        case ActivePiorityType::IN_INSTANCE:
        case ActivePiorityType::IS_ALWAYS_ACTIVE:
        case ActivePiorityType::IS_RUNNING_TEST:
            return true;
        case ActivePiorityType::VISIBLE_FOR_PLAYER:
            if (sPlayerbotAIConfig.forceActiveWhenNearPlayer)
                return true;
            break;
        case ActivePiorityType::IN_COMBAT:
        case ActivePiorityType::NEARBY_PLAYER:
        case ActivePiorityType::IN_BG_QUEUE:
        case ActivePiorityType::IN_LFG:
        case ActivePiorityType::PLAYER_FRIEND:
        case ActivePiorityType::PLAYER_GUILD:
        case ActivePiorityType::NO_PATH:
        case ActivePiorityType::IN_ACTIVE_AREA:
        case ActivePiorityType::IN_EMPTY_SERVER:
        case ActivePiorityType::IN_ACTIVE_MAP:
        case ActivePiorityType::IN_INACTIVE_MAP:
        default:
            break;
        }
    }

    std::pair<uint8, uint8> priorityBracket = GetPriorityBracket(type);

    float activityPercentage = sRandomPlayerbotMgr.getActivityPercentage(); //Activity between 0 and 100.

    if (!priorityBracket.second) //No scaling
        return true;

    if (priorityBracket.first >= activityPercentage)
        return false;
    if (priorityBracket.second <= activityPercentage && priorityBracket.second < 100)
        return true;

    float activePerc = (activityPercentage - priorityBracket.first) / (priorityBracket.second - priorityBracket.first);

    activePerc *= (priorityBracket.second == 100) ? sPlayerbotAIConfig.botActiveAlone : 100;

    uint32 ActivityNumber = GetFixedBotNumber(BotTypeNumber::ACTIVITY_TYPE_NUMBER, 100, activePerc * 0.01f); //The last number if the amount it cycles per min. Currently set to 1% of the active bots.

    return ActivityNumber <= (activePerc);           //The given percentage of bots should be active and rotate 1% of those active bots each minute.
}

bool PlayerbotAI::AllowActivity(ActivityType activityType, bool checkNow)
{
    if (!allowActiveCheckTimer[activityType])
        allowActiveCheckTimer[activityType] = time(NULL);

    if (!checkNow && time(NULL) < (allowActiveCheckTimer[activityType] + 5))
        return allowActive[activityType];

    bool allowed = AllowActive(activityType);
    allowActive[activityType] = allowed;
    allowActiveCheckTimer[activityType] = time(NULL);
    return allowed;
}

void PlayerbotAI::SetScenarioPreparationHold(bool hold)
{
    scenarioPreparationUntil = hold && sPlayerbotAIConfig.simMode ? time(nullptr) + 15 * MINUTE : 0;
    if (scenarioPreparationUntil)
        StopMoving();
    else
        ResetAIInternalUpdateDelay();
}

bool PlayerbotAI::HasCheat(BotCheatMask mask) const
{
    // Item conveniences are permanent for every bot, independent of configuration
    // and runtime cheat commands. Other resource/tempo cheats remain opt-in.
    if (((uint32)mask & (uint32)BotCheatMask::item) != 0)
        return true;

    if (((uint32)mask & (uint32)cheatMask) != 0)
        return true;

    if (sRandomPlayerbotMgr.IsRandomBot(bot))
    {
        if (((uint32)mask & sPlayerbotAIConfig.rndBotCheatMask) != 0)
            return true;
    }
    else
    {
        if (((uint32)mask & sPlayerbotAIConfig.botCheatMask) != 0)
            return true;
    }

    return false;
}

bool PlayerbotAI::IsOpposing(Player* player)
{
    return IsOpposing(player->getRace(), bot->getRace());
}

bool PlayerbotAI::IsOpposing(uint8 race1, uint8 race2)
{
    return (IsAlliance(race1) && !IsAlliance(race2)) || (!IsAlliance(race1) && IsAlliance(race2));
}

void PlayerbotAI::RemoveShapeshift()
{
    if (!bot->HasCharm())
    {
        RemoveAura("bear form");
        RemoveAura("dire bear form");
        RemoveAura("moonkin form");
        RemoveAura("travel form");
        RemoveAura("cat form");
        RemoveAura("flight form");
        RemoveAura("swift flight form");
        RemoveAura("aquatic form");
        RemoveAura("ghost wolf");
        RemoveAura("tree of life");
    }

}

uint32 PlayerbotAI::GetEquipGearScore(Player* player, bool withBags, bool withBank)
{
    std::vector<uint32> gearScore(EQUIPMENT_SLOT_END);
    uint32 twoHandScore = 0;

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            _fillGearScoreData(player, item, &gearScore, twoHandScore);
    }

    if (withBags)
    {
        // check inventory
        for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore);
        }

        // check bags
        for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        {
            if (Bag* pBag = (Bag*)player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* item2 = pBag->GetItemByPos(j))
                        _fillGearScoreData(player, item2, &gearScore, twoHandScore);
                }
            }
        }
    }

    if (withBank)
    {
        for (uint8 i = BANK_SLOT_ITEM_START; i < BANK_SLOT_ITEM_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
                _fillGearScoreData(player, item, &gearScore, twoHandScore);
        }

        for (uint8 i = BANK_SLOT_BAG_START; i < BANK_SLOT_BAG_END; ++i)
        {
            if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                if (item->IsBag())
                {
                    Bag* bag = (Bag*)item;
                    for (uint8 j = 0; j < bag->GetBagSize(); ++j)
                    {
                        if (Item* item2 = bag->GetItemByPos(j))
                            _fillGearScoreData(player, item2, &gearScore, twoHandScore);
                    }
                }
            }
        }
    }

    uint8 count = EQUIPMENT_SLOT_END - 2;   // ignore body and tabard slots
    uint32 sum = 0;

    // check if 2h hand is higher level than main hand + off hand
    if (gearScore[EQUIPMENT_SLOT_MAINHAND] + gearScore[EQUIPMENT_SLOT_OFFHAND] < twoHandScore * 2)
    {
        gearScore[EQUIPMENT_SLOT_OFFHAND] = 0;  // off hand is ignored in calculations if 2h weapon has higher score
        --count;
        gearScore[EQUIPMENT_SLOT_MAINHAND] = twoHandScore;
    }

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
       sum += gearScore[i];
    }

    if (count)
    {
        uint32 res = uint32(sum / count);
        return res;
    }
    else
        return 0;
}

uint32 PlayerbotAI::GetGearScoreLite(Player* player)
{
    if (!player) return 0;
    double total = 0.0;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot <= EQUIPMENT_SLOT_RANGED; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY) continue;
        Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item) continue;
        unsigned gems = 0;
        for (unsigned i = 0; i < 4; ++i)
            if (item->GetEnchantmentId(EnchantmentSlot(SOCK_ENCHANTMENT_SLOT + i))) ++gems;
        ItemPrototype const* proto = item->GetProto();
        uint32 const score = playerbot::gearscore::ItemScore(proto->ItemLevel, proto->Quality,
            proto->InventoryType, item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT) != 0, gems);
        total += playerbot::gearscore::EquippedContribution(score, player->getClass(), slot);
    }
    return uint32(std::floor(total));
}

uint32 PlayerbotAI::GetEquippedAverageItemLevel(Player* player)
{
    if (!player) return 0;
    uint32 sum = 0, count = 0;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot <= EQUIPMENT_SLOT_RANGED; ++slot)
    {
        if (slot == EQUIPMENT_SLOT_BODY) continue;
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
        { sum += item->GetProto()->ItemLevel; ++count; }
    }
    return count ? sum / count : 0;
}

uint32 PlayerbotAI::GetEquipStatsValue(Player* player)
{
    uint32 statsValue = 0;
    uint32 specId = sRandomItemMgr.GetPlayerSpecId(player);

    for (uint8 i = EQUIPMENT_SLOT_START; i < EQUIPMENT_SLOT_END; ++i)
    {
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            statsValue += sRandomItemMgr.GetStatWeight(item->GetProto()->ItemId, specId);
    }

    return statsValue;
}

void PlayerbotAI::_fillGearScoreData(Player *player, Item* item, std::vector<uint32>* gearScore, uint32& twoHandScore)
{
    if (!item)
        return;

    if (player->CanUseItem(item->GetProto()) != EQUIP_ERR_OK)
        return;

    uint8 type   = item->GetProto()->InventoryType;
    uint32 level = item->GetProto()->ItemLevel;

    switch (type)
    {
        case INVTYPE_2HWEAPON:
            twoHandScore = std::max(twoHandScore, level);
            break;
        case INVTYPE_WEAPON:
        case INVTYPE_WEAPONMAINHAND:
            (*gearScore)[SLOT_MAIN_HAND] = std::max((*gearScore)[SLOT_MAIN_HAND], level);
            break;
        case INVTYPE_SHIELD:
        case INVTYPE_WEAPONOFFHAND:
        case INVTYPE_HOLDABLE:
            (*gearScore)[EQUIPMENT_SLOT_OFFHAND] = std::max((*gearScore)[EQUIPMENT_SLOT_OFFHAND], level);
            break;
        case INVTYPE_THROWN:
        case INVTYPE_RANGEDRIGHT:
        case INVTYPE_RANGED:
        case INVTYPE_QUIVER:
        case INVTYPE_RELIC:
            (*gearScore)[EQUIPMENT_SLOT_RANGED] = std::max((*gearScore)[EQUIPMENT_SLOT_RANGED], level);
            break;
        case INVTYPE_HEAD:
            (*gearScore)[EQUIPMENT_SLOT_HEAD] = std::max((*gearScore)[EQUIPMENT_SLOT_HEAD], level);
            break;
        case INVTYPE_NECK:
            (*gearScore)[EQUIPMENT_SLOT_NECK] = std::max((*gearScore)[EQUIPMENT_SLOT_NECK], level);
            break;
        case INVTYPE_SHOULDERS:
            (*gearScore)[EQUIPMENT_SLOT_SHOULDERS] = std::max((*gearScore)[EQUIPMENT_SLOT_SHOULDERS], level);
            break;
        case INVTYPE_BODY:
            (*gearScore)[EQUIPMENT_SLOT_BODY] = std::max((*gearScore)[EQUIPMENT_SLOT_BODY], level);
            break;
        case INVTYPE_CHEST:
        case INVTYPE_ROBE:
            (*gearScore)[EQUIPMENT_SLOT_CHEST] = std::max((*gearScore)[EQUIPMENT_SLOT_CHEST], level);
            break;
        case INVTYPE_WAIST:
            (*gearScore)[EQUIPMENT_SLOT_WAIST] = std::max((*gearScore)[EQUIPMENT_SLOT_WAIST], level);
            break;
        case INVTYPE_LEGS:
            (*gearScore)[EQUIPMENT_SLOT_LEGS] = std::max((*gearScore)[EQUIPMENT_SLOT_LEGS], level);
            break;
        case INVTYPE_FEET:
            (*gearScore)[EQUIPMENT_SLOT_FEET] = std::max((*gearScore)[EQUIPMENT_SLOT_FEET], level);
            break;
        case INVTYPE_WRISTS:
            (*gearScore)[EQUIPMENT_SLOT_WRISTS] = std::max((*gearScore)[EQUIPMENT_SLOT_WRISTS], level);
            break;
        case INVTYPE_HANDS:
            (*gearScore)[EQUIPMENT_SLOT_HANDS] = std::max((*gearScore)[EQUIPMENT_SLOT_HANDS], level);
            break;
        // equipped gear score check uses both rings and trinkets for calculation, assume that for bags/banks it is the same
        // with keeping second highest score at second slot
        case INVTYPE_FINGER:
        {
            if ((*gearScore)[EQUIPMENT_SLOT_FINGER1] < level)
            {
                (*gearScore)[EQUIPMENT_SLOT_FINGER2] = (*gearScore)[EQUIPMENT_SLOT_FINGER1];
                (*gearScore)[EQUIPMENT_SLOT_FINGER1] = level;
            }
            else if ((*gearScore)[EQUIPMENT_SLOT_FINGER2] < level)
                (*gearScore)[EQUIPMENT_SLOT_FINGER2] = level;
            break;
        }
        case INVTYPE_TRINKET:
        {
            if ((*gearScore)[EQUIPMENT_SLOT_TRINKET1] < level)
            {
                (*gearScore)[EQUIPMENT_SLOT_TRINKET2] = (*gearScore)[EQUIPMENT_SLOT_TRINKET1];
                (*gearScore)[EQUIPMENT_SLOT_TRINKET1] = level;
            }
            else if ((*gearScore)[EQUIPMENT_SLOT_TRINKET2] < level)
                (*gearScore)[EQUIPMENT_SLOT_TRINKET2] = level;
            break;
        }
        case INVTYPE_CLOAK:
            (*gearScore)[EQUIPMENT_SLOT_BACK] = std::max((*gearScore)[EQUIPMENT_SLOT_BACK], level);
            break;
        default:
            break;
    }
}

std::string PlayerbotAI::BotStateToString(BotState state)
{
    switch (state)
    {
        case BotState::BOT_STATE_COMBAT: return "Combat";
        case BotState::BOT_STATE_NON_COMBAT: return "Non Combat";
        case BotState::BOT_STATE_DEAD: return "Dead";
        case BotState::BOT_STATE_REACTION: return "Reaction";
        default: return "";
    }
}

Unit* PlayerbotAI::GetFollowTarget()
{
    GuidPosition summonTarget = aiObjectContext->GetValue<GuidPosition>("summon follow target")->Get();
    if (summonTarget.IsPlayer() && summonTarget != bot->GetObjectGuid())
        return summonTarget.GetPlayer();
    GuidPosition manualTarget = aiObjectContext->GetValue<GuidPosition>("manual follow target")->Get();
    if (Group* group = bot->GetGroup())
    {
        if (manualTarget)
        {
            if (manualTarget.IsPlayer() && manualTarget != bot->GetObjectGuid() && group->IsMember(manualTarget))
                return manualTarget.GetPlayer(); // Keep the GUID while offline or on another map.

            aiObjectContext->GetValue<GuidPosition>("manual follow target")->Set(GuidPosition());
        }

        ObjectGuid leader = group->GetLeaderGuid();
        return leader != bot->GetObjectGuid() ? sObjectAccessor.FindPlayer(leader) : nullptr;
    }

    // Manual group overrides expire on leaving the group.
    if (manualTarget)
        aiObjectContext->GetValue<GuidPosition>("manual follow target")->Set(GuidPosition());

    Formation* formation = aiObjectContext->GetValue<Formation*>("formation")->Get();
    if (formation && !formation->GetTargetName().empty())
        return GetUnit(aiObjectContext->GetValue<ObjectGuid>(formation->GetTargetName())->Get());

    return GetUnit(aiObjectContext->GetValue<ObjectGuid>("master target")->Get());
}

std::string PlayerbotAI::GetDefaultMovementStrategy()
{
    if (Group* group = bot->GetGroup())
        return group->GetLeaderGuid() != bot->GetObjectGuid() ? "follow" : "wander";

    // Player master -> follow
    if (HasActivePlayerMaster())
        return "follow";

    // Bot/no master -> wander
    return "wander";
}

void PlayerbotAI::EnsureDefaultMovementStrategy(Player* requester)
{
    std::string movement = GetDefaultMovementStrategy();

    for (BotState state : { BotState::BOT_STATE_REACTION, BotState::BOT_STATE_NON_COMBAT })
    {
        if (HasStrategy("stay", state))
            ChangeStrategy("-stay", state);

        if (!HasStrategy(movement, state))
            ChangeStrategy("+" + movement, state);
    }

    if (requester)
    {
        TellPlayerNoFacing(
            requester,
            BOT_TEXT("Welcome back!"),
            PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL,
            false
        );
    }
}

std::string PlayerbotAI::HandleRemoteCommand(std::string command)
{
    if (command == "state")
    {
        switch (currentState)
        {
        case BotState::BOT_STATE_COMBAT:
            return "combat";
        case BotState::BOT_STATE_DEAD:
            return "dead";
        case BotState::BOT_STATE_NON_COMBAT:
            return "non-combat";
        default:
            return "unknown";
        }
    }
    else if (command == "position")
    {
        std::ostringstream out; out << bot->GetPositionX() << " " << bot->GetPositionY() << " " << bot->GetPositionZ() << " " << bot->GetMapId() << " " << bot->GetOrientation();
        uint32 area = sServerFacade.GetAreaId(bot);
        if (const AreaTableEntry* areaEntry = GetAreaEntryByAreaID(area))
        {
            if (AreaTableEntry const* zoneEntry = areaEntry->zone ? GetAreaEntryByAreaID(areaEntry->zone) : areaEntry)
                out << " |" << zoneEntry->area_name[0] << "|";
        }
        return out.str();
    }
    else if (command == "tpos")
    {
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        Unit* target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (!target) {
            return "";
        }

        std::ostringstream out; out << target->GetPositionX() << " " << target->GetPositionY() << " " << target->GetPositionZ() << " " << target->GetMapId() << " " << target->GetOrientation();
        return out.str();
    }
    else if (command == "target")
    {
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        Unit* target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (!target) {
            return "";
        }

        return target->GetName();
    }
    else if (command == "hp")
    {
        int pct = (int)((static_cast<float> (bot->GetHealth()) / bot->GetMaxHealth()) * 100);
        std::ostringstream out; out << pct << "%";

        PlayerbotAI* ai = bot->GetPlayerbotAI();
        Unit* target = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (!target) {
            return out.str();
        }

        pct = (int)((static_cast<float> (target->GetHealth()) / target->GetMaxHealth()) * 100);
        out << " / " << pct << "%";
        return out.str();
    }
    else if (command == "combat")
    {
        std::ostringstream out;

        bool unitFlagInCombat = bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IN_COMBAT);
        out << "UNIT_FLAG_IN_COMBAT: " << (unitFlagInCombat ? "SET" : "clear");

        out << ", IsInCombat(): " << (bot->IsInCombat() ? "true" : "false");

        out << ", CMaNGOS attackers: " << bot->getAttackers().size();

        Unit* victim = bot->GetVictim();
        out << ", victim: " << (victim ? victim->GetName() : "none");

        out << " | BotAI: current target: ";
        PlayerbotAI* ai = bot->GetPlayerbotAI();
        Unit* aiTarget = ai->GetUnit(ai->GetAiObjectContext()->GetValue<ObjectGuid>("current target")->Get());
        if (aiTarget)
        {
            out << aiTarget->GetName() << " (" << aiTarget->GetObjectGuid().GetCounter() << ")";
            bool isInvalid = GetAiObjectContext()->GetValue<bool>("invalid target", "current target")->Get();
            out << ", invalid: " << (isInvalid ? "YES" : "no");
        }
        else
        {
            out << "none";
        }

        bool hasAttackers = GetAiObjectContext()->GetValue<bool>("has attackers")->Get();
        out << ", has attackers: " << (hasAttackers ? "true" : "false");

        out << " | Selection: " << bot->GetSelectionGuid().GetCounter();

        return out.str();
    }
    else if (command == "strategy")
    {
        return currentEngine->ListStrategies();
    }
    else if (command == "action")
    {
        return currentEngine->GetLastAction();
    }
    else if (command == "values")
    {
        return GetAiObjectContext()->FormatValues();
    }
    else if (command == "travel")
    {
        std::ostringstream out;

        TravelTarget* target = GetAiObjectContext()->GetValue<TravelTarget*>("travel target")->Get();

        if (target->GetGroupmember() && target->GetGroupmember().GetPlayer())
            out << target->GetGroupmember().GetPlayer()->GetName() << "'s ";

        if (target->GetDestination()) {
            out << "Target: " << target->GetDestination()->GetTitle();
        }

        if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_NONE)
        {
            out << "\nStatus: ";
            if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_READY)
                out << "ready";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_PREPARE)
                out << "preparing";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_TRAVEL)
                out << (target->IsForced() ? "forced traveling" : "traveling");
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_WORK)
                out << "working";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_COOLDOWN)
                out << "cooldown";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << "expired";

            if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << " [for " << (target->GetTimeLeft() / 1000) << "s]";

            if (target->GetRetryCount(true) || target->GetRetryCount(false))
                out << "(retry " << target->GetRetryCount(true) << "/" << target->GetRetryCount(false) << ")";           
        }

        return out.str();
    }
    else if (command == "traveldetail")
    {
        std::ostringstream out;

        TravelTarget* target = GetAiObjectContext()->GetValue<TravelTarget*>("travel target")->Get();

        if (target->GetGroupmember() && target->GetGroupmember().GetPlayer())
            out << target->GetGroupmember().GetPlayer()->GetName() << "'s ";

        if (target->GetDestination()) {
            out << target->GetDestination()->GetShortName() << " travel target";

            out << "\nTarget: " << target->GetDestination()->GetTitle();

            out << "\nDistance " << round(target->GetDestination()->DistanceTo(bot)) << "y";

            if (*target->GetPosition())
            {
                out << "\nLocation: " << target->GetPosition()->getAreaName();
                out << " (" << round(target->GetPosition()->distance(bot)) << "y)";
            }
        }
        
        if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_NONE)
        {
            out << "\nStatus: ";
            if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_READY)
                out << "ready";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_PREPARE)
                out << "preparing";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_TRAVEL)
                out << (target->IsForced() ? "forced traveling" : "traveling");
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_WORK)
                out << "working";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_COOLDOWN)
                out << "cooldown";
            else if (target->GetStatus() == TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << "expired";

            if (target->GetStatus() != TravelStatus::TRAVEL_STATUS_EXPIRED)
                out << " [for " << (target->GetTimeLeft() / 1000) << "s]";

            if (target->GetRetryCount(true) || target->GetRetryCount(false))
                out << "(retry " << target->GetRetryCount(true) << "/" << target->GetRetryCount(false) << ")";

            if (target->GetConditions().size())
            {
                out << "\nConditions: ";

                for (auto& condition : target->GetConditions())
                {
                    AiObjectContext* context = GetAiObjectContext();
                    out << condition;
                    if (AI_VALUE(bool, condition))
                        out << " (true)";
                    else
                        out << " (false)";

                    if (condition != target->GetConditions().back())
                        out << ", ";
                }
            }
        }

        return out.str();
    }
    else if (command.find("budget") == 0)
    {
        std::string sub;

        if (command.size() > 7)
            sub = command.substr(7);

        std::ostringstream out;

        AiObjectContext* context = GetAiObjectContext();

        if (sub.empty())
        {
            out << "Current money: " << ChatHelper::formatMoney(bot->GetMoney()) << " free to use:" << ChatHelper::formatMoney(AI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::anything)) << "\n";
            out << "Purpose: Needed | Available\n";
        }

        for (uint32 i = 1; i < (uint32)NeedMoneyFor::anything; i++)
        {
            NeedMoneyFor needMoneyFor = NeedMoneyFor(i);

            std::unordered_map<NeedMoneyFor, std::string> needStrMap =
            { { NeedMoneyFor::none, "nothing"},
              { NeedMoneyFor::repair, "repair"},
              { NeedMoneyFor::ammo, "ammo"},
              { NeedMoneyFor::spells, "spells"},
              { NeedMoneyFor::travel, "travel"},
              { NeedMoneyFor::consumables, "consumables"},
              { NeedMoneyFor::gear, "gear"},
              { NeedMoneyFor::guild, "guild"},
              { NeedMoneyFor::tradeskill, "tradeskill"},
              { NeedMoneyFor::skilltraining, "skilltraining"},
              { NeedMoneyFor::ah, "ah"},
              { NeedMoneyFor::mount, "mount"},
              { NeedMoneyFor::anything, "anything"}};

            if (!sub.empty() && needStrMap.at(needMoneyFor).find(sub) == std::string::npos)
                continue;

            out <<  needStrMap.at(needMoneyFor);

            out << ": " << ChatHelper::formatMoney(AI_VALUE2(uint32, "money needed for", i)) << " | " << ChatHelper::formatMoney(AI_VALUE2(uint32, "free money for", i));

            if (i != (uint32)NeedMoneyFor::mount)
                out << "\n";
        }

        return out.str();
    }
    std::ostringstream out; out << "invalid command: " << command;
    return out.str();
}

bool PlayerbotAI::HasSkill(SkillType skill)
{
    return bot->HasSkill(skill) && bot->GetSkillValue(skill) > 0;
}

bool ChatHandler::HandlePlayerbotCommand(char* args)
{
    return PlayerbotMgr::HandlePlayerbotMgrCommand(this, args);
}

bool ChatHandler::HandleRandomPlayerbotCommand(char* args)
{
    return RandomPlayerbotMgr::HandlePlayerbotConsoleCommand(this, args);
}

//Dummy handler until Chat.h can be modified.
bool ChatHandler::HandleAhBotCommand(char* args)
{
    return false;
}

float PlayerbotAI::GetRange(std::string type)
{
    float val = 0;

    if (type == "follow" && bot->GetGroup() && bot->GetGroup()->IsRaidGroup())
        type = "followraid";

    if (aiObjectContext) val = aiObjectContext->GetValue<float>("range", type)->Get();
    if (type == "attack" && HasStrategy("ranged", BotState::BOT_STATE_COMBAT))
    {
        // A shoot-distance setting is not the range of a caster's core spell.
        // Reuse the same learned-spell/talent limit as combat positioning, and
        // treat it as a maximum, not a preferred point that forces movement.
        float const maximum = partypos::UsableCombatRange(bot, bot->GetVictim(), partypos::ROLE_RANGED);
        float const requested = abs(val) >= 0.1f ? val
            : bot->getClass() == CLASS_HUNTER ? sPlayerbotAIConfig.shootDistance : sPlayerbotAIConfig.spellDistance;
        return std::min(requested, maximum);
    }
    if (abs(val) >= 0.1f) return val;

    if (type == "spell") return sPlayerbotAIConfig.spellDistance;
    if (type == "shoot") return sPlayerbotAIConfig.shootDistance;
    if (type == "flee") return sPlayerbotAIConfig.fleeDistance;
    if (type == "heal") return sPlayerbotAIConfig.healDistance;
    if (type == "follow") return sPlayerbotAIConfig.followDistance;
    if (type == "guard") return sPlayerbotAIConfig.sightDistance;
    if (type == "followraid") return sPlayerbotAIConfig.raidFollowDistance;
    if (type == "wandermin") return sPlayerbotAIConfig.wanderMinDistance;
    if (type == "wandermax") return sPlayerbotAIConfig.wanderMaxDistance;
    // [2026-10-29 站长口径] **引擎也不该把远程职业拉到近战**：
    //   带 "ranged" 策略的 bot，攻击距离 = 射程（shootDistance），而不是 0（=贴脸）。
    if (type == "attack")
        return HasStrategy("ranged", BotState::BOT_STATE_COMBAT) ? sPlayerbotAIConfig.shootDistance : 0;
    return 0;
}

//Copy from reputation GetFactionReaction
ReputationRank PlayerbotAI::GetFactionReaction(FactionTemplateEntry const* thisTemplate, FactionTemplateEntry const* otherTemplate)
{
    MANGOS_ASSERT(thisTemplate)
        MANGOS_ASSERT(otherTemplate)

        // Original logic begins

        if (otherTemplate->factionGroupMask & thisTemplate->enemyGroupMask)
            return REP_HOSTILE;

    if (thisTemplate->enemyFaction[0] && otherTemplate->faction)
    {
        for (unsigned int i : thisTemplate->enemyFaction)
        {
            if (i == otherTemplate->faction)
                return REP_HOSTILE;
        }
    }

    if (otherTemplate->factionGroupMask & thisTemplate->friendGroupMask)
        return REP_FRIENDLY;

    if (thisTemplate->friendFaction[0] && otherTemplate->faction)
    {
        for (unsigned int i : thisTemplate->friendFaction)
        {
            if (i == otherTemplate->faction)
                return REP_FRIENDLY;
        }
    }

    if (thisTemplate->factionGroupMask & otherTemplate->friendGroupMask)
        return REP_FRIENDLY;

    if (otherTemplate->friendFaction[0] && thisTemplate->faction)
    {
        for (unsigned int i : otherTemplate->friendFaction)
        {
            if (i == thisTemplate->faction)
                return REP_FRIENDLY;
        }
    }
    return REP_NEUTRAL;
}

bool PlayerbotAI::AddAura(Unit* unit, uint32 spellId)
{
    // number or [name] Shift-click form |color|Hspell:spell_id|h[name]|h|r or Htalent form

    SpellEntry const* spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(spellId);
    if (!spellInfo)
        return false;

    if (!IsSpellAppliesAura(spellInfo, (1 << EFFECT_INDEX_0) | (1 << EFFECT_INDEX_1) | (1 << EFFECT_INDEX_2)) &&
        !IsSpellHaveEffect(spellInfo, SPELL_EFFECT_PERSISTENT_AREA_AURA))
    {
        return false;
    }

    SpellAuraHolder* holder = CreateSpellAuraHolder(spellInfo, unit, unit);

    for (uint32 i = 0; i < MAX_EFFECT_INDEX; ++i)
    {
        uint8 eff = spellInfo->Effect[i];
        if (eff >= MAX_SPELL_EFFECTS)
            continue;
        if (IsAreaAuraEffect(eff) ||
            eff == SPELL_EFFECT_APPLY_AURA ||
            eff == SPELL_EFFECT_PERSISTENT_AREA_AURA)
        {
            int32 basePoints = spellInfo->CalculateSimpleValue(SpellEffectIndex(i));
            int32 damage = basePoints;
            Aura* aur = CreateAura(spellInfo, SpellEffectIndex(i), &damage, &basePoints, holder, unit);
            holder->AddAura(aur, SpellEffectIndex(i));
        }
    }
    if (!unit->AddSpellAuraHolder(holder))
        delete holder;

    return true;
}

void PlayerbotAI::InventoryIterateItems(IterateItemsVisitor* visitor, IterateItemsMask mask)
{
    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS)
        InventoryIterateItemsInBags(visitor);

    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP)
        InventoryIterateItemsInEquip(visitor);

    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BANK)
        InventoryIterateItemsInBank(visitor);

    if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BUYBACK)
        InventoryIterateItemsInBuyBack(visitor);
}

std::vector<Bag*> PlayerbotAI::GetEquippedAnyBags()
{
    std::vector<Bag*> bags;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* bag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            bags.push_back(bag);
        }
    }

    return bags;
}

std::vector<Bag*> PlayerbotAI::GetEquippedQuivers()
{
    std::vector<Bag*> bags;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* bag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (bag->GetProto()->Class == ITEM_CLASS_QUIVER)
            {
                bags.push_back(bag);
            }
        }
    }

    return bags;
}

std::vector<Item*> PlayerbotAI::GetInventoryAndEquippedItems()
{
    std::vector<Item*> items;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    items.push_back(pItem);
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; slot++)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
        {
            items.push_back(pItem);
        }
    }

    return items;
}

std::vector<Item*> PlayerbotAI::GetInventoryItems()
{
    std::vector<Item*> items;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    items.push_back(pItem);
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            items.push_back(pItem);
        }
    }

    return items;
}

uint32 PlayerbotAI::GetInventoryItemsCountWithId(uint32 itemId)
{
    uint32 count = 0;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    if (pItem->GetProto()->ItemId == itemId)
                    {
                        count += pItem->GetCount();
                    }
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                count += pItem->GetCount();
            }
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                count += pItem->GetCount();
            }
        }
    }

    return count;
}

bool PlayerbotAI::HasItemInInventory(uint32 itemId)
{

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
            {
                if (Item* pItem = pBag->GetItemByPos(j))
                {
                    if (pItem->GetProto()->ItemId == itemId)
                    {
                        return true;
                    }
                }
            }
        }
    }

    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                return true;
            }
        }
    }

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
    {
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pItem->GetProto()->ItemId == itemId)
            {
                return true;
            }
        }
    }

    return false;
}

/*
* @return true if has stacks which are not full for these items
*/
bool PlayerbotAI::HasNotFullStacksInBagsForLootItems(LootItemList &lootItemList)
{
    for (auto lootItem : lootItemList)
    {
        for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        {
            if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* pItem = pBag->GetItemByPos(j))
                    {
                        if (pItem->GetProto()->ItemId == lootItem->itemId
                            && pItem->GetCount() < pItem->GetMaxStackCount())
                        {
                            return true;
                        }
                    }
                }
            }
        }

        for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        {
            if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            {
                if (pItem->GetProto()->ItemId == lootItem->itemId
                    && pItem->GetCount() < pItem->GetMaxStackCount())
                {
                    return true;
                }
            }
        }
    }

    return false;
}

bool PlayerbotAI::HasQuestItemsInWOLootList(WorldObject* wo)
{
    if (!wo)
        return false;

    LootItemList lootItemList = {};

    if (wo->m_loot)
        wo->m_loot->GetLootItemsListFor(bot, lootItemList);

    if (HasQuestItemsInLootList(lootItemList))
    {
        return true;
    }

    return false;
}

bool PlayerbotAI::HasQuestItemsInLootList(LootItemList &lootItemList)
{
    for (auto lootItem : lootItemList)
    {
        if (lootItem->lootItemType == LOOTITEM_TYPE_QUEST)
        {
            return true;
        }
    }

    return false;
}

bool PlayerbotAI::CanLootSomethingFromWO(WorldObject* wo)
{
    if (!wo)
        return false;

    ObjectGuid guid = wo->GetObjectGuid();
    if (guid.IsCreature())
    {
        Creature* creature = GetCreature(guid);
        if (creature && sServerFacade.GetDeathState(creature) == CORPSE)
        {
            if (creature->m_loot->GetGoldAmount() > 0)
            {
                return true;
            }
            LootItemList lootItemList = {};

            if (creature->m_loot)
                creature->m_loot->GetLootItemsListFor(bot, lootItemList);

            if (HasNotFullStacksInBagsForLootItems(lootItemList))
            {
                return true;
            }
        }
    }
    else if (wo->IsGameObject())
    {
        GameObject* go = GetGameObject(guid);
        if (go)
        {
            LootItemList lootItemList = {};

            if (go->m_loot)
                go->m_loot->GetLootItemsListFor(bot, lootItemList);

            if (HasNotFullStacksInBagsForLootItems(lootItemList))
            {
                return true;
            }
        }
    }

    return false;
}

void PlayerbotAI::InventoryIterateItemsInBags(IterateItemsVisitor* visitor)
{
    for (int i = INVENTORY_SLOT_ITEM_START; i < INVENTORY_SLOT_ITEM_END; ++i)
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            if (!visitor->Visit(pItem))
                return;

    for (int i = KEYRING_SLOT_START; i < KEYRING_SLOT_END; ++i)
        if (Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            if (!visitor->Visit(pItem))
                return;

    for (int i = INVENTORY_SLOT_BAG_START; i < INVENTORY_SLOT_BAG_END; ++i)
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
            for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                if (Item* pItem = pBag->GetItemByPos(j))
                    if (!visitor->Visit(pItem))
                        return;
}

void PlayerbotAI::InventoryIterateItemsInEquip(IterateItemsVisitor* visitor)
{
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; slot++)
    {
        Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!pItem)
            continue;

        if (!visitor->Visit(pItem))
            return;
    }
}

void PlayerbotAI::InventoryIterateItemsInBank(IterateItemsVisitor* visitor)
{
    for (uint8 slot = BANK_SLOT_ITEM_START; slot < BANK_SLOT_ITEM_END; slot++)
    {
        Item* pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!pItem)
            continue;

        if (!visitor->Visit(pItem))
            return;
    }

    for (int i = BANK_SLOT_BAG_START; i < BANK_SLOT_BAG_END; ++i)
    {
        if (Bag* pBag = (Bag*)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, i))
        {
            if (pBag)
            {
                for (uint32 j = 0; j < pBag->GetBagSize(); ++j)
                {
                    if (Item* pItem = pBag->GetItemByPos(j))
                    {
                        if (!pItem)
                            continue;

                        if (!visitor->Visit(pItem))
                            return;
                    }
                }
            }
        }
    }

}

void PlayerbotAI::InventoryIterateItemsInBuyBack(IterateItemsVisitor* visitor)
{
    for (uint8 slot = BUYBACK_SLOT_START; slot < BUYBACK_SLOT_END; slot++)
    {
        Item* pItem = bot->GetItemFromBuyBackSlot(slot);
        if (!pItem)
            continue;

        if (!visitor->Visit(pItem))
            return;
    }
}

bool compare_items(const ItemPrototype* proto1, const ItemPrototype* proto2)
{
    if (proto1->Class != proto2->Class)
        return proto1->Class > proto2->Class;

    if (proto1->SubClass != proto2->SubClass)
        return proto1->SubClass < proto2->SubClass;

    if (proto1->Quality != proto2->Quality)
        return proto1->Quality < proto2->Quality;

    if (proto1->ItemLevel != proto2->ItemLevel)
        return proto1->ItemLevel > proto2->ItemLevel;

    return false;
}

bool compare_items_by_level(const Item* item1, const Item* item2)
{
    return compare_items(item1->GetProto(), item2->GetProto());
}

void PlayerbotAI::InventoryTellItems(Player* player, std::map<uint32, int> itemMap, std::map<uint32, bool> soulbound)
{
    std::list<ItemPrototype const*> items;
    for (std::map<uint32, int>::iterator i = itemMap.begin(); i != itemMap.end(); i++)
    {
        items.push_back(sObjectMgr.GetItemPrototype(i->first));
    }

    items.sort(compare_items);

    uint32 oldClass = -1;
    for (std::list<ItemPrototype const*>::iterator i = items.begin(); i != items.end(); i++)
    {
        ItemPrototype const* proto = *i;

        if (proto->Class != oldClass)
        {
            oldClass = proto->Class;
            switch (proto->Class)
            {
            case ITEM_CLASS_CONSUMABLE:
                TellPlayer(player, BOT_TEXT("--- consumable ---"));
                break;
            case ITEM_CLASS_CONTAINER:
                TellPlayer(player, BOT_TEXT("--- container ---"));
                break;
            case ITEM_CLASS_WEAPON:
                TellPlayer(player, BOT_TEXT("--- weapon ---"));
                break;
#ifndef MANGOSBOT_ZERO
            case ITEM_CLASS_GEM:
                TellPlayer(player, BOT_TEXT("--- gems ---"));
                break;
#endif
            case ITEM_CLASS_ARMOR:
                TellPlayer(player, BOT_TEXT("--- armor ---"));
                break;
            case ITEM_CLASS_REAGENT:
                TellPlayer(player, BOT_TEXT("--- reagent ---"));
                break;
            case ITEM_CLASS_PROJECTILE:
                TellPlayer(player, BOT_TEXT("--- projectile ---"));
                break;
            case ITEM_CLASS_TRADE_GOODS:
                TellPlayer(player, BOT_TEXT("--- trade goods ---"));
                break;
            case ITEM_CLASS_RECIPE:
                TellPlayer(player, BOT_TEXT("--- recipe ---"));
                break;
            case ITEM_CLASS_QUIVER:
                TellPlayer(player, BOT_TEXT("--- quiver ---"));
                break;
            case ITEM_CLASS_QUEST:
                TellPlayer(player, BOT_TEXT("--- quest items ---"));
                break;
            case ITEM_CLASS_KEY:
                TellPlayer(player, BOT_TEXT("--- keys ---"));
                break;
            case ITEM_CLASS_MISC:
                TellPlayer(player, BOT_TEXT("--- other ---"));
                break;
            }
        }

        InventoryTellItem(player, proto, itemMap[proto->ItemId], soulbound[proto->ItemId]);
    }
}

void PlayerbotAI::InventoryTellItem(Player* player, ItemPrototype const* proto, int count, bool soulbound)
{
    std::ostringstream out;
    out << GetChatHelper()->formatItem(proto, count);
    if (soulbound)
        out << " (soulbound)";
    TellPlayer(player, out.str());
}

#define VISIT_MASK(visitmask) \
    InventoryIterateItems(&visitor, visitmask);\
    found.insert(visitor.GetResult().begin(), visitor.GetResult().end())

#define VISIT \
    InventoryIterateItems(&visitor, mask);\
    found.insert(visitor.GetResult().begin(), visitor.GetResult().end())

#define RETURN_SORT_FOUND \
    std::list<Item*> result; \
    for (std::set<Item*>::iterator i = found.begin(); i != found.end(); ++i)\
        result.push_back(*i); \
    result.sort(compare_items_by_level); \
    return result

#define RETURN_FOUND \
    std::list<Item*> result; \
    for (std::set<Item*>::iterator i = found.begin(); i != found.end(); ++i)\
        result.push_back(*i); \
    return result


std::list<Item*> PlayerbotAI::InventoryParseItems(std::string text, IterateItemsMask mask)
{
    if (text.empty())
    {
        std::list<Item*> result;
        return result;
    }

    AiObjectContext* context = aiObjectContext;

    std::set<Item*> found;
    size_t pos = text.find(" ");
    int count = pos != std::string::npos ? atoi(text.substr(pos + 1).c_str()) : 999;

    //Look for item id's in the command.
    ItemIds ids = GetChatHelper()->parseItems(text);
    if (!ids.empty() && text.find("usage ") == std::string::npos)
    {
        for (ItemIds::iterator i = ids.begin(); i != ids.end(); i++)
        {
            FindItemByIdVisitor visitor(*i);
            VISIT;
        }

        //We want to stop looking if we found items from links or ids. However if the command is like "all 3" itemId 3 will be found. If so keep looking for more items.
        if (text.find("Hfound:") != -1 || text.find("Hitem:") != -1 || pos == std::string::npos)
        {
            RETURN_SORT_FOUND;
        }
    }

    if (text == "all" || text == "*")
    {
        FindAllItemVisitor visitor;
        VISIT_MASK(mask);
        RETURN_SORT_FOUND;
    }
    else if (text == "equip")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_EQUIP);
        RETURN_SORT_FOUND;
    }
    else if (text == "inventory")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BAGS))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
        RETURN_SORT_FOUND;
    }
    else if (text == "bank")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BANK))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BANK);
        RETURN_SORT_FOUND;
    }
    else if (text == "buyback")
    {
        if (!((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_BUYBACK))
            return {};

        FindAllItemVisitor visitor;
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BUYBACK);
        RETURN_SORT_FOUND;
    }
    else if (text == "food" || text == "conjured food")
    {
        FindFoodVisitor visitor(bot, 11, (text == "conjured food"));
        VISIT;
    }
    else if (text == "drink" || text == "water" || text == "conjured drink" || text == "conjured water")
    {
        FindFoodVisitor visitor(bot, 59, (text == "conjured drink" || text == "conjured water"));
        VISIT;
    }
    else if (text == "mana potion")
    {
        FindPotionVisitor visitor(bot, SPELL_EFFECT_ENERGIZE);
        VISIT;
    }
    else if (text == "healing potion")
    {
        FindPotionVisitor visitor(bot, SPELL_EFFECT_HEAL);
        VISIT;
    }
    else if (text == "mount")
    {
        FindMountVisitor visitor(bot);
        VISIT;
    }
    else if (text == "pet")
    {
        FindPetVisitor visitor(bot);
        VISIT;
    }
    else if (text == "ammo")
    {
        Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
        if (pItem)
        {
            FindAmmoVisitor visitor(bot, pItem->GetProto()->SubClass);
            VISIT;
        }
    }
    else if (text == "recipe")
    {
        FindRecipeVisitor visitor(bot);
        VISIT;
    }
    else if (text == "open")
    {
        FindOpenItemVisitor visitor(bot);
        VISIT;
    }
    else if (text == "quest")
    {
        FindQuestItemVisitor visitor(bot);
        VISIT;
    }
    else if (text.find("usage ") == 0)
    {
        FindItemUsageVisitor visitor(bot, ItemUsage(stoi(text.substr(6))));
        VISIT_MASK(mask == IterateItemsMask::ITERATE_ITEMS_IN_BANK ? IterateItemsMask::ITERATE_ITEMS_IN_BANK : IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
    }
    else if (text == "tradeskill")
    {
        FindItemUsageVisitor visitor(bot, ItemUsage::ITEM_USAGE_SKILL);
        VISIT;
    }
    else if (text == "use")
    {
        FindItemUsageVisitor visitor(bot, ItemUsage::ITEM_USAGE_USE);
        VISIT;
    }
    else if (text == "ah")
    {
        FindItemUsageVisitor visitor(bot, ItemUsage::ITEM_USAGE_AH);
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);

        visitor = FindItemUsageVisitor(bot, ItemUsage::ITEM_USAGE_BROKEN_AH);
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);
    }
    else if (text == "vendor")
    {
        bool vendorAH = AI_VALUE(uint8, "bag space") > 80 && !urand(0, 10);
        FindVendorItemsVisitor visitor(bot, vendorAH);
        VISIT_MASK(IterateItemsMask::ITERATE_ITEMS_IN_BAGS);      
    }

    uint32 quality = GetChatHelper()->parseItemQuality(text);
    if (quality != MAX_ITEM_QUALITY)
    {
        FindItemsByQualityVisitor visitor(quality, count);
        VISIT;
    }

    uint32 itemClass = MAX_ITEM_CLASS, itemSubClass = 0;
    GetChatHelper()->parseItemClass(text, &itemClass, &itemSubClass);
    if (itemClass != MAX_ITEM_CLASS)
    {
        FindItemsByClassVisitor visitor(itemClass, itemSubClass);
        VISIT;
    }

    uint32 fromSlot = GetChatHelper()->parseSlot(text);
    if (fromSlot != EQUIPMENT_SLOT_END)
    {
        if ((uint8)mask & (uint8)IterateItemsMask::ITERATE_ITEMS_IN_EQUIP)
        {
            Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, fromSlot);
            if (item)
                found.insert(item);
        }

        FindItemBySlotVisitor visitor(bot, fromSlot);
        VISIT;
    }

    ItemIds outfit = InventoryFindOutfitItems(text);
    if (!outfit.empty())
    {
        FindItemByIdsVisitor visitor(outfit);
        VISIT;
    }

    if (found.size() == 0 && quality == MAX_ITEM_QUALITY && itemClass == MAX_ITEM_CLASS && fromSlot == EQUIPMENT_SLOT_END && outfit.empty())
    {
        FindNamedItemVisitor visitor(bot, text);
        VISIT;
    }

    RETURN_SORT_FOUND;
}

uint32 PlayerbotAI::InventoryGetItemCount(FindItemVisitor* visitor, IterateItemsMask mask)
{
    InventoryIterateItems(visitor, mask);
    uint32 count = 0;
    std::list<Item*>& items = visitor->GetResult();
    for (std::list<Item*>::iterator i = items.begin(); i != items.end(); ++i)
    {
        Item* item = *i;
        count += item->GetCount();
    }
    return count;
}

ItemIds PlayerbotAI::InventoryFindOutfitItems(std::string name)
{
    AiObjectContext* context = GetAiObjectContext();
    std::list<std::string>& outfits = AI_VALUE(std::list<std::string>&, "outfit list");
    for (std::list<std::string>::iterator i = outfits.begin(); i != outfits.end(); ++i)
    {
        std::string outfit = *i;
        if (name == InventoryParseOutfitName(outfit))
            return InventoryParseOutfitItems(outfit);
    }
    return std::set<uint32>();
}

void PlayerbotAI::AccelerateRespawn(Creature* creature, float accelMod)
{
    if (!creature)
        return;

    if (!sPlayerbotAIConfig.respawnModForPlayerBots && HasRealPlayerMaster())
        return;

    if (!sPlayerbotAIConfig.respawnModForInstances && !WorldPosition(creature).isOverworld())
        return;

    AiObjectContext* context = aiObjectContext;
    if (!accelMod)
    {
        if (!sPlayerbotAIConfig.respawnModHostile && !sPlayerbotAIConfig.respawnModNeutral)
            return;

        uint32 playersNr = AI_VALUE_LAZY(std::list<ObjectGuid>, "nearest friendly players").size()+1;


        if (playersNr <= sPlayerbotAIConfig.respawnModThreshold)
            return;

        playersNr = std::min(playersNr - sPlayerbotAIConfig.respawnModThreshold, sPlayerbotAIConfig.respawnModMax);

        accelMod = playersNr * (creature->CanAttackOnSight(bot) ? sPlayerbotAIConfig.respawnModHostile : sPlayerbotAIConfig.respawnModNeutral) * 0.01f;
    }

    if (!accelMod)
        return;

    uint32 m_respawnDelay;
    uint32 m_corpseAccelerationDecayDelay;

    if (accelMod >= 1)
    {
        m_respawnDelay = 0;
        m_corpseAccelerationDecayDelay = 0;
    }
    else
    {
        CreatureData const* data = sObjectMgr.GetCreatureData(creature->GetDbGuid());

        if (!data)
            return;

        m_respawnDelay = data->GetRandomRespawnTime() * IN_MILLISECONDS;
        m_corpseAccelerationDecayDelay = MINIMUM_LOOTING_TIME;

        uint32 totalDelay = m_respawnDelay + m_corpseAccelerationDecayDelay;

        if (m_respawnDelay < totalDelay * accelMod)
        {
            if ((m_corpseAccelerationDecayDelay- ((totalDelay * accelMod) - m_respawnDelay)) < 0)
                sLog.outError("m_corpseAccelerationDecayDelay: %d, totalDelay: %d, accelMod: %f, m_respawnDelay: %d", m_corpseAccelerationDecayDelay, totalDelay, accelMod, m_respawnDelay);

            m_corpseAccelerationDecayDelay -= (totalDelay * accelMod) - m_respawnDelay;
            m_respawnDelay = 0;
        }
        else
            m_respawnDelay -= totalDelay * accelMod;
    }

    creature->SetRespawnDelay(m_respawnDelay / IN_MILLISECONDS,true);

    if (!m_corpseAccelerationDecayDelay && creature->m_loot)
    {
        LootAccess const* lootAccess = reinterpret_cast<LootAccess const*>(creature->m_loot);

        if (lootAccess->IsLootedForAll()) //No loot left. Just despawn the corpse.
        {
            creature->RemoveCorpse();
            return;
        }

        uint32 defaultDelay = 2 * MINUTE;

        CreatureInfo const* cinfo = creature->GetCreatureInfo();

        if (cinfo->CorpseDelay)
            defaultDelay = cinfo->CorpseDelay;
        else if (sObjectMgr.IsEncounter(creature->GetEntry(), creature->GetMapId()))
        {
            // encounter boss forced decay timer to 1h
            defaultDelay = 3600;                               // TODO: maybe add that to config file
        }
        else
        {
            switch (cinfo->Rank)
            {
            case CREATURE_ELITE_RARE:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_RARE);
                break;
            case CREATURE_ELITE_ELITE:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_ELITE);
                break;
            case CREATURE_ELITE_RAREELITE:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_RAREELITE);
                break;
            case CREATURE_ELITE_WORLDBOSS:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_WORLDBOSS);
                break;
            default:
                defaultDelay = sWorld.getConfig(CONFIG_UINT32_CORPSE_DECAY_NORMAL);
                break;
            }
        }

        defaultDelay *= static_cast<uint32>(IN_MILLISECONDS) / (1+accelMod);

        //We will decrease the loot time by a factor capping at 20 seconds.
        m_corpseAccelerationDecayDelay = std::max(uint32(20 * static_cast<uint32>(IN_MILLISECONDS)), defaultDelay);
        creature->SetCorpseAccelerationDelay(m_corpseAccelerationDecayDelay);

        creature->ReduceCorpseDecayTimer();
        return;
    }
    MANGOS_ASSERT(m_corpseAccelerationDecayDelay < 24 * HOUR * static_cast<uint32>(IN_MILLISECONDS));
    creature->SetCorpseAccelerationDelay(m_corpseAccelerationDecayDelay);
}

std::list<Unit*> PlayerbotAI::GetAllHostileUnitsAroundWO(WorldObject* wo, float distanceAround)
{
    std::list<Unit*> hostileUnits;
    MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck u_check(wo, distanceAround);
    MaNGOS::UnitListSearcher<MaNGOS::AnyUnfriendlyUnitInObjectRangeCheck> searcher(hostileUnits, u_check);
    Cell::VisitAllObjects(wo, searcher, distanceAround);

    //bugs out with players very rarely - returns friendly as hostile to bots

    return hostileUnits;
}

std::list<Unit*> PlayerbotAI::GetAllHostileNPCNonPetUnitsAroundWO(WorldObject* wo, float distanceAround)
{
    std::list<Unit*> hostileUnitsNonPlayers;
    for (auto hostileUnit : GetAllHostileUnitsAroundWO(wo, distanceAround))
    {
        if (!hostileUnit->IsPlayer() && !hostileUnit->IsCorpse())
        {
            if (hostileUnit->IsCreature())
            {
                Creature* creature = GetCreature(hostileUnit->GetObjectGuid());
                if (!creature || (creature && creature->IsPet()) || !sServerFacade.IsHostileTo(bot, creature))
                {
                    continue;
                }
            }

            hostileUnitsNonPlayers.push_back(hostileUnit);
        }
    }

    return hostileUnitsNonPlayers;
}

void PlayerbotAI::SendDelayedPacket(WorldSession* session, futurePackets futPackets)
{
    std::thread t([session, futPacket = std::move(futPackets)]() mutable {
        for (auto& delayedPacket : futPacket.get())
        {
            if (delayedPacket.second)
                std::this_thread::sleep_for(std::chrono::milliseconds(delayedPacket.second));

            std::unique_ptr<WorldPacket> packetPtr(new WorldPacket(delayedPacket.first));
            session->QueuePacket(std::move(packetPtr));
        }
    });

    t.detach();
}

void PlayerbotAI::ReceiveDelayedPacket(futurePackets futPackets)
{
    PacketHandlingHelper* handler = &botOutgoingPacketHandlers;
    std::thread t([handler, futPackets = std::move(futPackets)]() mutable {
        for (auto& delayedPacket : futPackets.get())
        {            
            handler->AddPacket(delayedPacket.first);
            if(delayedPacket.second)
                std::this_thread::sleep_for(std::chrono::milliseconds(delayedPacket.second));
        }
        });

    t.detach();
}

PlayerbotHolder* PlayerbotAI::GetHolder() const
{
    if (sRandomPlayerbotMgr.IsRandomBot(bot))
        return &sRandomPlayerbotMgr;

    if (bot->GetMaster())
        return static_cast<Player*>(bot->GetMaster())->GetPlayerbotMgr();

    return bot->GetPlayerbotMgr();
}

std::string PlayerbotAI::InventoryParseOutfitName(std::string outfit)
{
    int pos = outfit.find("=");
    if (pos == -1) return "";
    return outfit.substr(0, pos);
}

ItemIds PlayerbotAI::InventoryParseOutfitItems(std::string text)
{
    ItemIds itemIds;

    uint8 pos = text.find("=") + 1;
    while (pos < text.size())
    {
        int endPos = text.find(',', pos);
        if (endPos == -1)
            endPos = text.size();

        std::string idC = text.substr(pos, endPos - pos);
        uint32 id = atol(idC.c_str());
        pos = endPos + 1;
        if (id)
            itemIds.insert(id);
    }

    return itemIds;
}

void PlayerbotAI::Ping(float x, float y)
{
    WorldPacket data(MSG_MINIMAP_PING, (8 + 4 + 4));
    data << bot->GetObjectGuid();
    data << x;
    data << y;

    if (bot->GetGroup())
    {
        bot->GetGroup()->BroadcastPacket(
#ifdef MANGOS
            & data,
#endif
#ifdef CMANGOS
            data,
#endif
            true, -1, bot->GetObjectGuid());
    }
    else
    {
        bot->GetSession()->SendPacket(
#ifdef MANGOS
            & data
#endif
#ifdef CMANGOS
            data
#endif
            );
    }
}

void PlayerbotAI::Poi(float x, float y, std::string icon_name, Player* player, uint32 flags, uint32 icon, uint32 icon_data)
{
    if (!player)
        player = master;

    if (!player)
        return;

    WorldPacket data(SMSG_GOSSIP_POI, (4 + 4 + 4 + 4 + 4 + 10)); // guess size
    data << flags;
    data << x;
    data << y;
    data << icon;
    data << icon_data;
    data << icon_name;

    sServerFacade.SendPacket(player, data);
}

//Find Poison ...Natsukawa
Item* PlayerbotAI::FindPoison() const
{
   // list out items in main backpack
   for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; slot++)
   {
      Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
      if (pItem)
      {
         const ItemPrototype* const pItemProto = pItem->GetProto();

         if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
            continue;

         if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == 6)
            return pItem;
      }
   }
   // list out items in other removable backpacks
   for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
   {
      const Bag* const pBag = (Bag *)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
      if (pBag)
         for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
         {
            Item* const pItem = bot->GetItemByPos(bag, slot);
            if (pItem)
            {
               const ItemPrototype* const pItemProto = pItem->GetProto();

               if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
                  continue;

               if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == 6)
                  return pItem;
            }
         }
   }
   return NULL;
}

Item* PlayerbotAI::FindConsumable(uint32 displayId) const
{
   // list out items in main backpack
   for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; slot++)
   {
      Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
      if (pItem)
      {
         const ItemPrototype* const pItemProto = pItem->GetProto();

         if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
            continue;

         if ((pItemProto->Class == ITEM_CLASS_CONSUMABLE || pItemProto->Class == ITEM_CLASS_TRADE_GOODS) && pItemProto->DisplayInfoID == displayId)
            return pItem;
      }
   }
   // list out items in other removable backpacks
   for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
   {
      const Bag* const pBag = (Bag *)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
      if (pBag)
         for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
         {
            Item* const pItem = bot->GetItemByPos(bag, slot);
            if (pItem)
            {
               const ItemPrototype* const pItemProto = pItem->GetProto();

               if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
                  continue;

               if ((pItemProto->Class == ITEM_CLASS_CONSUMABLE || pItemProto->Class == ITEM_CLASS_TRADE_GOODS) && pItemProto->DisplayInfoID == displayId)
                  return pItem;
            }
         }
   }
   return NULL;
}

Item* PlayerbotAI::FindBandage() const
{
   // list out items in main backpack
   for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; slot++)
   {
      Item* const pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
      if (pItem)
      {
         const ItemPrototype* const pItemProto = pItem->GetProto();

         if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
            continue;
#ifdef MANGOSBOT_ZERO
         if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_FOOD)
#else
         if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_BANDAGE)
#endif
            return pItem;
      }
   }
   // list out items in other removable backpacks
   for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
   {
      const Bag* const pBag = (Bag *)bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bag);
      if (pBag)
         for (uint8 slot = 0; slot < pBag->GetBagSize(); ++slot)
         {
            Item* const pItem = bot->GetItemByPos(bag, slot);
            if (pItem)
            {
               const ItemPrototype* const pItemProto = pItem->GetProto();

               if (!pItemProto || bot->CanUseItem(pItemProto) != EQUIP_ERR_OK)
                  continue;

#ifdef MANGOSBOT_ZERO
               if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_FOOD)
#else
               if (pItemProto->Class == ITEM_CLASS_CONSUMABLE && pItemProto->SubClass == ITEM_SUBCLASS_BANDAGE)
#endif
                  return pItem;
            }
         }
   }
   return nullptr;
}

static const uint32 uPriorizedSharpStoneIds[8] =
{
    ADAMANTITE_SHARPENING_DISPLAYID, FEL_SHARPENING_DISPLAYID, ELEMENTAL_SHARPENING_DISPLAYID, DENSE_SHARPENING_DISPLAYID,
    SOLID_SHARPENING_DISPLAYID, HEAVY_SHARPENING_DISPLAYID, COARSE_SHARPENING_DISPLAYID, ROUGH_SHARPENING_DISPLAYID
};

static const uint32 uPriorizedWeightStoneIds[8] =
{
    ADAMANTITE_WEIGHTSTONE_DISPLAYID, FEL_WEIGHTSTONE_DISPLAYID, ELEMENTAL_SHARPENING_DISPLAYID, DENSE_WEIGHTSTONE_DISPLAYID,
    SOLID_WEIGHTSTONE_DISPLAYID, HEAVY_WEIGHTSTONE_DISPLAYID, COARSE_WEIGHTSTONE_DISPLAYID, ROUGH_WEIGHTSTONE_DISPLAYID
};

/**
 * FindStoneFor()
 * return Item* Returns sharpening/weight stone item eligible to enchant a bot weapon
 *
 * params:weapon Item* the weap�n the function should search and return a enchanting item for
 * return nullptr if no relevant item is found in bot inventory, else return a sharpening or weight
 * stone based on the weapon subclass
 *
 */
Item* PlayerbotAI::FindStoneFor(Item* weapon) const
{
    if (ai::weaponenchant::ForSpec(bot->getClass(), AiFactory::GetPlayerSpecTab(bot)) != ai::weaponenchant::Kind::Stone)
        return nullptr;
    Item* stone;
    ItemPrototype const* pProto = weapon->GetProto();
    if (pProto && pProto->Class == ITEM_CLASS_WEAPON && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD || pProto->SubClass == ITEM_SUBCLASS_WEAPON_SWORD2
        || pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_AXE2
        || pProto->SubClass == ITEM_SUBCLASS_WEAPON_DAGGER))
    {
        for (uint8 i = 0; i < countof(uPriorizedSharpStoneIds); ++i)
        {
            stone = FindConsumable(uPriorizedSharpStoneIds[i]);
            if (stone)
                return stone;
        }
    }
    else if (pProto && pProto->Class == ITEM_CLASS_WEAPON && (pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE || pProto->SubClass == ITEM_SUBCLASS_WEAPON_MACE2))
    {
        for (uint8 i = 0; i < countof(uPriorizedWeightStoneIds); ++i)
        {
            stone = FindConsumable(uPriorizedWeightStoneIds[i]);
            if (stone)
                return stone;
        }
    }

    return nullptr;
}

static const uint32 uPriorizedWizardOilIds[5] =
{
    MINOR_WIZARD_OIL, LESSER_WIZARD_OIL, BRILLIANT_WIZARD_OIL, WIZARD_OIL, SUPERIOR_WIZARD_OIL
};

static const uint32 uPriorizedManaOilIds[4] =
{
   MINOR_MANA_OIL, LESSER_MANA_OIL, BRILLIANT_MANA_OIL, SUPERIOR_MANA_OIL,
};

Item* PlayerbotAI::FindOilFor(Item* weapon) const
{
    if (!weapon || !weapon->GetProto() || weapon->GetProto()->Class != ITEM_CLASS_WEAPON)
        return nullptr;
    auto const kind = ai::weaponenchant::ForSpec(bot->getClass(), AiFactory::GetPlayerSpecTab(bot));
    if (kind == ai::weaponenchant::Kind::WizardOil)
    {
        for (uint32 display : {SUPERIOR_WIZARD_OIL, BRILLIANT_WIZARD_OIL, WIZARD_OIL, LESSER_WIZARD_OIL, MINOR_WIZARD_OIL})
            if (Item* oil = FindConsumable(display)) return oil;
    }
    else if (kind == ai::weaponenchant::Kind::ManaOil)
    {
        for (uint32 display : {SUPERIOR_MANA_OIL, BRILLIANT_MANA_OIL, LESSER_MANA_OIL, MINOR_MANA_OIL})
            if (Item* oil = FindConsumable(display)) return oil;
    }
    return nullptr;
}

//  on self
void PlayerbotAI::ImbueItem(Item* item)
{
   ImbueItem(item, TARGET_FLAG_SELF, ObjectGuid());
}

//  item on unit
void PlayerbotAI::ImbueItem(Item* item, Unit* target)
{
   if (!target)
      return;

   ImbueItem(item, TARGET_FLAG_UNIT, target->GetObjectGuid());
}

//  item on equipped item
void PlayerbotAI::ImbueItem(Item* item, uint8 targetInventorySlot)
{
   if (targetInventorySlot >= EQUIPMENT_SLOT_END)
      return;

   Item* const targetItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, targetInventorySlot);
   if (!targetItem)
      return;

   ImbueItem(item, TARGET_FLAG_ITEM, targetItem->GetObjectGuid());
}

// generic item use method
#ifdef MANGOSBOT_ZERO
void PlayerbotAI::ImbueItem(Item* item, uint16 targetFlag, ObjectGuid targetGUID)
#else
void PlayerbotAI::ImbueItem(Item* item, uint32 targetFlag, ObjectGuid targetGUID)
#endif
{
   if (!item)
      return;

   uint8 bagIndex = item->GetBagSlot();
   uint8 slot = item->GetSlot();
   uint8 cast_count = 0;
   ObjectGuid item_guid = item->GetObjectGuid();

   uint32 spellId = 0;
   uint8 spell_index = 0;
   for (uint8 i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
   {
      if (item->GetProto()->Spells[i].SpellId > 0)
      {
         spellId = item->GetProto()->Spells[i].SpellId;
         spell_index = i;
         break;
      }
   }

#ifdef CMANGOS
   std::unique_ptr<WorldPacket> packet(new WorldPacket(CMSG_USE_ITEM, 20));
#endif
#ifdef MANGOS
   WorldPacket* packet = new WorldPacket(CMSG_USE_ITEM);
#endif

   *packet << bagIndex;
   *packet << slot;
   *packet << spell_index;
#ifdef MANGOSBOT_ZERO
   *packet << targetFlag;
#endif
#ifdef MANGOSBOT_ONE
   *packet << cast_count;
   *packet << item_guid;
   *packet << targetFlag;
#endif
#ifdef MANGOSBOT_TWO
   *packet << spellId << item_guid << uint32(0) << uint8(0);
   *packet << targetFlag;
#endif

#ifdef CMANGOS
   if (targetFlag & (TARGET_FLAG_UNIT | TARGET_FLAG_ITEM | TARGET_FLAG_GAMEOBJECT))
#endif
#ifdef MANGOS
   if (targetFlag & (TARGET_FLAG_UNIT | TARGET_FLAG_ITEM | TARGET_FLAG_OBJECT))
#endif
      *packet << targetGUID.WriteAsPacked();

#ifdef CMANGOS
   bot->GetSession()->QueuePacket(std::move(packet));
#endif
#ifdef MANGOS
   bot->GetSession()->QueuePacket(packet);
#endif
}

void PlayerbotAI::EnchantItemT(uint32 spellid, uint8 slot, Item* item)
{
    Item* pItem = nullptr;
    if (item)
        pItem = item;
    else
        pItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);

   if (!pItem)
    return;

   if (pItem->GetSlot() != slot)
       return;

#ifdef CMANGOS
   if (pItem->GetOwner() == nullptr)
       return;
#endif

#ifdef MANGOS
   SpellEntry const* spellInfo = sSpellStore.LookupEntry(spellid);
#else
   SpellEntry const* spellInfo = sSpellTemplate.LookupEntry<SpellEntry>(spellid);
#endif
   if (!spellInfo)
      return;

   uint32 enchantid = spellInfo->EffectMiscValue[0];
   if (!enchantid)
   {
      sLog.outError("%u: Invalid enchantid %s %s" , enchantid , " report to devs", bot->GetName());
      return;
   }

   if (!((1 << pItem->GetProto()->SubClass) & spellInfo->EquippedItemSubClassMask) &&
      !((1 << pItem->GetProto()->InventoryType) & spellInfo->EquippedItemInventoryTypeMask))
   {

      sLog.outError("%s: items could not be enchanted, wrong item type equipped", bot->GetName());

      return;
   }

#ifdef MANGOSBOT_TWO
   EnchantmentSlot enchantSlot = spellInfo->Effect[0] == SPELL_EFFECT_ENCHANT_ITEM_PRISMATIC ? PRISMATIC_ENCHANTMENT_SLOT : PERM_ENCHANTMENT_SLOT;
#else
   EnchantmentSlot enchantSlot = PERM_ENCHANTMENT_SLOT;
#endif

   bot->ApplyEnchantment(pItem, enchantSlot, false);
   pItem->SetEnchantment(enchantSlot, enchantid, 0, 0);
   bot->ApplyEnchantment(pItem, enchantSlot, true);

   sLog.outDetail("%s: items was enchanted successfully!", bot->GetName());
}

uint32 PlayerbotAI::GetBuffedCount(Player* player, std::string spellname)
{
    Group* group = bot->GetGroup();
    uint32 bcount = 0;

    if (group)
    {
        for (GroupReference *gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* member = gref->getSource();
            if (!member || !member->IsInWorld() && member->GetMapId() != bot->GetMapId())
                continue;

            if (!member->IsInGroup(player, true))
                continue;

            if (HasAura(spellname, member))
                bcount++;
        }
    }
    return bcount;
}

// [tank-wait 2026-10-18 站长口径] "如果有人掉队 T 不应该继续往前走"
//   坦克在"队伍里有人掉队"时停下原地等：
//     * 判定：自己是坦克、在队伍里(>=2 人)、自己不在战斗；
//             至少一名队友同 map + 同 instance、活着、没在传送，
//             离"队伍参考点"(队长/master；坦克自己在带队时参考点就是自己) > AiPlayerbot.TankWaitForGroupDistance，
//             且离坦克自己 > 同一阈值（"跑到我前面去"不算掉队，必须掉在队伍后面）；
//             掉线的队友(GroupReference::getSource() == nullptr)、死亡、在别的图/副本的一律不计（否则会永远等）。
//     * 行为：CanMove() 返回 false ⇒
//             (a) UpdateAI 里既有的 "force stop if moving but should not" 分支会 StopMoving() —— 原地等；
//             (b) MovementAction::isPossible() / FollowAction / MoveToTravelTargetAction 等都不会再往前走；
//             同一等待周期里给队伍发一句提示（BOT_TEXT("tank_wait_for_group")；台词表没有这个 key 就不发）。
//     * 超时：最多等 AiPlayerbot.TankWaitForGroupTimeout 秒，然后恢复前进，
//             并给一个等长的冷却期(tankWaitForGroupResumeAt)，避免"走两步停一步"的抖动和永久僵住。
bool PlayerbotAI::ShouldTankWaitForGroup()
{
    if (!sPlayerbotAIConfig.tankWaitForGroupEnabled)
        return false;
    if (PullStrategy* command = PullStrategy::Get(this))
        if (command->HasPendingPlayerOpening())
        {
            tankWaitForGroupStart = tankWaitForGroupResumeAt = 0;
            return false;
        }

    // 战场/竞技场不适用（大团里总有人离得远，会变成集体发呆）
    if (bot->InBattleGround())
    {
        tankWaitForGroupStart = 0;
        tankWaitForGroupResumeAt = 0;
        return false;
    }

    if (dpsfsm::PartyInCombat(bot, false))
    {
        tankWaitForGroupStart = tankWaitForGroupResumeAt = 0;
        return false;
    }

    Group* group = bot->GetGroup();
    if (!group || group->GetMembersCount() < 2)
    {
        tankWaitForGroupStart = 0;
        return false;
    }

    if (!IsTank(bot))
        return false;

    const time_t now = time(0);

    // 队伍参考点：队长(或 master)。坦克自己在带队时参考点就是坦克自己。
    Player* groupMaster = GetGroupMaster();
    Player* reference = (groupMaster && groupMaster != bot) ? groupMaster : (GetMaster() && GetMaster() != bot ? GetMaster() : bot);

    if (reference != bot && (reference->GetMapId() != bot->GetMapId() || reference->GetInstanceId() != bot->GetInstanceId()))
        reference = bot;

    const float threshold = sPlayerbotAIConfig.tankWaitForGroupDistance;
    Player* laggingMember = nullptr;
    float laggingDistance = 0.0f;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->getSource();

        // 掉线/还没加载的队友(getSource() == nullptr)不算掉队
        if (!member || member == bot || member == reference || member == GetMaster() || member == groupMaster)
            continue;

        if (!sServerFacade.IsAlive(member) || member->IsBeingTeleported())
            continue;

        // 不在同一张地图/同一个副本实例 ⇒ 不算掉队
        if (member->GetMapId() != bot->GetMapId() || member->GetInstanceId() != bot->GetInstanceId())
            continue;

        const float distanceToBot = sServerFacade.GetDistance2d(bot, member);
        if (distanceToBot <= threshold)
            continue;

        // 只是跑到坦克前面去了（没掉在队伍参考点后面）⇒ 不算掉队
        if (reference != bot && sServerFacade.GetDistance2d(reference, member) <= threshold)
            continue;

        if (!laggingMember || distanceToBot > laggingDistance)
        {
            laggingMember = member;
            laggingDistance = distanceToBot;
        }
    }

    if (!laggingMember)
    {
        // 人都跟上了：清掉等待/冷却状态，下次有人掉队立刻重新开始等
        tankWaitForGroupStart = 0;
        tankWaitForGroupResumeAt = 0;
        return false;
    }

    // 超时后的冷却期：这段时间里不再等（给坦克追上队伍的机会，也避免队伍被一直拖住）
    if (tankWaitForGroupResumeAt)
    {
        if (now < tankWaitForGroupResumeAt)
            return false;

        tankWaitForGroupResumeAt = 0;
    }

    if (!tankWaitForGroupStart)
    {
        tankWaitForGroupStart = now;

        // 只给"正在往前走"的坦克发提示（站着不动时不用喊）
        if (!bot->IsStopped())
        {
            std::string text = BOT_TEXT("tank_wait_for_group");
            if (!text.empty())
            {
                Player* requester = GetMaster() ? GetMaster() : bot;
                TellPlayerNoFacing(requester, text, PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            }
        }

        return true;
    }

    if (now - tankWaitForGroupStart >= (time_t)sPlayerbotAIConfig.tankWaitForGroupTimeout)
    {
        // 等够了：恢复前进，并给一个等长冷却期，避免"走两步又停"的抖动
        tankWaitForGroupStart = 0;
        tankWaitForGroupResumeAt = now + (time_t)sPlayerbotAIConfig.tankWaitForGroupTimeout;
        return false;
    }

    return true;
}

bool PlayerbotAI::CanMove()
{
    if (bot->GetMotionMaster()->IsBotKnockback()) return false;
    if (bot && ai::encounterlock::Active(bot)) return false;
    // do not allow if not vehicle driver
    if (IsInVehicle() && !IsInVehicle(true))
    {
        return false;
    }

    if (sServerFacade.IsFrozen(bot))
    {
        return false;
    }
    if (sServerFacade.IsInRoots(bot))
    {
        return false;
    }
    if (sServerFacade.IsFeared(bot))
    {
        return false;
    }
    if (sServerFacade.IsCharmed(bot))
    {
        return false;
    }
    if (bot->IsStunned())
    {
        return false;
    }
    if (bot->HasAuraType(SPELL_AURA_SPIRIT_OF_REDEMPTION))
    {
        return false;
    }
    if (bot->IsPolymorphed())
    {
        return false;
    }
    if (bot->IsTaxiFlying())
    {
        return false;
    }
    if (sServerFacade.UnitIsDead(bot) && !bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST))
    {
        return false;
    }
    if (bot->IsBeingTeleported())
    {
        return false;
    }
    if (bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
    {
        return false;
    }
    if (bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_CLIENT_CONTROL_LOST))
    {
        return false;
    }
    if (IsJumping())
    {
        return false;
    }
#ifdef MANGOSBOT_ONE
    if (bot->IsFalling())
    {
        return false;
    }
    if (bot->IsJumping())
    {
        return false;
    }
#else
    if (bot->IsFalling())
    {
        return false;
    }
#endif

    MotionMaster& mm = *bot->GetMotionMaster();
    MovementGeneratorType currentMotion = mm.GetCurrentMovementGeneratorType();
    
#ifdef CMANGOS
    if (currentMotion == TAXI_MOTION_TYPE)
    {
        return false;
    }
    if (currentMotion == FALL_MOTION_TYPE)
    {
        return false;
    }
#endif
#ifdef MANGOS
    if (currentMotion == FLIGHT_MOTION_TYPE)
    {
        return false;
    }
#endif

    // [tank-wait 2026-10-18 站长口径] "如果有人掉队 T 不应该继续往前走"：
    //   坦克在队伍里有人掉队时停下等（见 ShouldTankWaitForGroup()）。放在最后，硬性不能动的判定优先。
    if (!sServerFacade.IsInCombat(bot) && bot->GetGroup() && bot->GetGroup()->GetMembersCount() > 1 && ShouldTankWaitForGroup())
        return false;

    return true;
}

void PlayerbotAI::StopMoving()
{
    if (bot->GetMotionMaster()->IsBotKnockback()) return;
    if (!bot->GetMotionMaster()->CanChangeMovement()) return;
    if (sPlayerbotAIConfig.simMode && std::getenv("PB_COVER_STOP_TRACE") && bot->IsInWorld()
        && !bot->IsBeingTeleported() && !bot->movespline->Finalized() && partypos::CastCoverActive(bot))
    {
        static std::mutex traceMutex;
        static std::map<uint32,uint32> last;
        uint32 const now=WorldTimer::getMSTime();
        bool emit=false;
        {
            std::lock_guard<std::mutex> lock(traceMutex);
            uint32& at=last[bot->GetGUIDLow()];
            if(!at || WorldTimer::getMSTimeDiff(at,now)>=1000){at=now;emit=true;}
        }
        if(emit)sLog.outError("[COVER-STOP-TRACE] ms=%u bot=%u spline=%u motion=%u canMove=%u cast=%u stack=%s",
            now,bot->GetGUIDLow(),bot->movespline->GetId(),uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()),
            uint32(CanMove()),uint32(bot->IsNonMeleeSpellCasted(false,false,true)),MaNGOS::FormatBacktrace().c_str());
    }
    if (bot->IsAlive() && !bot->IsBeingTeleported() && bot->movespline->IsFalling() &&
        bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FALL_MOTION_TYPE)
        return;
    if (bot->IsTaxiFlying())
        return;

    if (IsInVehicle())
        return;

    if (bot->IsBeingTeleportedFar())
        return;

    // The stop path must inspect the original jump/fall/swim state before it
    // decides whether a server-driven ground player can settle onto the floor.
    bot->InterruptMoving(true);

    if (bot->GetTransport())
        bot->m_movementInfo.SetMovementFlags(MOVEFLAG_ONTRANSPORT);
    else
    {
#ifndef MANGOSBOT_ZERO
        if (!bot->IsFlying())
#endif
        {
            // Stopping propulsion does not end swimming. Unit::Update owns the
            // actual shore transition, including its water-depth hysteresis.
            bool const swimming = bot->HasMovementFlag(MOVEFLAG_SWIMMING);
            bot->m_movementInfo.SetMovementFlags(bot->IsRooted() ? MOVEFLAG_ROOT : MOVEFLAG_NONE);
            if (swimming) bot->m_movementInfo.AddMovementFlag(MOVEFLAG_SWIMMING);
        }
    }

    MovementInfo mInfo = bot->m_movementInfo;
    float x, y, z;
    bot->GetPosition(x, y, z);
    float o = bot->GetPosition().o;
    mInfo.ChangePosition(x, y, z, o);
    WorldPacket data(MSG_MOVE_STOP);
#ifdef MANGOSBOT_TWO
    data << bot->GetObjectGuid().WriteAsPacked();
#endif
    data << mInfo;
    bot->GetSession()->HandleMovementOpcodes(data);

    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType())
    {
        bot->GetMotionMaster()->Clear(false, true);
        bot->GetMotionMaster()->MoveIdle();
    }
}

bool PlayerbotAI::IsInRealGuild()
{
    if (!bot->GetGuildId())
        return false;

    Guild* guild = sGuildMgr.GetGuildById(bot->GetGuildId());
    if (!guild)
        return false;

    uint32 leaderAccount = sObjectMgr.GetPlayerAccountIdByGUID(guild->GetLeaderGuid());
    if (!leaderAccount)
        return false;

    return !sPlayerbotAIConfig.IsInRandomAccountList(leaderAccount);
}

bool PlayerbotAI::HasPlayerRelation()
{
    if (HasRealPlayerMaster())
        return true;

    if (IsInRealGuild())
        return true;

    if (IsPlayerFriend())
        return true;

    if (!sRandomPlayerbotMgr.IsRandomBot(bot))
        return true;

    for (auto& p : sRandomPlayerbotMgr.GetPlayers())
    {
        if (p.second && p.second->GetSocial()->HasFriend(bot->GetObjectGuid()))
        {
            SetPlayerFriend(true);
            return true;
        }
    }

    return false;
}

void PlayerbotAI::QueueChatResponse(uint32 msgType, ObjectGuid guid1, ObjectGuid guid2, std::string message, std::string chanName, std::string name, bool noDelay)
{
    std::scoped_lock lock(chatRepliesMutex);
    chatReplies.push(ChatQueuedReply(msgType, guid1.GetCounter(), guid2.GetCounter(), message, chanName, name, time(0) + (noDelay ? 0 : urand(inCombat ? 15 : 10, inCombat ? 30 : 20))));
}

bool PlayerbotAI::PlayAttackEmote(float chanceMultiplier)
{
    if (!bot || !bot->IsInWorld() || !bot->IsInCombat()
        || HasStrategy("silent", BotState::BOT_STATE_NON_COMBAT)) return false;
    time_t const now = time(nullptr);
    auto* next = aiObjectContext->GetValue<time_t>("last emote", "combat voice");
    if (now < next->Get()) return false;
    Group* group = bot->GetGroup();
    uint32 const members = group ? std::max(1u, uint32(group->GetMembersCount())) : 1u;
    // The old division of the random multiplier INCREASED chatter with group
    // size and divided by zero for a one-member group. Scale probability down.
    float const chance = sPlayerbotAIConfig.attackEmoteChance
        / (float(members) * std::max(1.0f, chanceMultiplier));
    if (float(urand(0, 10000)) >= chance * 10000.0f) return false;
    next->Set(now + 60);
    std::vector<uint32> sounds = { TEXTEMOTE_OPENFIRE, 305, 307 };
    PlaySound(sounds[urand(0, sounds.size() - 1)]);
    return true;
}

void PlayerbotAI::QueuePacket(WorldPacket& pkt)
{
    std::unique_ptr<WorldPacket> packet(new WorldPacket(pkt.GetOpcode()));
    *packet = pkt;
    bot->GetSession()->QueuePacket(std::move(packet));
}

float PlayerbotAI::GetLevelFloat() const
{
    float level = bot->GetLevel();

    uint32 nextLevelXp = bot->GetUInt32Value(PLAYER_NEXT_LEVEL_XP);

    if (!nextLevelXp)
        return level;

    uint32 xp = bot->GetUInt32Value(PLAYER_XP);

    while (xp > nextLevelXp)
    {
        level++;
        xp -= nextLevelXp;

        nextLevelXp = sObjectMgr.GetXPForLevel(level);
    }

    level += float(xp) / float(nextLevelXp);

    return level;
}

bool PlayerbotAI::CanSpellClick(Player* bot, uint32 entry)
{
#ifdef MANGOSBOT_TWO
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(entry);

    if (clickPair.first != clickPair.second)
    {
        for (SpellClickInfoMap::const_iterator itr = clickPair.first; itr != clickPair.second; ++itr)
        {
            if (itr->second.questStart)
            {
                // not in expected required quest state
                if (!bot || ((!itr->second.questStartCanActive || !bot->IsActiveQuest(itr->second.questStart)) && !bot->GetQuestRewardStatus(itr->second.questStart)))
                    return false;
            }

            if (itr->second.questEnd)
            {
                // not in expected forbidden quest state
                if (!bot || bot->GetQuestRewardStatus(itr->second.questEnd))
                    return false;
            }

            return true;
        }
    }
#endif
    return false;
}

bool PlayerbotAI::CanSpellClick(ObjectGuid guid) const
{
#ifdef MANGOSBOT_TWO
    if (!guid.IsCreatureOrVehicle())
        return false;

    Creature* creature = GetAnyTypeCreature(guid);

    if (!creature)
        return CanSpellClick(bot, guid.GetEntry());

    // Check if there are spell click entries for this creature
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(guid.GetEntry());
    if (clickPair.first == clickPair.second)
        return false;

    // Check if any of the spell click entries fit the requirements for this bot
    for (SpellClickInfoMap::const_iterator itr = clickPair.first; itr != clickPair.second; ++itr)
    {
        if (itr->second.IsFitToRequirements(bot, creature))
        {
            return true;
        }
    }
#endif
    return false;
}

bool PlayerbotAI::HandleSpellClick(uint32 entry) 
{
#ifdef MANGOSBOT_TWO
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(entry);

    if (clickPair.first == clickPair.second)
        return false;

    Creature* creature = nullptr;

    AiObjectContext* context = aiObjectContext;
    std::list<ObjectGuid> guids = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
    for (auto& guid : guids)
    {
        if (!guid.IsCreatureOrVehicle())
            continue;

        if (guid.GetEntry() != entry)
            continue;

        return HandleSpellClick(guid);

        break;
    }  
#endif
    return false;
}

bool PlayerbotAI::HandleSpellClick(ObjectGuid guid)
{
#ifdef MANGOSBOT_TWO
    SpellClickInfoMapBounds clickPair = sObjectMgr.GetSpellClickInfoMapBounds(guid.GetEntry());

    if (clickPair.first == clickPair.second)
        return false;

    Creature* creature = nullptr;

    creature = GetAnyTypeCreature(guid);

    if (!creature)
        return false;

    for (SpellClickInfoMap::const_iterator itr = clickPair.first; itr != clickPair.second; ++itr)
    {
        if (itr->second.IsFitToRequirements(bot, creature))
        {
            if (sScriptDevAIMgr.OnNpcSpellClick(bot, creature, itr->second.spellId))
                return true;

            Unit* caster = (itr->second.castFlags & 0x1) ? (Unit*)bot : (Unit*)creature;
            Unit* target = (itr->second.castFlags & 0x2) ? (Unit*)bot : (Unit*)creature;

            if (itr->second.spellId)
            {
                caster->CastSpell(target, itr->second.spellId, TRIGGERED_OLD_TRIGGERED);
                return true;
            }
            else
                sLog.outError("WorldSession::HandleSpellClick: npc_spell_click with entry %u has 0 in spell_id. Not handled custom case?", creature->GetEntry());
        }
    }
#endif
    return false;
}
