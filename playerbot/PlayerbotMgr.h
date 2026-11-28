#ifndef _PLAYERBOTMGR_H
#define _PLAYERBOTMGR_H

#include "Common.h"
#include "PlayerbotAIBase.h"
#include "Entities/ObjectGuid.h"
#include "Database/DatabaseEnv.h"
#include "Globals/SharedDefines.h"
#include "PendingBotLogins.h"


class WorldPacket;
class Player;
class Unit;
class Object;
class Item;

typedef std::map<uint32, Player*> PlayerBotMap;
typedef std::map<std::string, std::set<std::string> > PlayerBotErrorMap;

class PlayerbotHolder : public PlayerbotAIBase
{
public:
    PlayerbotHolder();
    virtual ~PlayerbotHolder();

    void AddPlayerBot(uint32 guid, uint32 masterAccountId, uint64 loginOwner = 0);
    bool HasPendingBotLogin(uint32 guid) const { return m_pendingBotLogins->Contains(guid); }
    void CancelPlayerBotLogin(uint32 guid, uint64 loginOwner);
	void HandlePlayerBotLoginCallback(QueryResult * dummy, SqlQueryHolder * holder);

    void LogoutPlayerBot(uint32 guid, bool allowInstant = true, bool forDelete = false);
    void DisablePlayerBot(uint32 guid, bool logOutPlayer = true);
    Player* GetPlayerBot (uint32 guid) const;

    virtual void UpdateAIInternal(uint32 elapsed, bool minimal = false) override;
    void UpdateSessions(uint32 elapsed);

    void ForEachPlayerbot(std::function<void(Player*)> fct) const;

    void LogoutAllBots();
    void JoinChatChannels(Player* bot);
    void OnBotLogin(Player* bot);
    virtual void MovePlayerBot(uint32 guid, PlayerbotHolder* newHolder);

    std::list<std::string> HandlePlayerbotCommand(const std::string args, Player* master = NULL, AccountTypes security = SEC_PLAYER);
    std::string ProcessBotCommand(const std::string cmd, ObjectGuid guid, ObjectGuid masterguid, bool admin, uint32 masterAccountId, uint32 masterGuildId, const std::string param = "");
    uint32 GetAccountId(std::string name);
    std::string ListBots(Player* master, const std::string param);
    PlayerBotMap& GetAllBots() { return playerBots; }
    uint32 GetPlayerbotsAmount() const;

    static std::string GetCommandTexts(const std::string& command);
    static std::unordered_map<std::string, std::string> GetCommandTexts();

    void CreateBot(Player* master, const std::string param, std::list<std::string>& messages, ObjectGuid& guid);
    bool DeleteBot(ObjectGuid guid, bool allowInstant = true);
#ifdef GenerateBotTests
    void DepositTestResult(const std::string& testName, const std::string& result);
#endif

    std::list<std::string> HandleGroup(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleAutoAttack(Player* master, const std::string param, AccountTypes security);

    // [.bot 命令闸门 2026-10-17 站长口径] 非 GM 玩家的 bot 命令统一闸门（黑名单 / 白名单 / 目标归属 / 审计日志）。
    //   from == nullptr（控制台 CLI）或 security >= SEC_GAMEMASTER ⇒ 直接放行。
    //   否则：黑名单命中、或不在白名单、或目标 bot 不属于发令者（同队伍或同账号）⇒ 拒绝：
    //   给发令者一句中文 BOT_TEXT 提示，并写审计日志 sLog.outString("[BOTCMD] ...")。
    static bool IsBotCommandBlacklisted(const std::string& command);
    static bool IsBotCommandWhitelisted(const std::string& command);
    static bool CheckPlayerBotCommand(Player* from, AccountTypes security, const std::string& command,
                                      const std::string& targetName, ObjectGuid targetGuid);
protected:
    virtual void OnBotLoginInternal(Player * const bot) = 0;
    virtual void OnBotDeleted(uint32 botGuid, uint32 accountId);
    virtual uint32 GetOrCreateAccount(Player* master, std::string& error);
    void Cleanup();   
    // Quarantined bot recovery: snapshot the holder's own bots, then remove them from their
    // group/clear master and log them out outside any playerBots traversal (world thread only).
    void ReclaimQuarantinedBots();
private:
    typedef std::list<std::string> (PlayerbotHolder::*HolderCommandHandler)(Player* master, const std::string param, AccountTypes security);
    typedef std::string (PlayerbotHolder::*BotCommandHandler)(Player* bot, Player* master, const std::string param);

    ObjectGuid GetSpoofGuid() const { return m_spoofGuid; }

    virtual std::vector<std::string> GetBotErrors(std::string botName) { return {}; }
 

    std::list<std::string> HandleList(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleHelp(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleReload(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleTweak(Player* master, const std::string param, AccountTypes security);
    // [2026-10-18 站长口径] `.bot route on|off|reset` —— 副本自动开怪（DungeonRoute）运行时开关
    std::list<std::string> HandleRoute(Player* master, const std::string param, AccountTypes security);
    // [2026-10-20 站长口径] `.bot prio <0-5>` —— 手动指定"当前选中目标"的优先级（实时生效、落库）
    std::list<std::string> HandlePrio(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleIgnore(Player* master, const std::string param, AccountTypes security);
    // [仿真 2026-10-18] `.bot sim start/stop/status` —— 本地可控场景注入（见 playerbot/SimScenario.h）
    std::list<std::string> HandleSim(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleSelf(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleSpoof(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleParty(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleGuild(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleRaid(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleRaidLeader(Player* master, const std::string param, AccountTypes security);
    std::list<std::string> HandleCreate(Player* master, const std::string param, AccountTypes security);
#ifdef GenerateBotTests
    std::list<std::string> HandleRunTest(Player* master, const std::string param, AccountTypes security);

    struct PendingTest
    {
        std::string testName;
        std::string result;
        bool pending;
        bool completed;
        uint32 expectedBotSpawnCount = 1;
        uint8 retry = 0;
    };

    void UpdatePendingTests(uint32 elapsed);
    std::mutex testResultsMutex;
    std::vector<PendingTest> pendingTests;
    std::vector<PendingTest> testResults;
#endif

    std::string HandleBotAlways(Player* bot, Player* master, const std::string param);
    std::string HandleBotDebug(Player* bot, Player* master, const std::string param);
    std::string HandleBotC(Player* bot, Player* master, const std::string param);
    std::string HandleConsoleWhisper(Player* bot, Player* master, const std::string param);
    std::string HandleConsoleCmd(Player* bot, Player* master, const std::string param);
#ifdef GenerateBotTests
    std::string HandleBotTest(Player* bot, Player* master, const std::string param);
#endif
    std::string HandleBotDo(Player* bot, Player* master, const std::string param);
    std::string HandleBotRecord(Player* bot, Player* master, const std::string param);
    std::string HandleBotRead(Player* bot, Player* master, const std::string param);
    std::string HandleBotClear(Player* bot, Player* master, const std::string param);

    std::string HandleBotAddLogin(Player* bot, Player* master, const std::string param);
    std::string HandleBotRemoveLogout(Player* bot, Player* master, const std::string param);
    std::string HandleBotCreate(Player* bot, Player* master, const std::string param);
    std::string HandleBotDelete(Player* bot, Player* master, const std::string param);
    std::string HandleBotGear(Player* bot, Player* master, const std::string param);
    std::string HandleBotTrainLearn(Player* bot, Player* master, const std::string param);
    std::string HandleBotFoodDrink(Player* bot, Player* master, const std::string param);
    std::string HandleBotPotions(Player* bot, Player* master, const std::string param);
    std::string HandleBotConsumes(Player* bot, Player* master, const std::string param);
    std::string HandleBotReagents(Player* bot, Player* master, const std::string param);
    std::string HandleBotPrepare(Player* bot, Player* master, const std::string param);
    std::string HandleBotInit(Player* bot, Player* master, const std::string param);
    std::string HandleBotEnchants(Player* bot, Player* master, const std::string param);
    std::string HandleBotAmmo(Player* bot, Player* master, const std::string param);
    std::string HandleBotPet(Player* bot, Player* master, const std::string param);
    std::string HandleBotLevelUp(Player* bot, Player* master, const std::string param);
    std::string HandleBotRefresh(Player* bot, Player* master, const std::string param);
    std::string HandleBotRandom(Player* bot, Player* master, const std::string param);

    PlayerBotMap playerBots;
    std::map<std::string, HolderCommandHandler> m_holderHandlers;
    std::map<std::string, BotCommandHandler> m_botCommandHandlers;
    std::shared_ptr<playerbot::PendingBotLogins> m_pendingBotLogins = std::make_shared<playerbot::PendingBotLogins>();
    ObjectGuid m_spoofGuid;
};

class PlayerbotMgr : public PlayerbotHolder
{
public:
    PlayerbotMgr(Player* const master);
    virtual ~PlayerbotMgr() override;

    static bool HandlePlayerbotMgrCommand(ChatHandler* handler, char const* args);
    void HandleMasterIncomingPacket(const WorldPacket& packet);
    void HandleMasterOutgoingPacket(const WorldPacket& packet);
    void HandleCommand(uint32 type, const std::string& text, uint32 lang = LANG_UNIVERSAL, uint64 commandId = 0, uint32 commandPart = 0);
    void OnPlayerLogin(Player* player);
    void CancelLogout();

    virtual void UpdateAIInternal(uint32 elapsed, bool minimal = false) override;
    void TellError(std::string botName, std::string text);
    virtual std::vector<std::string> GetBotErrors(std::string botName) override;

    Player* GetMaster() const { return master; };

    void SaveToDB();

protected:
    virtual void OnBotLoginInternal(Player * const bot) override;
    void CheckTellErrors(uint32 elapsed);

private:
    Player* const master;
    PlayerBotErrorMap errors;
    time_t lastErrorTell;
};

#endif
