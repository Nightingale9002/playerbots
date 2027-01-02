#include "playerbot/playerbot.h"
#include "playerbot/SimScenario.h"
#include "playerbot/Refreshment.h"
#include "playerbot/SimMechanicProbe.h"
#include "playerbot/PvPLabNagrand.h"
#include "playerbot/AiFactory.h"
#include "playerbot/PlayerbotFactory.h"
#include "playerbot/Talentspec.h"   // premade 天赋（按专精固定一套）
#include "playerbot/DpsExempt.h"
#include "playerbot/strategy/DpsFsm.h"
#include "playerbot/strategy/actions/EquipAction.h"   // [2026-10-29] 假人场景 A/B：单只 bot 开关 DPS 状态机
#include "Groups/Group.h"
#include "playerbot/FixedGearLoadouts.h"
#include "playerbot/BotSpecialization.h"
#include "playerbot/BotRecruitment.h"   // [2026-11-06] 候选排除正在异步招募的 bot
#include "playerbot/PullHere.h"         // pullhere：为当前目标的战斗固定一个落点
#include "MotionGenerators/PathFinder.h"
#include "Combat/CombatLogRecorder.h"
#include "MotionGenerators/MoveMap.h"   // [2026-10-25] 击飞/掉出网格兜底：用导航网格判"人在不在图上"

#include <mutex>
#include <set>
#include <fstream>
#include <random>
#include <algorithm>
#include <functional>
#include <cmath>

using namespace ai;

// ---------------------------------------------------------------------------
// [仿真 2026-10-18 站长口径] 本地可控场景注入（多组并发；云端 SimMode=0 不生效）
//   设计/验收见 dev/SIM_SCENARIO_设计.md；日志前缀 `[SIM]`。
// ---------------------------------------------------------------------------

namespace simscenario
{
    namespace
    {
        struct Candidate
        {
            uint32 guid = 0;
            uint8 cls = 0;
            uint8 level = 0;
            uint8 race = 0;
            uint8 role = 0;   // [2026-10-21] 来自 ai_playerbot_bot_profile：1=tank 2=heal 3=dps（0=未知）
        };

        struct DummyRun
        {
            uint32 id = 0;
            std::string spec;
            uint32 cls = 0;
            std::string enable;     // 要打开的专精策略
            std::string disable1;   // 要关掉的竞争策略
            std::string disable2;
            uint32 targets = 1;
            uint32 durationMs = 120000;
            uint32 startMs = 0;
            uint32 guid = 0;
            uint32 mapId = 1;
            float x = 0.0f, y = 0.0f, z = 0.0f;
            float standDist = 3.0f;   // bot 相对假人的站位距离
            bool meleeSpec = false;   // 近战专精（决定 Attack(meleeAttack) 参数）
            uint32 pileOwner = 0;     // !=0：这一轮不自己召假人，共用这个 id 的假人堆
            float ringAngle = 0.0f;   // 共享堆时自己站的角度（一圈人围着打）
            uint8 bisPhase = 3;       // [2026-11-01] 分阶段 BIS 选档（0=100~115 / 1=115~125 / 2=125~138 / 3=138~151）
            bool centerPile = false;  // true = 假人就摆在 (x,y)（共享堆的堆主）
            bool sharedPile = false;  // true = 这一轮的木桩是全队共用的，收尾时谁都不许删
            // [2026-10-30] 一堆一个专精后，**堆主也要站到自己那堆外面**（远程 18 码），
            //   所以"堆心"和"bot 站位"必须分开存：(x,y,z) 一律是 bot 自己的站位，假人摆 pileX/Y/Z。
            float pileX = 0.0f, pileY = 0.0f, pileZ = 0.0f;
            bool pileSet = false;     // 堆心是否已确定（单组场景在第一次 Setup 时按"bot 东侧"算出）
            std::map<std::string, double> overrides;   // 本 bot 的参数覆盖（调优并发用）
            std::string armLabel;                      // 例如 "burst_hp=10" 或 "baseline"
            // [2026-11-01 站长口径·并行 A/B] 本臂独占的那堆木桩的**桩基名**（s_specKeys[*].key，
            //   例如同专精第二个臂会用 "fire"）：只用于日志归组，不影响打法。
            std::string pileTag;
            std::vector<std::pair<uint8, uint32>> bisPending;   // 静态 BIS：还没穿上的 (slot,item)
            std::map<uint32, int> bisRetry;                     // 每个 itemId 已重试次数
            bool probed3s = false;      // [2026-10-31] 开跑 3 秒的"是否已开打"探针只打一次
            bool lowHpDummy = false;                            // true = 低血木桩（用来验证斩杀这类"目标低血"技能）
            bool gearReady = true;                              // 装备流水是否已完成
            std::vector<ObjectGuid> dummies;
            bool reported = false;
            uint32 lastPulseMs = 0;
            uint32 lastAttackMs = 0;
            bool waitingLogin = false;
            bool setupDone = false;
            uint32 pinnedGuid = 0;      // 调优时要"同一只 bot 复测"，不能每轮换人
            uint8 tab = 0;              // 目标天赋树
            std::string premade;        // 目标 premade 天赋名（配置里那一套）
            bool respec = true;         // 开跑前按目标专精重天赋 + 换最好装备
            bool respecced = false;
            // 基线（用来算增量）
            uint64 dmg0 = 0, pet0 = 0, melee0 = 0, casts0 = 0;
            std::map<uint32, uint64> spells0;   // 施法分布也要取增量，否则 top 里是历史累计
            // [2026-10-31 站长口径] 分窗口瞬时 DPS：每 10 秒一条，用来画曲线。
            //   只看 120 秒总数会把"起手爆发 / 掉蓝段 / 空窗"平均掉，也容易被噪声带偏。
            uint32 lastWinMs = 0;
            uint64 lastWinDmg = 0;
            // [2026-11-01 站长口径] **治疗实测通道（heal_test=1，默认关）**。
            //   为什么需要：DPS 那套木桩没有伤害来源，治疗无从触发（治疗者会站着空转）。
            //   这里造一个"只对指定主坦"的周期伤害源（**不碰任何战斗逻辑**）：
            //   每 `heal_tick_ms` 直接扣主坦的血，速率 = `heal_dps` 点/秒 ⇒ 掉血速率可控、可复现。
            //   `heal_test=1` 出现在 armsfile 的臂参数里才打开，现有 DPS 测试完全不受影响。
            bool   healTest = false;
            uint32 healTankGuid = 0;        // 被治疗的主坦（第二个 bot）
            double healDps = 0.0;           // 主坦掉血速率（HP 点/秒；0 = 按 heal_pct 自动算）
            double healPct = 5.0;           // 自动口径：每秒扣 maxHp 的百分比
            uint32 healDmgAt = 0;           // 上一次扣血的毫秒时刻
            uint32 healDmgTotal = 0;        // 累计对主坦造成的伤害（诊断用）
            ObjectGuid healDummyGuid;       // 主坦的"真 target"木桩（只为让它常驻战斗状态）
            uint32 healTankLoginAt = 0;     // 主坦登录等待的起点（0 = 还没开始等）
            uint32 healFloorPct = 25;       // 主坦血量地板（%）：掉到这里就不再扣，避免打死主坦
            uint64 heal0 = 0;               // 基线：healer->botHealingDone
            uint32 healTankHp0 = 0;         // 主坦起始血量（报告用）
            bool   healInCombatDone = false;
            // [2026-11-01 站长口径] **坦克实测通道（tank_test=1，默认关）**。
            //   要解决的问题：DPS 那套木桩不会打人 ⇒ 坦克的仇恨/生存/嘲讽完全无从触发。
            //   做法 = 复用 heal_test 的那套"同一块平地 + 真组队 + 周期性场景钩子"通道，只换内容：
            //     ① 召唤 N 只**敌对会打人**的假人（默认 2 只），持续攻击主坦（= 本臂的 bot 自己）；
            //     ② 可选再起一只 DPS bot 抢仇恨（tank_test_dps=1）⇒ 嘲讽/加怪接管才有得测；
            //     ③ 每 10 秒一条断言日志：每只怪的 victim / 每只怪我的威胁 / 嘲讽次数 / 主坦血量/死亡。
            //   ⚠ 坦克 FSM 只消费不重造（DESIGN §14.3）：这里只造"敌人 + 竞争仇恨"，不碰拉怪路线/走位。
            bool   tankTest = false;
            uint32 tankAdds = 2;            // 召唤几只敌对假人（tank_test_adds）
            // 每只假人每次平砍的**名义**伤害（tank_test_dmg）。⚠ 核心会对造物伤害按等级/护甲折算：
            //   实测 1500 的名义值到手约 190 点/次（≈1/8，主坦护甲+等级减免+模板系数），
            //   所以默认 1400 ≈ 每只怪 ~85 点/秒、两只 ~175 点/秒 —— 45 秒能把满血主坦压到
            //   `tank_surv_floor`(35%) 附近 ⇒ Survival 通道真的会被触发，但打不死。
            double tankAddDmg = 1400.0;
            bool   tankDpsRival = false;    // 再起一只 DPS bot 抢仇恨（tank_test_dps）
            uint32 tankRivalGuid = 0;       // 抢仇恨的 DPS bot
            uint32 tankDeaths = 0;          // 主坦死亡次数（死后原地复活，整轮可跑满）
            uint32 tankDiagAt = 0;          // [TANK-TEST-DIAG] 10 秒节流
            bool   tankSetupDone = false;   // 假人/竞争 bot 是否已就位
            uint32 tankTauntBase = 0;       // 嘲讽次数的基线（按法术 id 计，两种 mode 都可比）
            // [2026-11-01 站长口径·防护骑] "把最后一只怪交给抢仇恨的 DPS" 是否已经做过：
            //   只做一次（之后每 tick 的"没 victim 就补咬主坦"不会把它抢回来 —— victim 活着就不碰）。
            //   为什么要做：主坦一开打就把每只怪都咬住，**Taunt/Pickup 两个状态永远进不去**
            //   （实测第 1/2 轮 `taunts=0 pickups=0`，而 victim 全程只有 tank）。防骑的
            //   `righteous defense` 还要求"被打的是友方玩家" ⇒ 必须真的让怪先咬 DPS。
            bool   tankRivalEngaged = false;
            // [2026-11-01 站长口径] A. **准备窗口**（臂参数 `prep_seconds`，默认 0 = 关）。
            //   为什么需要：图腾属于准备阶段（脱战插满四槽），而这条假人通道一 spawn 就接战
            //   ⇒ 图腾永远只能在战斗中补。这里开一个"开局先脱战"的窗口：
            //     prepMs      —— 窗口长度（0 = 保持现状，现有 DPS 测法一个字节不变）；
            //     prepUntilMs —— 窗口结束的绝对毫秒（0 = 不在窗口里）；到点后才重置基线、
            //                    开始正式计时（45/150 秒**不含**这几秒）。
            uint32 prepMs = 0;
            uint32 prepUntilMs = 0;
        };

        std::vector<DummyRun> s_dummies;
        uint32 s_dummySeq = 0;

        // GM 岛：平整、无怪、无地形坑，5 个假人围一圈也不会互相卡
        float const DUMMY_SPOT_X = 16222.3f;
        float const DUMMY_SPOT_Y = 16266.8f;
        float const DUMMY_SPOT_Z = 12.6f;
        // 一堆多目标时假人围成的半径（m）：第 0 个假人永远在堆心正东 PILE_DUMMY_R 处
        float const PILE_DUMMY_R = 2.0f;

        struct SpecKey
        {
            char const* key;
            uint32 cls;
            char const* enable;
            char const* disable1;
            char const* disable2;
            uint8 tab;          // 该职业的天赋树序号（talentTab.tabpage：0/1/2）
            char const* premade; // 配置里 AiPlayerbot.PremadeSpecName.<cls>.<n> 的**精确名字**
        };

        SpecKey const s_specKeys[] =
        {
            // mage: 0=奥 1=火 2=冰 | warrior: 0=武器 1=狂暴 2=防护 | rogue: 0=刺杀 1=战斗 2=敏锐
            { "fire",         CLASS_MAGE,    "fire",          "frost",         "arcane",       1, "pve dps fire" },
            { "frost",        CLASS_MAGE,    "frost",         "fire",          "arcane",       2, "pve dps frost" },
            { "arcane",       CLASS_MAGE,    "arcane",        "fire",          "frost",        0, "pve dps arcane" },
            { "arms",         CLASS_WARRIOR, "arms",          "fury",          "protection",   0, "pve arms" },
            { "fury",         CLASS_WARRIOR, "fury",          "arms",          "protection",   1, "pve fury" },
            { "combat",       CLASS_ROGUE,   "combat",        "assassination", "subtlety",     1, "pve dps combat" },
            { "assassination",CLASS_ROGUE,   "assassination", "combat",        "subtlety",     0, "pve assassination" },
            // hunter: 0=兽王 1=射击 2=生存 | warlock: 0=痛苦 1=恶魔 2=毁灭
            { "bm",           CLASS_HUNTER,  "beast mastery", "marksmanship",  "survival",     0, "pve dps bm" },
            { "marks",        CLASS_HUNTER,  "marksmanship",  "beast mastery", "survival",     1, "pve dps mm" },
            // [2026-11-01 站长口径] 猎人三系（兽王/射击/生存）**同一套循环**，so surv 也进表。
            //   premade 取 conf 里真实存在的那一行：`AiPlayerbot.PremadeSpecName.3.2 = pve survival`
            //   （没有 `pve dps surv` 这个条目；`pve dps surv (max agi)` 是 pvp 系，不用）。
            { "surv",         CLASS_HUNTER,  "survival",      "beast mastery", "marksmanship", 2, "pve survival" },
            { "affliction",   CLASS_WARLOCK, "affliction",    "demonology",    "destruction",  0, "pve dps affli" },
            { "destro",       CLASS_WARLOCK, "destruction",   "affliction",    "demonology",   2, "pve dps destro" },
            // shaman: 0=元素 1=增强 2=恢复 | druid: 0=平衡 1=野性 2=恢复
            { "enhance",      CLASS_SHAMAN,  "enhancement",   "elemental",     "restoration",  1, "pve dps enh" },
            { "elemental",    CLASS_SHAMAN,  "elemental",     "enhancement",   "restoration",  0, "pve dps elem" },
            { "feral",        CLASS_DRUID,   "feral",         "balance",       "restoration",  1, "pve dps feral cat" },
            { "balance",      CLASS_DRUID,   "balance",       "feral",         "restoration",  0, "pve dps balance" },
            // paladin: 0=神圣 1=防护 2=惩戒 | priest: 0=戒律 1=神圣 2=暗影
            { "ret",          CLASS_PALADIN, "retribution",   "protection",    "holy",         2, "pve dps ret" },
            { "shadow",       CLASS_PRIEST,  "shadow",        "discipline",    "holy",         2, "pve dps shadow" },
        };

        // [2026-10-31] 一堆一专精的场地表，与上面的 s_specKeys 一一对应。
        //   17 个专精 = 17 堆独立木桩，堆心两两最小间距 34.1 码（≥30 ⇒ AoE 不会跨堆）。
        //   `dummyall`（17 专精各一堆）与 `arms`（每批每专精一个臂，各自一堆）共用这张表。
        //   ⚠️ 改专精表时必须同步改这里，长度不一致会直接拒绝开跑。
        //   ⚠️ 场地只有 17 堆 ⇒ `arms` 一批里**每个专精只能有一个臂**（同专精两个臂没法都拿到场地）。
        struct SpecPileSpot
        {
            float x, y, z;          // 堆心：假人围在这个点 PILE_DUMMY_R 码一圈
            float standAngle;       // bot 站位方向（弧度）：从 0 号假人（堆心正东 PILE_DUMMY_R）量起
            float standZ;           // bot 站位处的实测地面高度（近战取 3 码点 / 远程取 18 码点）
        };

        // ⚠️ GM 岛（map 1, DUMMY_SPOT）是座小山：z≈12.6 的平地只有沿海一条窄带，
        //   **30 码见方的 17 堆场地放不下**（实测 5×4 / 4×5 网格最多只能到 19~20 码）。
        //   所以沿岛的下层台阶排一条 17 点蛇形环带，每堆 z 取地形实测值（运行期再用
        //   Map::GetHeight 校正一次）；已避开岛上的房子（chairs 那片 WMO）和 Spirit Healer。
        //   坐标/高度来自 ad.exe 的 .map 采样（2026-10-30）。
        SpecPileSpot const s_specPiles[] =
        {
            { 16346.0f, 16204.0f,  8.1f, 4.5815f,  6.1f },  // fire
            { 16348.0f, 16238.0f, 13.3f, 1.7890f, 11.6f },  // frost
            { 16320.0f, 16262.0f, 21.9f, 3.6652f, 23.6f },  // arcane
            { 16286.0f, 16270.0f, 18.6f, 4.6688f, 19.9f },  // arms
            { 16262.0f, 16296.0f, 14.2f, 3.5779f, 13.9f },  // fury
            { 16274.0f, 16328.0f, 13.5f, 0.0000f, 12.8f },  // combat
            { 16286.0f, 16360.0f, 27.8f, 1.2217f, 28.3f },  // assassination
            { 16242.0f, 16342.0f, 14.9f, 0.9163f, 16.8f },  // bm
            { 16210.0f, 16322.0f, 17.8f, 3.0543f, 17.6f },  // marks
            // surv：**与 marks 共用同一堆**（不是新坐标）。场地只有 17 个堆心、两两最小
            //   34.1 码，岛上的窄带塞不下第 18 个；三系循环已统一，dummyall 里再挂一个
            //   一模一样的臂没有信息量 ⇒ 见 dummyall 的"堆坐标重复就跳过"。单跑
            //   `.rndbot sim dummy surv` 不占堆（走 DUMMY_SPOT），照常能跑。
            { 16210.0f, 16322.0f, 17.8f, 3.0543f, 17.6f },  // surv(共享 marks 堆)
            { 16186.0f, 16294.0f, 13.8f, 1.8326f, 12.5f },  // affliction
            { 16222.0f, 16272.0f, 12.9f, 3.3161f, 12.9f },  // destro
            { 16210.0f, 16238.0f,  8.2f, 4.3633f,  7.5f },  // enhance
            { 16254.0f, 16254.0f, 21.1f, 3.8834f, 22.7f },  // elemental
            { 16272.0f, 16216.0f, 13.3f, 3.7961f, 14.2f },  // feral
            { 16310.0f, 16228.0f, 26.6f, 2.4871f, 25.0f },  // balance
            { 16302.0f, 16306.0f,  8.2f, 5.6287f,  8.3f },  // ret
            { 16188.0f, 16354.0f, 18.5f, 5.6723f, 20.3f },  // shadow
        };

        // [2026-11-01 站长口径] **治疗专精单独一张表**：治疗不需要木桩堆（`s_specPiles`），
        //   它要的是"一个稳定掉血的主坦" ⇒ 不能塞进 `s_specKeys`（那张表与 17 个堆心
        //   一一对应，`dummyall` 会按长度校验）。`FindSpecKey` 两张表都查。
        //   四治疗各一行（HealCore 四套配置，见 DpsFsm.cpp → HealCfgFor()）：
        //     holy  = 牧师·神圣（premade `pve heal holy`，tab=1）
        //     hpal  = 圣骑士·神圣（premade `pve holy`，tab=0）
        //     rsham = 萨满·恢复（premade `pve resto`，tab=2）
        //     rdruid= 德鲁伊·恢复（premade `pve resto`，tab=2）
        //   ⚠ key 必须**互不相同**：`Spec::Holy` / `Spec::Restoration` 在状态机那边是靠
        //     "职业 + 专精"这一对区分的，臂这边靠 key + cls（FindSpecKey 按 key 查 cls）。
        SpecKey const s_healSpecKeys[] =
        {
            { "holy",  CLASS_PRIEST,  "holy",        "discipline", "shadow",      1, "pve heal holy" },
            { "hpal",  CLASS_PALADIN, "holy",        "protection", "retribution", 0, "pve holy" },
            { "rsham", CLASS_SHAMAN,  "restoration", "elemental",  "enhancement", 2, "pve resto" },
            { "rdruid",CLASS_DRUID,   "restoration", "balance",    "feral",       2, "pve resto" },
        };

        // [2026-11-01 站长口径] **坦克专精单独一张表**（理由与治疗那张一样）：
        //   不塞进 `s_specKeys` —— 那张表与 17 个堆心一一对应，`dummyall` 按长度校验，
        //   而且坦克不需要"一堆木桩"，需要的是"会打人的敌人 + 仇恨竞争"。
        //   第一层：**防护战** + **熊德** + **[2026-11-01 站长口径] 防护骑（protpal）**。
        //   防骑与战/熊共用同一张坦克图，只换动作表（见 DpsFsm.cpp → TankKind::PaladinProt）。
        //   enable = 让 DetectSpec 认出来的策略名（德鲁伊用 "bear"，其 Spec 仍是 Feral，
        //   坦克/猫由**当前形态**区分；圣骑士用 "protection"，与惩戒骑的 "retribution" 互斥）；
        //   premade = 配置里的 `AiPlayerbot.PremadeSpecName.<cls>.<n>`。
        //   ⚠ protpal 的 premade 就是本服配置里**真实存在**的那一行：
        //     `AiPlayerbot.PremadeSpecName.2.2 = pve prot`
        //     （`AiPlayerbot.PremadeSpecLink.2.2.70 = -0530513350002152021551-05205` ⇒ 0/53/5，
        //      防护系 53 点，`holy shield` 与 41 点的 `avenger's shield` 都在里面）。
        //   找不到这个 premade 时的兜底见 `ApplyDummySetup()` 的 "protpal 强设防护天赋" 那一段。
        SpecKey const s_tankSpecKeys[] =
        {
            { "prot",    CLASS_WARRIOR, "protection", "arms",        "fury",   2, "pve prot" },
            { "bear",    CLASS_DRUID,   "bear",       "balance",     "restoration", 1, "pve dps feral tank" },
            { "protpal", CLASS_PALADIN, "protection", "retribution", "holy",   1, "pve prot" },
        };
        // [2026-11-01 站长口径] protpal 的**兜底天赋名**（别的服/别的 conf 里 premade 可能不叫
        //   "pve prot"）：先按这些名字精确找，再退到"名字里带 prot 的 pve 那一套"。
        //   本服 conf 里 2.2/2.3 都叫 "pve prot" ⇒ 第一项就命中，兜底永远用不上（但要有）。
        char const* const s_protpalFallbackPremades[] = { "pve prot", "pve tank", "pve prot (mit)" };

        bool IsTankSpecKey(std::string const& key)
        {
            for (auto const& k : s_tankSpecKeys)
                if (key == k.key)
                    return true;
            return false;
        }

        bool IsHealSpecKey(std::string const& key)
        {
            for (auto const& k : s_healSpecKeys)
                if (key == k.key)
                    return true;
            return false;
        }

        // [2026-11-01 站长口径·并行 A/B] 场地表的下标（-1 = 这个专精没有自己的堆，如治疗/坦克）。
        //   多臂分配木桩时用下标而不是指针：`arms` 会把同一专精的第二个臂放到**别的空闲堆**上，
        //   所以"臂 → 堆"必须是一张显式的分配表，不能再用"按专精查"。
        int PileSpotIndexForSpec(std::string const& key)
        {
            uint32 const n = uint32(sizeof(s_specKeys) / sizeof(s_specKeys[0]));
            uint32 const m = uint32(sizeof(s_specPiles) / sizeof(s_specPiles[0]));
            for (uint32 i = 0; i < n && i < m; ++i)
                if (key == s_specKeys[i].key)
                    return int(i);
            return -1;
        }

        SpecKey const* FindSpecKey(std::string const& key)
        {
            for (auto const& k : s_specKeys)
                if (key == k.key)
                    return &k;
            for (auto const& k : s_healSpecKeys)
                if (key == k.key)
                    return &k;
            for (auto const& k : s_tankSpecKeys)
                if (key == k.key)
                    return &k;
            return nullptr;
        }

        // 优先挑已经在线、等级 60+ 的同职业 bot（不用等登录）；没有就返回 0
        Player* FindOnlineBotOfClass(uint32 cls, std::set<uint32> const& used)
        {
            PlayerBotMap& bots = sRandomPlayerbotMgr.GetAllBots();
            for (auto const& kv : bots)
            {
                Player* p = kv.second;
                if (!p || !p->IsInWorld() || !p->IsAlive())
                    continue;
                if (p->getClass() != cls)
                    continue;
                if (p->GetLevel() < 60)
                    continue;
                if (used.count(p->GetGUIDLow()))
                    continue;
                if (!p->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(p) || p->GetPlayerbotAI()->HasRealPlayerMaster())
                    continue;
                return p;
            }
            return nullptr;
        }


        // 仿真改成强制开路线；stop 时恢复原值（-1 = 跟随配置）
        uint32 Now() { return WorldTimer::getMSTime(); }

        ObjectGuid GuidOf(uint32 low)
        {
            return ObjectGuid(HIGHGUID_PLAYER, low);
        }

        Player* FindPlayerAny(uint32 low)
        {
            return sObjectMgr.GetPlayer(GuidOf(low), false);
        }

        Player* FindPlayerInWorld(uint32 low)
        {
            Player* p = FindPlayerAny(low);
            return (p && p->IsInWorld()) ? p : nullptr;
        }

        bool IsAliveInWorld(Player* p)
        {
            return p && p->IsInWorld() && p->IsAlive();
        }

        std::string ClassName(uint8 cls)
        {
            switch (cls)
            {
                case CLASS_WARRIOR:      return "warrior";
                case CLASS_PALADIN:      return "paladin";
                case CLASS_HUNTER:       return "hunter";
                case CLASS_ROGUE:        return "rogue";
                case CLASS_PRIEST:       return "priest";
                case CLASS_SHAMAN:       return "shaman";
                case CLASS_MAGE:         return "mage";
                case CLASS_WARLOCK:      return "warlock";
                case CLASS_DRUID:        return "druid";
#ifdef MANGOSBOT_TWO
                case CLASS_DEATH_KNIGHT: return "deathknight";
#endif
                default:                 return "?";
            }
        }

        bool IsTankClass(uint8 cls)
        {
            return cls == CLASS_WARRIOR || cls == CLASS_PALADIN || cls == CLASS_DRUID
#ifdef MANGOSBOT_TWO
                || cls == CLASS_DEATH_KNIGHT
#endif
                ;
        }

        bool IsHealClass(uint8 cls)
        {
            return cls == CLASS_PRIEST || cls == CLASS_PALADIN || cls == CLASS_DRUID || cls == CLASS_SHAMAN;
        }

        // ---- 候选池 ----------------------------------------------------------
        // 口径：
        //   ① 必须是随机 bot 角色（ai_playerbot_random_bots，owner=0）——它们有随机器/装备；
        //   ② 轮换开着时还要排除轮换池里的（event='add'）：那些被 ProcessBot 管着，
        //      会随机传送/随机换策略，仿真期间会捣乱；轮换关着（RandomBotAutologin=0）时
        //      这些 bot 完全没人管 ⇒ 可以放心用（本地多组并发就靠这批补人）。
        //   ③ 排除已在队伍里的；④ 排除正在被别的 run 用的。
        // ---- bot 固定职责（DB 持久化） ---------------------------------------
        // [2026-10-21 站长口径] bot 的天赋/专精/职责是固定的，必须落库复用，
        //   不能在每次登录后"重新生成策略"再判断。表：character DB `ai_playerbot_bot_profile`。
        std::map<uint32, uint8>& ProfileRoles()
        {
            static std::map<uint32, uint8> roles;
            return roles;
        }

        bool& ProfileRolesLoaded()
        {
            static bool loaded = false;
            return loaded;
        }

        void LoadProfileRoles()
        {
            if (ProfileRolesLoaded())
                return;
            ProfileRolesLoaded() = true;
            std::unique_ptr<QueryResult> res(CharacterDatabase.Query(
                "SELECT guid, role FROM ai_playerbot_bot_profile"));
            if (!res)
                return;
            do
            {
                Field* f = res->Fetch();
                ProfileRoles()[f[0].GetUInt32()] = f[1].GetUInt8();
            } while (res->NextRow());
        }

        uint8 CachedRole(uint32 guid)
        {
            LoadProfileRoles();
            auto it = ProfileRoles().find(guid);
            return it == ProfileRoles().end() ? 0 : it->second;
        }

        // 从 character_spell（天赋=已学天赋法术）+ DBC 天赋表算出固定 spec_tab。
        uint8 SpecTabFromSpells(uint8 cls, uint8 level, std::set<uint32> const& spells)
        {
            std::map<uint32, int32> tabs;
            for (uint32 i = 0; i < 3; ++i)
                tabs[i] = 0;

            uint32 const classMask = 1u << (cls - 1);
            for (uint32 i = 0; i < sTalentStore.GetNumRows(); ++i)
            {
                TalentEntry const* talentInfo = sTalentStore.LookupEntry(i);
                if (!talentInfo)
                    continue;
                TalentTabEntry const* tabInfo = sTalentTabStore.LookupEntry(talentInfo->TalentTab);
                if (!tabInfo || (classMask & tabInfo->ClassMask) == 0)
                    continue;
                for (int rank = MAX_TALENT_RANK - 1; rank >= 0; --rank)
                {
                    uint32 spellid = talentInfo->RankID[rank];
                    if (spellid && spells.count(spellid))
                    {
                        tabs[tabInfo->tabpage] += rank + 1;
                        break;
                    }
                }
            }

            int32 const total = tabs[0] + tabs[1] + tabs[2];
            if (level >= 10 && total > 0)
            {
                uint8 best = 0;
                for (uint8 t = 1; t < 3; ++t)
                    if (tabs[t] > tabs[best])
                        best = t;
                return best;
            }

            switch (cls)
            {
                case CLASS_MAGE:    return 1;
                case CLASS_PALADIN: return 2;
                case CLASS_PRIEST:  return 1;
                case CLASS_WARRIOR: return 2;
                default:            return 0;
            }
        }

        // 一次性构建/刷新 bot 固定职责表（数据操作；之后仿真直接用 DB 里的角色）。
        std::string BuildBotProfiles()
        {
            std::unique_ptr<QueryResult> bots(CharacterDatabase.Query(
                "SELECT DISTINCT r.bot, c.class, c.level FROM ai_playerbot_random_bots r "
                "JOIN characters c ON c.guid = r.bot WHERE r.owner = 0"));
            if (!bots)
                return "profile: 没有随机 bot 数据";

            std::map<uint32, std::pair<uint8, uint8>> botInfo;   // guid -> (class, level)
            do
            {
                Field* f = bots->Fetch();
                botInfo[f[0].GetUInt32()] = std::make_pair(f[1].GetUInt8(), f[2].GetUInt8());
            } while (bots->NextRow());

            std::map<uint32, std::set<uint32>> botSpells;
            std::vector<uint32> guids;
            for (auto const& kv : botInfo)
                guids.push_back(kv.first);

            for (size_t base = 0; base < guids.size(); base += 400)
            {
                std::string in;
                for (size_t i = base; i < guids.size() && i < base + 400; ++i)
                {
                    if (!in.empty())
                        in += ",";
                    in += std::to_string(guids[i]);
                }
                std::unique_ptr<QueryResult> res(CharacterDatabase.PQuery(
                    "SELECT guid, spell FROM character_spell WHERE guid IN (%s)", in.c_str()));
                if (!res)
                    continue;
                do
                {
                    Field* f = res->Fetch();
                    botSpells[f[0].GetUInt32()].insert(f[1].GetUInt32());
                } while (res->NextRow());
            }

            uint32 written = 0, tanks = 0, heals = 0;
            std::string values;
            auto flush = [&]()
            {
                if (values.empty())
                    return;
                CharacterDatabase.PExecute(
                    "INSERT INTO ai_playerbot_bot_profile(guid, cls, spec_tab, role) VALUES %s "
                    "ON DUPLICATE KEY UPDATE cls=VALUES(cls), spec_tab=VALUES(spec_tab), role=VALUES(role)",
                    values.c_str());
                values.clear();
            };

            for (auto const& kv : botInfo)
            {
                uint32 const guid = kv.first;
                uint8 const cls = kv.second.first;
                uint8 const level = kv.second.second;
                auto spellIt = botSpells.find(guid);
                std::set<uint32> empty;
                std::set<uint32> const& spells = (spellIt == botSpells.end()) ? empty : spellIt->second;

                uint8 const tab = SpecTabFromSpells(cls, level, spells);
                BotRoles const roles = AiFactory::GetPlayerRoles(cls, tab);
                uint8 role = 3;
                if (roles & BOT_ROLE_TANK) role = 1;
                else if (roles & BOT_ROLE_HEALER) role = 2;
                if (role == 1) ++tanks;
                if (role == 2) ++heals;

                if (!values.empty())
                    values += ",";
                values += "(" + std::to_string(guid) + "," + std::to_string(cls) + "," +
                    std::to_string(tab) + "," + std::to_string(role) + ")";
                ++written;
                if (values.size() > 30000)
                    flush();
            }
            flush();

            // 刷新内存缓存
            ProfileRoles().clear();
            ProfileRolesLoaded() = false;
            LoadProfileRoles();

            return "profile: 写入/刷新 " + std::to_string(written) + " 个 bot（tank=" +
                   std::to_string(tanks) + " heal=" + std::to_string(heals) + " dps=" +
                   std::to_string(written - tanks - heals) + "）";
        }

        std::vector<Candidate> LoadCandidates(uint32 minLevel, std::vector<uint32> const& excluded)
        {
            std::vector<Candidate> out;
            LoadProfileRoles();   // [2026-10-21] 候选带固定职责（DB）

            std::string sql =
                "SELECT c.guid, c.class, c.level, c.race FROM characters c "
                "WHERE c.level >= '%u' "
                "AND EXISTS (SELECT 1 FROM ai_playerbot_random_bots r WHERE r.bot = c.guid AND r.owner = 0) "
                // [2026-11-06] 专精恢复失败被隔离的 bot 不进仿真池（隔离没有过期时间）。
                "AND NOT EXISTS (SELECT 1 FROM ai_playerbot_random_bots q WHERE q.bot = c.guid AND q.owner = 0 AND q.event = 'specQuarantine' AND q.`value` <> 0) ";

            if (sPlayerbotAIConfig.randomBotAutologin)
                sql += "AND NOT EXISTS (SELECT 1 FROM ai_playerbot_random_bots a WHERE a.bot = c.guid AND a.event = 'add') ";

            sql += "AND NOT EXISTS (SELECT 1 FROM group_member m WHERE m.memberGuid = c.guid) "
                   "ORDER BY c.class ASC, c.guid ASC";

            std::unique_ptr<QueryResult> res(CharacterDatabase.PQuery(sql.c_str(), minLevel));

            if (!res)
                return out;

            do
            {
                Field* fields = res->Fetch();
                Candidate c;
                c.guid = fields[0].GetUInt32();
                c.cls = fields[1].GetUInt8();
                c.level = fields[2].GetUInt8();
                c.race = fields[3].GetUInt8();
                c.role = CachedRole(c.guid);

                if (!c.guid || !c.level)
                    continue;
                if (std::find(excluded.begin(), excluded.end(), c.guid) != excluded.end())
                    continue;
                if (FindPlayerAny(c.guid))       // 已经在线（别的用途），不抢
                    continue;
                // [2026-11-06] 正被中文招募异步占用的 guid 不能再进仿真候选（尚未 Add 也拦）。
                if (playerbot::IsBotRecruitmentReserved(c.guid))
                    continue;
                // [2026-11-06] 隔离标记可能刚写入 world-thread 缓存、异步 DB 行尚未落盘：
                //   这里只查本进程事件缓存（零 SQL、O(1)），不按候选数量发查询。
                if (sRandomPlayerbotMgr.IsSpecQuarantinedCached(c.guid))
                    continue;
                // [2026-10-18] 账号缺失的角色不能选（否则登录阶段报"拿不到账号"整组失败）
                uint32 const accountId = sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(c.guid));
                if (!accountId || !sPlayerbotAIConfig.IsInRandomAccountList(accountId))
                    continue;

                out.push_back(c);
            } while (res->NextRow());

            return out;
        }

        // 一组 1 真坦 + 1 真奶 + 其余 DPS；同阵营（TeamForRace）。
        //   [2026-10-18 实验种子] seed != 0 时用 mt19937 洗牌：**同 seed 同名单**，不同 attempt 阵容不同。
        // ---- [2026-10-18] bot 制备：把 RNDBOT 账号上的 1 级空壳升到 70 级 + 天赋/装备，并登记为随机 bot ----
        struct PrepareState
        {
            bool active = false;
            uint32 startedAt = 0;
            uint32 nextTryAt = 0;
            std::vector<uint32> guids;
            size_t done = 0;
            // [2026-11-02 站长口径] prepare 之后**不下线**：留着在线，随后 start 就能立刻组队。
            //   否则 prepare 是"登录→制备→下线"，开图时还要再逐个登录（实测 150 秒窗口
            //   只凑出 21 组 / 105 bot，登录速度成了并发的真正瓶颈）。
            bool keepOnline = false;
        };
        PrepareState s_prepare;

        void StartPrepare(uint32 count, std::list<std::string>& messages)
        {
            if (s_prepare.active)
            {
                messages.push_back("制备已在进行中");
                return;
            }

            std::string accounts;
            {
                std::unique_ptr<QueryResult> acc(LoginDatabase.PQuery(
                    "SELECT id FROM account WHERE username LIKE 'RNDBOT%%' ORDER BY id"));
                if (acc)
                {
                    do
                    {
                        if (!accounts.empty())
                            accounts += ",";
                        accounts += std::to_string(acc->Fetch()[0].GetUInt32());
                    } while (acc->NextRow());
                }
            }
            if (accounts.empty())
            {
                messages.push_back("没有 RNDBOT 账号，无法制备");
                return;
            }

            std::vector<uint32> guids;
            std::unique_ptr<QueryResult> res(CharacterDatabase.PQuery(
                "SELECT c.guid FROM characters c WHERE c.account IN (%s) AND c.level < 70 "
                "AND NOT EXISTS (SELECT 1 FROM ai_playerbot_random_bots r WHERE r.bot = c.guid AND r.owner = 0) "
                "ORDER BY c.guid LIMIT %u", accounts.c_str(), count));
            if (res)
            {
                do { guids.push_back(res->Fetch()[0].GetUInt32()); } while (res->NextRow());
            }
            if (guids.empty())
            {
                messages.push_back("没有可制备的 1 级空壳角色了");
                return;
            }

            s_prepare = PrepareState();
            s_prepare.active = true;
            s_prepare.startedAt = Now();
            s_prepare.guids = guids;
            sLog.outError("[SIM] prepare start count=%u", (uint32)guids.size());
            messages.push_back("开始制备 " + std::to_string(guids.size()) + " 个 bot（登录→Randomize(70)→登记→下线）");
        }

        void TickPrepare()
        {
            if (!s_prepare.active)
                return;

            uint32 const now = Now();
            bool requestLogin = (now >= s_prepare.nextTryAt);
            if (requestLogin)
                s_prepare.nextTryAt = now ? now + 15000 : 1;

            for (uint32 guid : s_prepare.guids)
            {
                Player* bot = FindPlayerInWorld(guid);
                if (!bot)
                {
                    if (requestLogin)
                        sRandomPlayerbotMgr.AddPlayerBot(guid, sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(guid)));
                    continue;
                }

                if (!bot->GetPlayerbotAI())
                    continue;

                PlayerbotFactory factory(bot, 70);
                factory.Randomize(false, false);
                bot->SaveToDB();   // [站长 2026-10-20] prepare 必须落库，否则 70 级只在内存

                CharacterDatabase.PExecute(
                    "INSERT INTO ai_playerbot_random_bots (owner,bot,time,validIn,event,value) "
                    "VALUES (0,'%u',UNIX_TIMESTAMP(),0,'prepared',1)", guid);

                sLog.outError("[SIM] prepare ok guid=%u %s lv=%u cls=%u", guid, bot->GetName(),
                    bot->GetLevel(), (uint32)bot->getClass());

                if (!s_prepare.keepOnline)
                    sRandomPlayerbotMgr.LogoutPlayerBot(guid);
                ++s_prepare.done;
            }

            if (s_prepare.done >= s_prepare.guids.size() || now - s_prepare.startedAt > 900000)
            {
                sLog.outError("[SIM] prepare finish %u/%u", (uint32)s_prepare.done, (uint32)s_prepare.guids.size());
                s_prepare.active = false;
            }
        }

        // ---- 收尾 ------------------------------------------------------------
        void ResetDummyVitals(DummyRun& d, Player* bot)
        {
            if (!bot || !bot->IsInWorld())
                return;

            bot->SetHealthPercent(100.0f);
            if (uint32 const maxMana = bot->GetMaxPower(POWER_MANA))
                bot->SetPower(POWER_MANA, maxMana);
            // [2026-11-01 站长口径] 能量开局必须满（盗贼 / 猫德）：能量本来就自然回满，
            //   给 0 只会让开场白等几秒 —— 那是测量误差，不是这个专精的输出能力。
            //   注意：本核心给**所有职业**都建了能量条（法师读出来也是 100），但只有
            //   盗贼/猫德会消耗它，所以这一行对其余职业没有实际行为影响。
            if (uint32 const maxEnergy = bot->GetMaxPower(POWER_ENERGY))
                bot->SetPower(POWER_ENERGY, maxEnergy);
            if (d.cls == CLASS_WARRIOR)
                bot->SetPower(POWER_RAGE, 0);

            // 有害光环：先收集 spellId 再删 —— `RemoveAurasDueToSpell` 会改 `m_spellAuraHolders`，
            //   边遍历边删是未定义行为（迭代器失效）。
            std::vector<uint32> harmful;
            for (auto const& kv : bot->GetSpellAuraHolderMap())
            {
                SpellAuraHolder* holder = kv.second;
                if (!holder || holder->IsPassive() || holder->IsPositive())
                    continue;
                harmful.push_back(kv.first);
            }
            for (uint32 id : harmful)
                bot->RemoveAurasDueToSpell(id);

            uint32 gearSig = 2166136261u;
            uint32 gearSlots = 0;
            for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
            {
                Item* it = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
                uint32 entry = it ? it->GetEntry() : 0;
                if (entry)
                    ++gearSlots;
                gearSig = (gearSig ^ entry) * 16777619u;
            }
            sLog.outError("[DUMMY] %s 已重置 血=100 蓝=%u 能量=%u 怒=%u 装备=%u件 sig=%08x",
                bot->GetName(), bot->GetPower(POWER_MANA), bot->GetPower(POWER_ENERGY),
                bot->GetPower(POWER_RAGE), gearSlots, gearSig);
        }

        // ---- 训练假人场景 ----------------------------------------------------
        // 把 bot 摆到测试点并强开专精策略（登录后调用一次）
        void ApplyDummySetup(DummyRun& d, Player* bot)
        {
            d.setupDone = true;

            // [2026-10-29 站长口径] "毕业装 bot 也只有 500 dps" 的根因之一：随机 bot 的天赋树是随机的、
            //   装备也是旧的（StaticBots=1 不会自己换）。这里按目标专精**重天赋 + 换最好装备**，
            //   否则测的既不是毕业装、也不是这个专精的循环上限。
            // [2026-10-31 根因] 原来用 `set<"guid:premade">` 记"已准备过"：同一个 bot 被**别的专精**用过之后
            //   （那次会 resetTalents 换成另一个专精的天赋），再回到本专精时缓存命中 ⇒ **不重新套用天赋**
            //   ⇒ 它带着上一个专精的天赋跑测（实测 feral 用 guid 9 只有 94 dps，用一直是 feral 的 guid 95 是 568~670；
            //     全日志只有 17 次"天赋已套用"、0 次"没找到 premade"，正是被缓存跳过的证据）。
            //   改成按 guid 记录**当前已套用的天赋名**，只要目标天赋与当前不同就重新套用。
            static std::map<uint32, std::string> s_preparedSpec;
            bool const needRespec = (s_preparedSpec.find(d.guid) == s_preparedSpec.end()
                || s_preparedSpec[d.guid] != d.premade);
            if (d.respec && !d.respecced && needRespec)
            {
                d.respecced = true;
                s_preparedSpec[d.guid] = d.premade;
                if (bot->GetLevel() >= 70)
                {
                    // Use the production transaction: talent tree, persistent profile,
                    // gear and role strategies must describe the same specialization.
                    auto const* profile = playerbot::FindBotSpecialization(d.spec);
                    std::string specError;
                    if (!profile || profile->classId != d.cls ||
                        !playerbot::ApplyBotSpecialization(bot, *profile, specError))
                    {
                        sLog.outError("[DUMMY] id=%u spec=%s production specialization failed: %s",
                            d.id, d.spec.c_str(), specError.c_str());
                        d.gearReady = false;
                        d.setupDone = false;
                        d.respecced = false;
                        s_preparedSpec.erase(d.guid);
                        return;
                    }
                    sLog.outError("[DUMMY] id=%u spec=%s production specialization ready", d.id, d.spec.c_str());

                    // 装备：`EquipGearBest` 的品质是按等级段 urand 出来的 ⇒ 会摇到很差的组合
                    //   （实测火法 sp 只有 669、野性德 ap 3360 但没智力）。这里给一个**属性下限**，
                    //   不达标就重摇几次（最多 5 次），把"毕业装"这个前提做扎实。
                    bool const caster = (d.cls == CLASS_MAGE || d.cls == CLASS_WARLOCK
                        || d.cls == CLASS_PRIEST
                        || (d.cls == CLASS_DRUID && d.spec == "balance")
                        || (d.cls == CLASS_SHAMAN && d.spec == "elemental")
                        || (d.cls == CLASS_PALADIN && d.spec == "holy")
                        // [2026-11-01 站长口径] 四个治疗臂都算"法系"：拿法伤/治疗装 + 法力药水
                        || IsHealSpecKey(d.spec));
                    // [2026-10-29 站长口径] 装备要"从数据库里挑 **GS 最高、且满足命中要求** 的那套"。
                    //   做法：`EquipGearBest()` 本来就是从 item_template 按专精挑装（唯一随机的是品质），
                    //   所以把它当**候选生成器**：反复重摇，只在"命中达到该专精上限"的候选里保留 GS 最高的那套；
                    //   并记住该专精的历史最好档位，让后续同专精 bot 一起收敛到同一档。
                    static std::map<std::string, double> s_bestGearScore;
                    std::string const gearKey = std::to_string(d.cls) + ":" + d.premade;

                    // 命中上限（TBC 对 boss，rating）：法术 202、近战/远程特殊攻击 142
                    uint32 const hitRating = caster
                        ? bot->GetUInt32Value(PLAYER_FIELD_COMBAT_RATING_1 + CR_HIT_SPELL)
                        : bot->GetUInt32Value(PLAYER_FIELD_COMBAT_RATING_1 + CR_HIT_MELEE);
                    uint32 const hitTarget = caster ? 202 : 142;

                    // Same production transaction and map phase; no destructive SIM-only gear policy.
                    d.bisPending.clear();
                    std::string gearError;
                    playerbot::UpdateFixedBotGear(bot,gearError);
                    d.gearReady = gearError.empty();
                    if (!d.gearReady)
                        sLog.outError("[DUMMY] id=%u fixed gear deferred: %s",d.id,gearError.c_str());

                    PlayerbotFactory factory(bot, 70);
                    // [2026-10-30 实证] 随机 bot 的法术表缺训练师技能：guid 92(武器战) 有 12294/1680 却**没有 5308(斩杀)**，
                    //   guid 98(狂暴战) 连 2458(狂暴姿态) 都没有 ⇒ 状态机里写了也放不出来。
                    //   InitSpells() = 15 轮 InitAvailableSpells()，把本职业本等级该会的训练师技能补齐。
                    factory.InitSpells();
                    // [2026-10-30] InitSpells 仍可能漏掉关键输出技能（实测武器战依旧没有 5308 斩杀）。
                    //   这里对"核心输出白名单"直接补学兜底（学会了但职业用不了也无害）。
                    {
                        static uint32 const keySpells[] = {
                            5308,   // Execute
                            1680,   // Whirlwind
                            12294,  // Mortal Strike
                            23881,  // Bloodthirst
                            35395,  // Crusader Strike
                            20271,  // Judgement
                            6774,   // Slice and Dice
                            32645,  // Envenom
                            26865,  // Eviscerate
                            33876,  // Mangle (cat)
                            24248,  // Ferocious Bite
                            27008,  // Rip
                            9846,   // Tiger Fury
                            27019,  // Steady Shot
                            27021,  // Multi-Shot
                            14325,  // Hunters Mark
                            30451,  // Arcane Blast
                            11129,  // Combustion
                            12472,  // Icy Veins
                            17962,  // Conflagrate
                            17364,  // Stormstrike
                            25454,  // Earth Shock
                            // [2026-11-01 站长口径] **治疗技能（神圣牧）必须把各 rank 都教会**：
                            //   "治疗术降级"就是按缺口挑**低级**强效治疗术，`SpellIdAtRank()` 要能在
                            //   法术链上往回走、并且 `HasSpell()` 为真才放得出来。实测这个 bot 只学了
                            //   Greater Heal rank1(2060) ⇒ 每一手都是同一档，降级根本无从验证。
                            //   按 SpellFamilyName 过滤（见下面），对别的职业没有任何影响。
                            2060, 10963, 10964, 10965, 25210, 25314, 25213,        // Greater Heal 1..7
                            2061, 9472, 9473, 9474, 10915, 10916, 10917, 25233, 25235,   // Flash Heal
                            139, 6074, 6075, 6076, 6077, 10927, 10928, 10929, 25315, 25221, // Renew
                            17, 592, 600, 3747, 6065, 6066, 10898, 10899, 10900, 10901, 25217, 25218, // Power Word: Shield
                            596, 996, 10960, 10961, 25308, 25316,                  // Prayer of Healing
                            34861, 34863, 34864, 34865, 34866,                      // Circle of Healing
                            32546,                                                  // Binding Heal
                            527, 988, 15090,                                        // Dispel Magic
                            528, 2870, 28133,                                       // Cure Disease
                            588, 602, 1006, 7128, 10951, 10952, 25431,              // Inner Fire
                            1243, 1244, 1245, 2791, 10937, 10938,                   // Power Word: Fortitude
                            33206,                                                  // Pain Suppression
                            // [2026-11-01 站长口径] **另外三个治疗同理**：配置表里"按缺口降级"、
                            //   "低等级技能"（4 级圣光术续光之优雅、1 级治疗波叠治疗之道、
                            //   6 级愈合填充）都要**低 rank 真的在法术书里**才放得出来
                            //   （`SpellIdAtRank()` 走法术链，`Ready()` 还要 `HasSpell()`）。
                            //   同样按 SpellFamilyName 过滤 ⇒ 对别的职业没有任何影响。
                            635, 639, 647, 1026, 1042, 3472, 10328, 10329, 25292, 27135, 27136, // Holy Light 1..11
                            19750, 19939, 19940, 19941, 19942, 19943, 27137,      // Flash of Light 1..7
                            20473, 20929, 20930, 27174, 33072,                     // Holy Shock 1..5
                            4987,                                                   // Cleanse
                            465, 10290, 643, 10291, 1032, 10292, 10293, 27149,     // Devotion Aura 1..8
                            19742, 19850, 19852, 19853, 19854, 25290, 27142,       // Blessing of Wisdom 1..7
                            // 恢复萨（Shaman family 11）
                            331, 332, 547, 913, 939, 959, 8005, 10395, 10396, 25357, 25391, 25396, // Healing Wave 1..12
                            8004, 8008, 8010, 10466, 10467, 10468, 25420,         // Lesser Healing Wave 1..7
                            1064, 10622, 10623, 25422, 25423,                      // Chain Heal 1..5
                            974, 32593, 32594,                                     // Earth Shield 1..3
                            24398, 33736,                                          // Water Shield 1..2
                            29206, 29205, 29202,                                   // Healing Way 1..3
                            526, 8946,                                             // Cure Poison
                            5394, 6375, 6377, 10462, 10463, 25567,                 // Healing Stream Totem
                            5675, 10495, 10496, 10497, 25570,                      // Mana Spring Totem
                            8071, 8154, 8155, 10406, 10407, 10408, 25508, 25509,   // Stoneskin Totem
                            8075, 8160, 8161, 10442, 25361, 25528,                 // Strength of Earth Totem
                            8835, 10627, 25359,                                    // Grace of Air Totem
                            2895,                                                  // Wrath of Air Totem
                            30706,                                                 // Totem of Wrath
                            // 恢复德（Druid family 7）
                            33763,                                                 // Lifebloom
                            774, 1058, 1430, 2090, 2091, 3627, 8910, 9839, 9840, 9841, 25299, 26981, 26982, // Rejuvenation
                            8936, 8938, 8939, 8940, 8941, 9750, 9856, 9857, 9858, 26980,          // Regrowth
                            5185, 5186, 5187, 5188, 5189, 6778, 8903, 9758, 9888, 9889, 25297, 26978, 26979, // Healing Touch
                            18562,                                                 // Swiftmend
                            17116,                                                 // Nature's Swiftness
                            740, 8918, 9862, 9863, 26983,                          // Tranquility
                            29166,                                                 // Innervate
                            33891,                                                 // Tree of Life Form
                            2893, 14253,                                           // Abolish Poison
                            1126, 5232, 6756, 5234, 8907, 9884, 9885, 26990,       // Mark of the Wild
                        };
                        // [2026-10-30 站长口径] **法术书是唯一来源**：只允许教"本职业法术族 + 通用"的技能。
                        //   之前这段不分类别地给每只 bot 塞了 22 个技能，导致：
                        //   战士的候选里出现 Mangle/Arcane Blast、术士的候选里出现 Slice and Dice…
                        //   （覆盖率日志 [DPSCOVER] 实测暴露）。现在按 SpellFamilyName 过滤。
                        uint32 const myFamily =
                            (bot->getClass() == CLASS_MAGE)    ? 3  :
                            (bot->getClass() == CLASS_WARRIOR) ? 4  :
                            (bot->getClass() == CLASS_WARLOCK) ? 5  :
                            (bot->getClass() == CLASS_PRIEST)  ? 6  :
                            (bot->getClass() == CLASS_DRUID)   ? 7  :
                            (bot->getClass() == CLASS_ROGUE)   ? 8  :
                            (bot->getClass() == CLASS_HUNTER)  ? 9  :
                            (bot->getClass() == CLASS_PALADIN) ? 10 :
                            (bot->getClass() == CLASS_SHAMAN)  ? 11 : 0;
                        for (uint32 sp : keySpells)
                        {
                            if (bot->HasSpell(sp))
                                continue;
                            SpellEntry const* kse = sSpellTemplate.LookupEntry<SpellEntry>(sp);
                            if (!kse)
                                continue;
                            if (kse->SpellFamilyName != 0 && kse->SpellFamilyName != myFamily)
                                continue;      // 不是本职业技能，绝不补学
                            bot->learnSpell(sp, false);
                        }
                    }
                    uint32 const fixedScore = bot->GetPlayerbotAI()->GetGearScoreLite(bot);
                    uint32 const fixedLevel = bot->GetPlayerbotAI()->GetEquippedAverageItemLevel(bot);
                    uint32 const fixedHit = bot->GetUInt32Value(PLAYER_FIELD_COMBAT_RATING_1 +
                        (caster ? CR_HIT_SPELL : CR_HIT_MELEE));
                    sLog.outError("[DUMMY] id=%u spec=%s fixed GS=%u ilvl=%u hit=%u/%u ready=%u",
                        d.id,d.spec.c_str(),fixedScore,fixedLevel,fixedHit,hitTarget,uint32(d.gearReady));
                    // [2026-10-29 站长口径] 猎人要有**合适的弹药**：没有弹药/弹药类型不对时
                    //   自动射击与稳固射击全部失败 ⇒ 整场站着不动（实测 40 秒只有 1 次施法）。
                    if (d.cls == CLASS_HUNTER)
                    {
                        Item* ranged = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
                        uint8 const sub = (ranged && ranged->GetProto()) ? ranged->GetProto()->SubClass : 0;
                        uint32 const ammoId = (sub == ITEM_SUBCLASS_WEAPON_GUN) ? 31735 /*Timeless Shell*/
                                                                              : 31737 /*Timeless Arrow*/;
                        bot->StoreNewItemInBestSlots(ammoId, 1000);
                        bot->SetUInt32Value(PLAYER_AMMO_ID, ammoId);
                        sLog.outError("[DUMMY] id=%u spec=%s 已发弹药 id=%u（远程武器子类=%u，持有=%u）",
                            d.id, d.spec.c_str(), ammoId, (uint32)sub, bot->GetItemCount(ammoId));
                    }

                    if (caster)
                    {
                        bot->StoreNewItemInBestSlots(22832, 20);   // 超级法力药水 x20
                        sLog.outError("[DUMMY] id=%u spec=%s 已发法力药水 x20", d.id, d.spec.c_str());
                    }
                    // [2026-11-01 站长口径] B. **猫德主动回蓝**的测试前提：法力药水得在背包里
                    //   （`UseManaPotion()` 只扫背包，没药水就喝不到）。野性德被上面的 `caster`
                    //   排除（那里的口径同时决定命中/装备，不能动），这里单独发 20 瓶；
                    //   本臂把 `mana_potion_pct` 显式设成 0（旧行为对照）时**不发**。
                    if (d.cls == CLASS_DRUID && d.spec == "feral")
                    {
                        auto const ppit = d.overrides.find("mana_potion_pct");
                        double const pct = (ppit != d.overrides.end()) ? ppit->second : 40.0;
                        if (pct > 0.0)
                        {
                            bot->StoreNewItemInBestSlots(22832, 20);   // 超级法力药水 x20
                            sLog.outError("[DUMMY] id=%u spec=%s 已发法力药水 x20（猫德回蓝通道）",
                                d.id, d.spec.c_str());
                        }
                    }
                    sLog.outError("[DUMMY] id=%u spec=%s 当前装备：sp=%d ap=%d（GS %.0f）",
                        d.id, d.spec.c_str(),
                        int(bot->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FIRE)),
                        int(bot->GetTotalAttackPowerValue(BASE_ATTACK)), double(fixedScore));
                }
            }
            // 近战要贴脸、远程要离 18 码（猎人有 8 码死角），否则状态机整场卡在 Approach
            {
                // [2026-11-01 站长口径] **治疗专精一律按远程站位**（18 码），哪怕职业本身是近战职业
                //   （神圣骑）：治疗者贴脸会把自己的走位/读条暴露在怪的顺劈里，而且 heal_test 场景
                //   已经按 18 码铺过场地。判据用 key（`hpal/rsham/rdruid/holy` 四个 key 都在
                //   `s_healSpecKeys` 里），不看职业名。
                bool const melee = !IsHealSpecKey(d.spec)
                    && (d.cls == CLASS_WARRIOR || d.cls == CLASS_ROGUE
                        || (d.cls == CLASS_PALADIN && d.spec != "holy")
                        || (d.cls == CLASS_DRUID && d.spec == "feral")
                        || (d.cls == CLASS_SHAMAN && d.spec == "enhance"));
                d.standDist = melee ? 3.0f : 18.0f;
                d.meleeSpec = melee;
            }
            bot->CombatStopWithPets(true);
            // [2026-10-29 实测] 骑乘状态下 Unit::Attack 直接返回 false（"player cannot attack in mount state"），
            //   随机 bot 常年骑在坐骑上 ⇒ 假人测试会变成"站着挨打、victim 永远是空"。
            if (bot->IsMounted())
                bot->Unmount();
            // [2026-10-30] (x,y,z) 一律是 bot 自己的站位（堆主也一样），假人的堆心在 pileX/Y/Z。
            //   顺便按地图实际高度校正一次：GM 岛是座小山，17 个堆的 z 各不相同；
            //   .map 与 vmap 差个一两码（房子/台阶）也能兜住，差太多就保留布局表里的值。
            {
                float z = d.z;
                if (Map* map = bot->GetMap())
                {
                    float const gz = map->GetHeight(d.x, d.y, z, false);
                    if (std::fabs(gz - z) <= 6.0f)
                        z = gz;
                }
                bot->TeleportTo(d.mapId, d.x, d.y, z, 0.0f);
                d.z = z;

                // [2026-10-30 实测] 落点网格里 `y+14` 那一排稳定 LOS 不通（远程专精整场 0 dps）。
                //   这里做一次 LOS 自检：从站位看不到 0 号假人就在附近挪几个候选点，取第一个通视的。
                if (bot->IsInWorld() && !d.dummies.empty()) if (Creature* d0 = bot->GetMap() ? bot->GetMap()->GetCreature(d.dummies[0]) : nullptr)
                {
                    bool losOk = bot->IsWithinLOSInMap(d0, true);
                    if (!losOk)
                    {
                        static float const offs[5][2] = { {0.0f, 0.0f}, {-6.0f, 0.0f}, {0.0f, -6.0f},
                                                          {-12.0f, 0.0f}, {0.0f, -12.0f} };
                        for (auto const& o : offs)
                        {
                            float nx = d.x + o[0], ny = d.y + o[1], nz = d.z;
                            bot->GetMap()->GetHeight(nx, ny, nz, false);
                            bot->TeleportTo(d.mapId, nx, ny, nz, 0.0f);
                            if (bot->IsWithinLOSInMap(d0, true))
                            {
                                d.x = nx; d.y = ny; d.z = nz;
                                losOk = true;
                                break;
                            }
                        }
                    }
                    if (!losOk)
                        sLog.outError("[DUMMY] id=%u spec=%s 站位无视线（LOS 不通）⇒ 该样本会 0 dps",
                            d.id, d.spec.c_str());
                }
            }
            sLog.outError("[DUMMY] id=%u 站位 %.1f 码（近战/远程区分）", d.id, d.standDist);

            if (PlayerbotAI* ai = bot->GetPlayerbotAI())
            {
                ai->ChangeStrategy("+" + d.enable, BotState::BOT_STATE_COMBAT);
                ai->ChangeStrategy("+" + d.enable, BotState::BOT_STATE_NON_COMBAT);
                ai->ChangeStrategy("-" + d.disable1, BotState::BOT_STATE_COMBAT);
                ai->ChangeStrategy("-" + d.disable1, BotState::BOT_STATE_NON_COMBAT);
                ai->ChangeStrategy("-" + d.disable2, BotState::BOT_STATE_COMBAT);
                ai->ChangeStrategy("-" + d.disable2, BotState::BOT_STATE_NON_COMBAT);
            }
            // 骑乘状态下 Unit::Attack 直接返回 false（实测猎人 mounted=1 ⇒ 整场 attack=0）
            if (PlayerbotAI* ai2 = bot->GetPlayerbotAI())
            {
                ai2->ChangeStrategy("-mount", BotState::BOT_STATE_NON_COMBAT);
                ai2->ChangeStrategy("-mount", BotState::BOT_STATE_COMBAT);
                // 猎人：必须开 "ranged"，引擎才知道按远程打（否则会走进近战位，自动射击永远起不来）
                if (d.cls == CLASS_HUNTER)
                {
                    ai2->ChangeStrategy("+ranged", BotState::BOT_STATE_COMBAT);
                    ai2->ChangeStrategy("+ranged", BotState::BOT_STATE_NON_COMBAT);
                }
            }
            if (bot->IsMounted())
                bot->Unmount();

            // Simulation supplies targets, equipment and measured inputs only; combat ownership matches live bots.
            if (!d.armLabel.empty())
                sLog.outError("[DUMMY] id=%u spec=%s arm=%s pile=%s pileAt=(%.1f,%.1f) bot=%s targets=%u",
                    d.id, d.spec.c_str(), d.armLabel.c_str(),
                    d.pileTag.empty() ? "-" : d.pileTag.c_str(), d.pileX, d.pileY, bot->GetName(), d.targets);
            sLog.outError("[DUMMY] id=%u spec=%s bot=%s 已就位（策略 +%s -%s -%s，combat=fsm）",
                d.id, d.spec.c_str(), bot->GetName(), d.enable.c_str(), d.disable1.c_str(), d.disable2.c_str());
        }

        bool StartDummy(std::list<std::string>& messages, std::string const& key, uint32 targets, uint32 seconds,
                        uint32 pinnedGuid = 0, bool respec = true, bool lowHpDummy = false)
        {
            SpecKey const* spec = FindSpecKey(key);
            if (!spec)
            {
                messages.push_back("dummy: 不认识的专精 '" + key + "'"
                    "（fire/frost/arcane/arms/fury/combat/assassination/bm/marks/affliction/destro/enhance/elemental/feral/balance/ret/shadow）");
                return false;
            }
            // [2026-11-01 站长口径] 治疗专精**不走单个木桩场景**（它需要"稳定掉血的主坦"）：
            //   用 `.rndbot sim armsfile <targets> <seconds> <file>`，文件里写 `holy:heal_test=1,heal_dps=500`。
            if (IsHealSpecKey(key))
            {
                messages.push_back("dummy: '" + key + "' 是治疗专精，请用 armsfile 的治疗通道："
                    "文件里写 holy:heal_test=1,heal_dps=500（使用正式FSM路径）");
                return false;
            }
            // [2026-11-01 站长口径] 坦克同理：DPS 木桩不还手 ⇒ 单木桩场景测不了坦克
            if (IsTankSpecKey(key))
            {
                messages.push_back("dummy: '" + key + "' 是坦克专精，请用 armsfile 的坦克通道："
                    "文件里写 prot:tank_test=1,tank_test_adds=2[,tank_test_dps=1]（bear / protpal 同理）");
                return false;
            }

            if (targets < 1) targets = 1;
            if (targets > 5) targets = 5;
            if (seconds < 20) seconds = 20;
            if (seconds > 600) seconds = 600;

            std::set<uint32> used;
            for (auto const& d : s_dummies)
                used.insert(d.guid);

            Player* bot = nullptr;
            if (pinnedGuid)
            {
                Player* p = FindPlayerAny(pinnedGuid);
                if (p && p->IsInWorld() && p->IsAlive() && p->getClass() == spec->cls && p->GetPlayerbotAI())
                    bot = p;
            }
            if (!bot)
                bot = FindOnlineBotOfClass(spec->cls, used);
            if (!bot)
            {
                // 随机 bot 自动登录是关的 ⇒ 现登一个同职业候选（登录后 TickDummies 再摆姿势）
                std::vector<Candidate> pool = LoadCandidates(60, {});
                Candidate const* pick = nullptr;
                for (auto const& c : pool)
                {
                    if (c.cls != spec->cls || used.count(c.guid))
                        continue;
                    pick = &c;
                    break;
                }
                if (!pick)
                {
                    messages.push_back("dummy: 候选池里也没有 class=" + std::to_string(spec->cls)
                        + " 的角色（level>=60）——先 .bot sim prepare 一批");
                    return false;
                }

                DummyRun d0;
                d0.id = ++s_dummySeq;
                d0.spec = key;
                d0.cls = spec->cls;
                d0.enable = spec->enable;
                d0.disable1 = spec->disable1;
                d0.disable2 = spec->disable2;
                d0.tab = spec->tab;
                d0.premade = spec->premade;
                d0.respec = respec;
                d0.targets = targets;
                d0.durationMs = seconds * 1000;
                d0.startMs = Now();
                d0.guid = pinnedGuid ? pinnedGuid : pick->guid;
                d0.pinnedGuid = pinnedGuid;
                d0.mapId = 1;
                // [2026-10-31] 同上：单点，不铺网格（bot 无碰撞体积）
                d0.x = DUMMY_SPOT_X;
                d0.y = DUMMY_SPOT_Y;
                d0.z = DUMMY_SPOT_Z;
                d0.waitingLogin = true;

                uint32 const accountId = sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(d0.guid));
                if (!accountId)
                {
                    messages.push_back("dummy: 候选机器人没有账号，登录不了");
                    return false;
                }
                sRandomPlayerbotMgr.AddPlayerBot(d0.guid, accountId);
                sLog.outError("[DUMMY] start id=%u spec=%s guid=%u 登录中…", d0.id, d0.spec.c_str(), d0.guid);
                messages.push_back("假人场景已排队 id=" + std::to_string(d0.id) + " spec=" + d0.spec
                    + "（等 bot 登录，约 10 秒）targets=" + std::to_string(targets));
                s_dummies.push_back(d0);
                return true;
            }

            DummyRun d;
            d.id = ++s_dummySeq;
            d.spec = key;
            d.cls = spec->cls;
            d.enable = spec->enable;
            d.disable1 = spec->disable1;
            d.disable2 = spec->disable2;
            d.tab = spec->tab;
            d.premade = spec->premade;
            d.respec = respec;
            d.lowHpDummy = lowHpDummy;      // 低血木桩（验证斩杀/低血段循环）
            d.targets = targets;
            d.durationMs = seconds * 1000;
            d.startMs = Now();
            d.guid = bot->GetGUIDLow();
            d.pinnedGuid = pinnedGuid;
            d.mapId = 1;
            // 每个场景错开 40 码（3x2 网格），这样才能同时跑很多组互不干扰
            // GM 岛不大：3 列 × 2 行（列距 14、行距 14），假人再往东 standDist ⇒ 全部留在岛上
            // [2026-10-31 站长口径] **bot 之间没有碰撞体积，不需要网格，一个位置就够**。
            //   原来按 (id%3, (id/3)%2) 铺 3×2 网格，其中 `y = SPOT_Y + 14` 那一排与自己假人之间
            //   被 vmap 地形挡住视线 ⇒ 核心对所有对敌法术返回 SPELL_FAILED_LINE_OF_SIGHT(44)
            //   ⇒ 整轮 0 伤害（实测 22 轮：row0 11/11 成功、row1 11/11 全零，完全按行分布）。
            //   改成单点后所有 bot 站在同一处（互不碰撞），站位差异只来自 standDist（近战 3 / 远程 18）。
            d.x = DUMMY_SPOT_X;
            d.y = DUMMY_SPOT_Y;
            d.z = DUMMY_SPOT_Z;

            bot->CombatStopWithPets(true);
            ApplyDummySetup(d, bot);

            // [2026-10-31 站长口径·测试台] 每轮开始**重置冷却**：否则 2 分钟级大招（召唤水元素/冰冷血脉）
            //   在跨轮复用时还没好 ⇒ 同一配置不同轮次差 30%（实测 frost 1124 vs 821）。
            //   这里只影响测速场景，不影响副本里的真实行为。
            {
                // [2026-10-31 修] 参数是 **sendOnly**，传 true 只给客户端发包、**不会清服务端冷却**！
                //   必须传 false 才真正清掉（之前传 true ⇒ 2 分钟级大招跨轮仍是冷却中，实测同配置轮次差 30%）。
                bot->RemoveAllCooldowns(false);
            }

            d.dmg0 = bot->botDamageDealt;
            d.pet0 = bot->botPetDamageDealt;
            d.melee0 = bot->botMeleeHits;
            d.casts0 = bot->botCasts;

            // [2026-10-31 诊断] 开跑瞬间的现场：之前约 1/3 轮次整轮 0 伤害且没有 [ENGAGE-STUCK]，
            //   怀疑失败发生在"进世界/假人生成/能否攻击"这一层，先把它抄下来。
            sLog.outError("[DUMMY-START] id=%u spec=%s inworld=%d mapid=%u dummies=%u victim=%s "
                "canattack=%d dist=%.1f mounted=%d",
                d.id, d.spec.c_str(), bot->IsInWorld() ? 1 : 0, bot->GetMapId(),
                uint32(d.dummies.size()),
                bot->GetVictim() ? bot->GetVictim()->GetName() : "-",
                (!d.dummies.empty() && d.dummies[0]) ? (bot->CanAttack(bot->GetMap() ? bot->GetMap()->GetCreature(d.dummies[0]) : nullptr) ? 1 : 0) : -1,
                (!d.dummies.empty() && d.dummies[0] && bot->GetMap() && bot->GetMap()->GetCreature(d.dummies[0]))
                    ? bot->GetDistance(bot->GetMap()->GetCreature(d.dummies[0])) : -1.0f,
                bot->IsMounted() ? 1 : 0);

            sLog.outError("[DUMMY] start id=%u spec=%s bot=%s class=%u targets=%u seconds=%u at=(%.1f,%.1f,%.1f) map=%u",
                d.id, d.spec.c_str(), bot->GetName(), spec->cls, targets, seconds, d.x, d.y, d.z, d.mapId);
            messages.push_back("假人场景已开 id=" + std::to_string(d.id) + " spec=" + d.spec + " bot=" + bot->GetName()
                + " targets=" + std::to_string(targets) + " seconds=" + std::to_string(seconds));
            s_dummies.push_back(d);
            return true;
        }

        // [2026-10-29 站长口径] 一轮里同时跑多组不同参数（A/B 并发）：
        //   每个 "spec:key=value" 是一臂，各用**不同 bot**。
        //   "spec:@" 表示该专精的基线（不覆盖任何参数）。
        // [2026-11-01 站长口径·并行 A/B] **同一专精允许开多个臂**（同批并行、各占一堆木桩）：
        //   候选与基线在同一 tick、同一场景下比较 ⇒ 45s×3 轮 8~12% 的漂移被抵消，速度也 ×N。
        //   语法（armsfile 每行一条；`.rndbot sim arms` 的参数同一套解析）：
        //     `spec:k=v,...`             老写法：**标签 = 整串参数**（与以前逐字节一致）
        //     `spec:label:k=v,...`       ★标签写在第二个冒号后面
        //     `spec:k=v,...,label=xxx`   ★或者把 label 当参数写（label 是字符串，不传给 FSM）
        //     `spec:@` / `spec:label:@`  基线（不覆盖任何参数；没标签时标签仍叫 baseline）
        //   批级选项（单独一行，或作为 arms 的参数）：`arms_max=N`（同批臂数上限）、
        //     `same_spec_max=M`（同专精臂数上限，默认 4）。
        // [2026-10-31 站长口径·测量台] 每臂**独占一堆木桩**（场地表 s_specPiles），
        //   不再共用一堆：共用时多臂抢同一批木桩、AoE 跨臂重叠 ⇒ 数字不可用。
        //   pins 可选：按臂顺序给"固定 bot guid"（0=自动挑），同专精跨批用同一个 bot
        //   可去掉个体差异（调参时必须）。
        void StartArms(std::list<std::string>& messages, std::vector<std::string> const& arms,
                       uint32 targets, uint32 seconds,
                       std::vector<uint32> const& pins = std::vector<uint32>())
        {
            if (targets < 1) targets = 1;
            if (targets > 5) targets = 5;
            if (seconds < 20) seconds = 20;

            uint32 const spotCount = uint32(sizeof(s_specPiles) / sizeof(s_specPiles[0]));
            // 批级上限：默认 = 场地堆数（一批最多 17 个臂，多的没桩可站）；同专精默认 4。
            uint32 armsMax = spotCount;
            uint32 sameSpecMax = 4;

            auto trim = [](std::string s) -> std::string
            {
                size_t const b = s.find_first_not_of(" \t");
                if (b == std::string::npos) return std::string();
                size_t const e = s.find_last_not_of(" \t");
                return s.substr(b, e - b + 1);
            };

            struct Arm
            {
                SpecKey const* spec = nullptr;
                std::string key;
                double value = 0.0;
                // [2026-10-31 站长口径] 并行 Optuna：一个臂可以带**多组** key=value
                //   （格式 `spec:k1=v1,k2=v2,...`），这样一次命令能并行评估多组完整参数。
                std::vector<std::pair<std::string, double>> kv;
                bool baseline = false;
                std::string label;
                std::string raw;       // 原始文本（日志/排错用）
                int spotIdx = -1;      // 分配到的堆下标（-1 = 治疗/坦克臂，不占场地堆）
                bool healArm = false;
                bool tankArm = false;
                uint32 pin = 0;        // [2026-11-01] 固定 bot guid（按原始臂顺序给；过滤后不会错位）
            };
            std::vector<Arm> parsed;
            for (size_t ai0 = 0; ai0 < arms.size(); ++ai0)
            {
                std::string const& a = arms[ai0];
                size_t const colon = a.find(':');
                if (colon == std::string::npos)
                {
                    // 批级选项（老代码遇到没有冒号的行是**直接跳过**，所以加上这个不会破坏旧文件）
                    if (a.compare(0, 9, "arms_max=") == 0)
                    {
                        int const v = atoi(a.c_str() + 9);
                        armsMax = v > 0 ? uint32(v) : 1u;
                    }
                    else if (a.compare(0, 14, "same_spec_max=") == 0)
                    {
                        int const v = atoi(a.c_str() + 14);
                        sameSpecMax = v > 0 ? uint32(v) : 1u;
                    }
                    continue;
                }
                std::string const specKey = trim(a.substr(0, colon));
                std::string const rest = a.substr(colon + 1);
                SpecKey const* spec = FindSpecKey(specKey);
                if (!spec)
                {
                    messages.push_back("arms: 不认识的专精 " + specKey);
                    continue;
                }
                Arm arm;
                arm.spec = spec;
                arm.raw = a;
                arm.pin = (ai0 < pins.size()) ? pins[ai0] : 0;
                // `spec:label:...`：第二个冒号出现在第一个 '=' 之前 ⇒ 那就是标签。
                std::string params = rest;
                std::string label;
                {
                    size_t const eqPos = rest.find('=');
                    size_t const colon2 = rest.find(':');
                    if (colon2 != std::string::npos && (eqPos == std::string::npos || colon2 < eqPos))
                    {
                        label = trim(rest.substr(0, colon2));
                        params = rest.substr(colon2 + 1);
                    }
                }
                if (params == "@")
                {
                    arm.baseline = true;
                    if (label.empty())
                        label = "baseline";
                }
                else
                {
                    size_t const eq = params.find('=');
                    if (eq == std::string::npos)
                        continue;
                    // 逗号分隔的多组：k1=v1,k2=v2,...（`label=xxx` 单独拎出来，不当数值参数）
                    {
                        std::string const rest2 = params;
                        size_t start = 0;
                        while (start <= rest2.size())
                        {
                            size_t const comma = rest2.find(',', start);
                            std::string const piece = rest2.substr(start,
                                comma == std::string::npos ? std::string::npos : comma - start);
                            size_t const e2 = piece.find('=');
                            if (e2 != std::string::npos)
                            {
                                std::string const kk = trim(piece.substr(0, e2));
                                std::string const vv = trim(piece.substr(e2 + 1));
                                if (!kk.empty() && kk == "label")
                                {
                                    if (label.empty())
                                        label = vv;
                                }
                                else if (!kk.empty())
                                {
                                    if (kk == "mode")
                                    {
                                        messages.push_back("arms: mode 已废弃，所有场景固定使用生产 FSM");
                                        return; // Reject the batch before allocation; never repeat this token.
                                    }
                                    double const val = atof(vv.c_str());
                                    arm.kv.push_back(std::make_pair(kk, val));
                                    if (arm.key.empty())
                                    {
                                        arm.key = kk;
                                        arm.value = val;
                                    }
                                }
                            }
                            if (comma == std::string::npos)
                                break;
                            start = comma + 1;
                        }
                    }
                }
                // 老语法：没显式标签时，标签仍然是整串参数（下游靠 `arm=` 归组，不能变）
                if (label.empty())
                    label = rest;
                arm.label = label;
                arm.healArm = IsHealSpecKey(spec->key);
                arm.tankArm = IsTankSpecKey(spec->key);
                for (auto const& p : arm.kv)
                {
                    if (p.first == "heal_test" && p.second >= 1.0) arm.healArm = true;
                    if (p.first == "tank_test" && p.second >= 1.0) arm.tankArm = true;
                }
                parsed.push_back(arm);
            }
            if (parsed.empty())
            {
                messages.push_back("arms: 没有可跑的臂（格式 spec:key=value 或 spec:@；"
                    "多臂带标签写 spec:label:key=value；批级选项 arms_max=N / same_spec_max=M）");
                return;
            }

            std::set<uint32> used;
            for (auto const& d : s_dummies)
                used.insert(d.guid);

            // [2026-11-01 站长口径·并行 A/B] 上限：同批 ≤ arms_max、同专精 ≤ same_spec_max。
            //   老行为（同专精重复直接跳过）在这里退化成 same_spec_max=1，所以调这个参数就能回到旧语义。
            std::map<std::string, uint32> specCount;
            std::vector<Arm> active;
            std::string skipped;     // 超上限 / 没桩
            std::string capped;      // 撞同专精上限的标签
            for (auto const& arm : parsed)
            {
                if (active.size() >= armsMax)
                {
                    skipped += std::string(skipped.empty() ? "" : ",") + arm.label + "(arms_max)";
                    continue;
                }
                uint32& cnt = specCount[arm.spec->key];
                if (cnt >= sameSpecMax)
                {
                    skipped += std::string(skipped.empty() ? "" : ",") + arm.label + "(same_spec_max)";
                    if (capped.find(arm.spec->key) == std::string::npos)
                        capped += std::string(capped.empty() ? "" : ",") + arm.spec->key;
                    continue;
                }
                ++cnt;
                active.push_back(arm);
            }

            // [2026-11-01 站长口径·并行 A/B] **木桩堆按臂分配**（不再按专精）：
            //   ① 先每个臂拿"自己专精的那堆"（老路径：一专精一臂时坐标与以前完全一样）；
            //   ② 剩下的臂（同专精的第 2/3/4 个）拿**离自己专精场地最近**的空闲堆。
            //   场地表 17 个堆心两两 ≥34.1 码 ⇒ 各臂木桩互不进 AoE 范围。
            //   治疗/坦克臂不占场地堆（它们用固定单人场地，见下面的通道）。
            std::vector<int> spotArm(spotCount, -1);
            for (size_t i = 0; i < active.size(); ++i)
            {
                if (active[i].healArm || active[i].tankArm)
                    continue;
                int const own = PileSpotIndexForSpec(active[i].spec->key);
                if (own >= 0 && spotArm[own] < 0)
                {
                    spotArm[own] = int(i);
                    active[i].spotIdx = own;
                }
            }
            for (size_t i = 0; i < active.size(); ++i)
            {
                if (active[i].healArm || active[i].tankArm || active[i].spotIdx >= 0)
                    continue;
                int const own = PileSpotIndexForSpec(active[i].spec->key);
                int best = -1;
                float bestD = 1.0e9f;
                for (uint32 s = 0; s < spotCount; ++s)
                {
                    if (spotArm[s] >= 0)
                        continue;
                    float d = 0.0f;
                    if (own >= 0)
                    {
                        float const dx = s_specPiles[s].x - s_specPiles[own].x;
                        float const dy = s_specPiles[s].y - s_specPiles[own].y;
                        d = dx * dx + dy * dy;
                    }
                    else
                        d = float(s);   // 专精不在场地表里（理论上不会发生）⇒ 按顺序取
                    if (d < bestD)
                    {
                        bestD = d;
                        best = int(s);
                    }
                }
                if (best >= 0)
                {
                    spotArm[best] = int(i);
                    active[i].spotIdx = best;
                }
            }

            // [2026-11-01 站长口径·并行 A/B] 已经按 arms_max / same_spec_max 过滤成 `active`，
            //   每臂的堆（spotIdx）也分配好了；这里只负责逐个建 run。
            uint32 started = 0;
            for (size_t ai = 0; ai < active.size(); ++ai)
            {
                Arm const& arm = active[ai];
                // 固定 bot（调参用）：仍然是这个 guid 就直接用，省掉重天赋/换装，也去掉个体差异
                Player* bot = nullptr;
                uint32 const pin = arm.pin;
                if (pin)
                {
                    bot = FindPlayerAny(pin);
                    if (bot && (bot->getClass() != arm.spec->cls || !bot->GetPlayerbotAI() || !bot->IsInWorld() || !bot->IsAlive() || used.count(bot->GetGUIDLow())))
                        bot = nullptr;
                }
                if (!bot && !pin)
                    bot = FindOnlineBotOfClass(arm.spec->cls, used);
                uint32 loginGuid = 0;
                if (!bot)
                {
                    std::vector<Candidate> pool = LoadCandidates(60, {});
                    for (auto const& c : pool)
                    {
                        if ((pin && c.guid != pin) || c.cls != arm.spec->cls || used.count(c.guid))
                            continue;
                        loginGuid = c.guid;
                        break;
                    }
                    if (!loginGuid)
                    {
                        skipped += std::string(skipped.empty() ? "" : ",") + arm.label;
                        continue;
                    }
                }

                bool const melee = (arm.spec->cls == CLASS_WARRIOR || arm.spec->cls == CLASS_ROGUE
                    || (arm.spec->cls == CLASS_PALADIN && std::string(arm.spec->key) != "holy")
                    || (arm.spec->cls == CLASS_DRUID && std::string(arm.spec->key) == "feral")
                    || (arm.spec->cls == CLASS_SHAMAN && std::string(arm.spec->key) == "enhance"));

                DummyRun d;
                d.id = ++s_dummySeq;
                d.spec = arm.spec->key;
                d.cls = arm.spec->cls;
                d.enable = arm.spec->enable;
                d.disable1 = arm.spec->disable1;
                d.disable2 = arm.spec->disable2;
                d.tab = arm.spec->tab;
                d.premade = arm.spec->premade;
                d.respec = true;
                d.targets = targets;
                d.durationMs = seconds * 1000;
                d.startMs = Now();
                d.guid = bot ? bot->GetGUIDLow() : loginGuid;
                d.waitingLogin = (bot == nullptr);
                d.mapId = 1;
                d.standDist = melee ? 3.0f : 18.0f;
                d.meleeSpec = melee;
                d.armLabel = arm.label;
                if (!arm.baseline)
                    if (!arm.kv.empty())
                    {
                        for (auto const& p : arm.kv)
                            d.overrides[p.first] = p.second;
                    }
                    else
                    {
                        d.overrides[arm.key] = arm.value;
                    }

                // [2026-11-01 站长口径] A. **准备窗口**：`prep_seconds=4` ⇒ 开局先脱战跑 Prep
                //   （萨满 = 四槽图腾），4 秒后才开始正式计时。默认 0 = 保持现状。
                {
                    auto const pit = d.overrides.find("prep_seconds");
                    if (pit != d.overrides.end())
                        d.prepMs = uint32(pit->second > 0.0 ? pit->second * 1000.0 : 0.0);
                }

                // [2026-11-01 站长口径] **治疗臂**：`holy:heal_test=1,heal_dps=500`。
                //   治疗不需要木桩堆（DPS 那套木桩没有伤害来源，治疗无从触发）⇒ 走
                //   "一个稳定掉血的主坦 + 一个治疗者"的通道；`heal_test` 默认关，
                //   不带它的臂仍然是原来的 DPS 臂，行为一个字节不变。
                {
                    auto const ht = d.overrides.find("heal_test");
                    bool const wantHeal = IsHealSpecKey(arm.spec->key)
                        || (ht != d.overrides.end() && ht->second >= 1.0);
                    if (wantHeal)
                    {
                        d.healTest = true;
                        // [2026-11-01 站长口径] **不要写死 "holy"**：那是牧师神圣的 key，
                        //   这里必须保留本臂自己的 key（holy/hpal/rsham/rdruid）——
                        //   它决定天赋 premade、静态 BIS 查询（治疗没有行 ⇒ 退回 EquipGearBest）
                        //   以及报告里的 spec= 字段。写死会把三个新专精全标成神圣牧。
                        d.spec = arm.spec->key;
                        d.meleeSpec = false;
                        d.standDist = 18.0f;
                        auto const dpsIt = d.overrides.find("heal_dps");
                        if (dpsIt != d.overrides.end())
                            d.healDps = dpsIt->second;
                        auto const pctIt = d.overrides.find("heal_pct");
                        if (pctIt != d.overrides.end())
                            d.healPct = pctIt->second;
                        auto const flIt = d.overrides.find("heal_floor");
                        if (flIt != d.overrides.end())
                            d.healFloorPct = uint32(flIt->second);
                        // 固定站位：与单专精假人同一个已知平地（不铺木桩，只用这块地）
                        d.x = DUMMY_SPOT_X;
                        d.y = DUMMY_SPOT_Y;
                        d.z = DUMMY_SPOT_Z;
                        d.pileSet = true;
                    }
                }

                // [2026-11-01 站长口径] **坦克臂**：`prot:tank_test=1,tank_test_adds=2,tank_test_dps=1`。
                //   坦克不需要木桩堆（DPS 木桩不还手 ⇒ 仇恨/嘲讽/生存全都触发不了）⇒ 走
                //   "会打人的敌人 + 可选 DPS 竞争者"的通道。`tank_test` 默认关：不带它的臂
                //   仍然是原来的 DPS 臂，行为一个字节不变。专精键（prot/bear/protpal）本身也算开着，
                //   这样 `.rndbot sim armsfile` 里写 `prot:tank_test=1` 与 `prot:@` 都能跑。
                {
                    bool const wantTank = IsTankSpecKey(arm.spec->key);
                    if (wantTank)
                    {
                        d.tankTest = true;
                        d.meleeSpec = true;
                        d.standDist = 3.0f;
                        auto const addsIt = d.overrides.find("tank_test_adds");
                        if (addsIt != d.overrides.end())
                            d.tankAdds = uint32(addsIt->second < 1.0 ? 1.0 : addsIt->second);
                        auto const dmgIt = d.overrides.find("tank_test_dmg");
                        if (dmgIt != d.overrides.end())
                            d.tankAddDmg = dmgIt->second;
                        auto const dpsIt2 = d.overrides.find("tank_test_dps");
                        if (dpsIt2 != d.overrides.end())
                            d.tankDpsRival = (dpsIt2->second >= 1.0);
                        // 固定站位：与治疗通道同一块已知平地（只铺"会打人的敌人"，不铺木桩）
                        d.x = DUMMY_SPOT_X;
                        d.y = DUMMY_SPOT_Y;
                        d.z = DUMMY_SPOT_Z;
                        d.pileSet = true;
                    }
                }

                // [2026-11-01 站长口径·并行 A/B] 用**分配表**里的堆（spotIdx），不再按专精查：
                //   同专精的第 2/3/4 个臂会被分到别的空闲堆上，各自的假人互不重叠。
                SpecPileSpot const* spot =
                    (!d.healTest && !d.tankTest && arm.spotIdx >= 0 && arm.spotIdx < int(spotCount))
                        ? &s_specPiles[arm.spotIdx] : nullptr;
                if (!spot && !d.healTest && !d.tankTest)
                {
                    skipped += std::string(skipped.empty() ? "" : ",") + arm.label + "(no-pile)";
                    continue;
                }
                if (!d.healTest && !d.tankTest)
                {
                    d.centerPile = true;
                    d.sharedPile = false;
                    d.pileTag = s_specKeys[arm.spotIdx].key;   // 桩基名（日志/证据用）
                    d.pileX = spot->x;
                    d.pileY = spot->y;
                    d.pileZ = spot->z;
                    d.pileSet = true;
                    d.ringAngle = spot->standAngle;
                    d.x = spot->x + PILE_DUMMY_R + cos(spot->standAngle) * d.standDist;
                    d.y = spot->y + sin(spot->standAngle) * d.standDist;
                    d.z = spot->standZ;
                }

                if (d.waitingLogin)
                {
                    uint32 const accountId = sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(d.guid));
                    if (!accountId)
                    {
                        skipped += std::string(skipped.empty() ? "" : ",") + arm.label;
                        continue;
                    }
                    sRandomPlayerbotMgr.AddPlayerBot(d.guid, accountId);
                }

                used.insert(d.guid);
                s_dummies.push_back(d);
                ++started;
            }

            // [2026-11-01 站长口径·并行 A/B] 臂 → 堆的分配表（解析/归组用这一行）。
            std::string alloc;
            for (auto const& arm : active)
            {
                if (!alloc.empty()) alloc += " ";
                alloc += arm.label + "->";
                if (arm.spotIdx >= 0)
                    alloc += std::string(s_specKeys[arm.spotIdx].key) + "("
                        + std::to_string(int(s_specPiles[arm.spotIdx].x)) + ","
                        + std::to_string(int(s_specPiles[arm.spotIdx].y)) + ")";
                else if (arm.healArm)
                    alloc += "heal_spot";
                else
                    alloc += "tank_spot";
            }
            sLog.outError("[ARMS] 臂数=%u 同专精最大=%u 堆=%s", started, sameSpecMax,
                alloc.empty() ? "-" : alloc.c_str());
            sLog.outError("[DUMMY] arms 开跑：%u 臂（每臂独立一堆，每堆 %u 个木桩）、%u 秒、"
                "上限=arms_max:%u/same_spec_max:%u、跳过=[%s]",
                started, targets, seconds, armsMax, sameSpecMax, skipped.c_str());
            if (!capped.empty())
                messages.push_back("arms: 同专精超过 " + std::to_string(sameSpecMax)
                    + " 个臂的部分已跳过（" + capped + "）");
            if (!skipped.empty())
                messages.push_back("arms: 已跳过 " + skipped);
            messages.push_back("参数并发开跑：" + std::to_string(started) + " 臂（各自独立木桩 × "
                + std::to_string(targets) + " 个）× " + std::to_string(seconds) + " 秒");
            // 治疗/坦克臂没有独立场地（用固定单人场地），同批多个会重叠 ⇒ 明确报出来，不假装隔离
            {
                uint32 healN = 0, tankN = 0;
                for (auto const& arm : active)
                {
                    if (arm.healArm) ++healN;
                    if (arm.tankArm) ++tankN;
                }
                if (healN > 1 || tankN > 1)
                    messages.push_back("arms: ⚠ 同批有多个治疗/坦克臂，它们共用固定单人场地（不做隔离），"
                        "横向比较请一次只放一个");
            }
        }

        void StartDummyAll(std::list<std::string>& messages, uint32 targets, uint32 seconds)
        {
            if (targets < 1) targets = 1;
            if (targets > 5) targets = 5;
            if (seconds < 20) seconds = 20;

            std::set<uint32> used;
            for (auto const& d : s_dummies)
                used.insert(d.guid);

            // 场地表在文件作用域（s_specPiles），arms 也用同一张；这里只校验长度。
            uint32 const n = uint32(sizeof(s_specKeys) / sizeof(s_specKeys[0]));
            if (uint32(sizeof(s_specPiles) / sizeof(s_specPiles[0])) != n)
            {
                messages.push_back("dummyall: 木桩布局表与专精表长度不一致（改专精表时别忘了它）");
                return;
            }

            uint32 started = 0;
            std::string skipped;

            // [2026-11-01 站长口径] 猎人三系循环统一后，`surv` 与 `marks` **共用同一堆**
            //   （场地只有 17 个堆心，见 s_specPiles 注释）。两个臂叠在一堆上会互相当
            //   对方的 AoE 目标 ⇒ 堆坐标重复的专精直接跳过（这是设计，不是丢臂）。
            std::vector<std::pair<float, float>> takenPiles;

            for (uint32 i = 0; i < n; ++i)
            {
                SpecKey const& spec = s_specKeys[i];
                SpecPileSpot const& spot = s_specPiles[i];
                bool pileTaken = false;
                for (auto const& pp : takenPiles)
                    if (pp.first == spot.x && pp.second == spot.y) { pileTaken = true; break; }
                if (pileTaken)
                {
                    skipped += std::string(skipped.empty() ? "" : ",") + spec.key;
                    sLog.outError("[DUMMYALL] %s 与前面的专精共用同一堆(x=%.1f y=%.1f) ⇒ 跳过"
                        "（三系循环已统一，重复臂没有信息量）", spec.key, spot.x, spot.y);
                    continue;
                }
                takenPiles.push_back(std::make_pair(spot.x, spot.y));
                Player* bot = FindOnlineBotOfClass(spec.cls, used);
                uint32 loginGuid = 0;
                if (!bot)
                {
                    // 没有在线同职业 bot ⇒ 从候选池里挑一个拉上线（TickDummies 会等它登录）
                    std::vector<Candidate> pool = LoadCandidates(60, {});
                    for (auto const& c : pool)
                    {
                        if (c.cls != spec.cls || used.count(c.guid))
                            continue;
                        loginGuid = c.guid;
                        break;
                    }
                    if (!loginGuid)
                    {
                        skipped += std::string(skipped.empty() ? "" : ",") + spec.key;
                        continue;
                    }
                }

                bool const melee = (spec.cls == CLASS_WARRIOR || spec.cls == CLASS_ROGUE
                    || (spec.cls == CLASS_PALADIN && std::string(spec.key) != "holy")
                    || (spec.cls == CLASS_DRUID && std::string(spec.key) == "feral")
                    || (spec.cls == CLASS_SHAMAN && std::string(spec.key) == "enhance"));

                DummyRun d;
                d.id = ++s_dummySeq;
                d.spec = spec.key;
                d.cls = spec.cls;
                d.enable = spec.enable;
                d.disable1 = spec.disable1;
                d.disable2 = spec.disable2;
                d.tab = spec.tab;
                d.premade = spec.premade;
                d.respec = true;
                d.targets = targets;
                d.durationMs = seconds * 1000;
                d.startMs = Now();
                d.guid = bot ? bot->GetGUIDLow() : loginGuid;
                d.waitingLogin = (bot == nullptr);
                d.mapId = 1;
                d.standDist = melee ? 3.0f : 18.0f;
                d.meleeSpec = melee;
                // 一堆一个专精：自己就是这堆的堆主，假人摆在 pileX/pileY（不共用别人的堆）。
                //   [2026-10-31 回退] 曾经试过"所有专精共用一堆"，实测 17 个专精抢同一个木桩，
                //   数字被抢怪/AoE 重叠污染（assassination 169/264、ret 1764、enhance 97/207），
                //   不可作为测量工具 ⇒ 恢复"一堆一专精"。测量请用**单专精串行跑**（那条路径已修好）。
                d.pileX = spot.x;
                d.pileY = spot.y;
                d.pileZ = spot.z;
                d.pileSet = true;
                d.ringAngle = spot.standAngle;
                d.x = spot.x + PILE_DUMMY_R + cos(spot.standAngle) * d.standDist;
                d.y = spot.y + sin(spot.standAngle) * d.standDist;
                d.z = spot.standZ;

                // 一堆一个专精 ⇒ 这堆木桩就是本 run **私有**的：收尾时由 ReportDummy 撤掉自己这一批。
                //   （旧规则"共享堆谁都不许删"仍保留给 `.rndbot sim arms`：多个臂共用一堆时 sharedPile=true，
                //    堆主先收尾也不会删掉别人还在打的木桩。）
                //   不这么清的话，下一轮开始前上一轮的 17 堆还在原地，AoE 会同时打到旧木桩 ⇒ dps 虚高。
                d.sharedPile = false;
                d.centerPile = true;

                if (d.waitingLogin)
                {
                    uint32 const accountId = sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(d.guid));
                    if (!accountId)
                    {
                        skipped += std::string(skipped.empty() ? "" : ",") + spec.key;
                        continue;
                    }
                    sRandomPlayerbotMgr.AddPlayerBot(d.guid, accountId);
                }

                used.insert(d.guid);
                s_dummies.push_back(d);
                ++started;
            }

            sLog.outError("[DUMMY] dummyall 开跑：%u 个专精 = %u 堆独立木桩（每堆 %u 个）、%u 秒、"
                "最小堆心间距 34.1 码（≥30）、跳过=[%s]",
                started, started, targets, seconds, skipped.c_str());
            messages.push_back("整队假人开跑：" + std::to_string(started) + " 个专精，各自独立木桩 × "
                + std::to_string(targets) + " 个 × " + std::to_string(seconds) + " 秒"
                + (skipped.empty() ? "" : "；跳过（无在线 bot）：" + skipped));
        }

        bool SpawnDummies(DummyRun& d, Player* bot)
        {
            if (bot->GetMapId() != d.mapId)
                return false;
            Map* map = bot->GetMap();
            if (!map)
                return false;

            float const r = PILE_DUMMY_R;
            // [2026-10-30] 假人摆在自己那一堆的堆心（pileX/pileY），不是 bot 站位 (x,y)。
            float cx = d.pileX;
            float cy = d.pileY;
            float cz = d.pileZ;
            {
                float const gz = map->GetHeight(cx, cy, cz, false);
                if (std::fabs(gz - cz) <= 6.0f)
                    cz = gz;
                d.pileZ = cz;
            }
            for (uint32 i = 0; i < d.targets; ++i)
            {
                float const ang = (2.0f * 3.14159265358979f * float(i)) / float(d.targets);
                float const px = cx + cos(ang) * r;
                float const py = cy + sin(ang) * r;
                // 190014 = 普通训练假人（100 万血、无技能、不还手）；faction 14 = 敌对，否则 bot 打不了
                Creature* c = bot->SummonCreature(190014, px, py, cz, ang,
                    TEMPSPAWN_TIMED_OR_DEAD_DESPAWN, d.durationMs + 120000, false, false, 0, 14);
                if (!c)
                {
                    sLog.outError("[DUMMY] id=%u 召唤假人失败（entry=190014 模板不存在？）", d.id);
                    return false;
                }
                c->setFaction(14);
                // [2026-10-29 实测] SummonCreature 出来的假人没有 home 点，CombatManager 会标成 evade；
                //   而 Unit::Attack() 对 evade 目标直接返回 false（"victim in evade mode"）⇒ 远程 bot 永远开不了打。
                c->GetCombatManager().SetEvadeState(EVADE_NONE);
                c->GetCombatManager().StopEvade();
                // [2026-10-29 站长口径] 假人**不要转身**：它一转，近战就得绕背，绕背又打断输出。
                //   站桩 + 固定朝向（朝东），近战就能稳定站在背后打。
                // 假人本来就不该转身：模板侧由 dev/232_测试假人_不转身.sql 设成 STUNNED|PACIFIED，
                // 这里给召唤出来的副本补同一组标志（不等 DB 重载）。
                c->GetMotionMaster()->MoveIdle();
                // DB 里 232_测试假人_不转身.sql 已经把模板设成 STUNNED|PACIFIED；
                // 召唤出来的副本也补一遍（不依赖 DB 重载）：STUNNED 禁用转身，PACIFIED 让它不主动出手。
                c->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_STUNNED | UNIT_FLAG_PACIFIED);
                c->Relocate(px, py, c->GetPositionZ());
                if (c->GetPositionZ() < cz - 5.0f || c->GetPositionZ() > cz + 20.0f)
                    sLog.outError("[DUMMY] id=%u 假人落点异常 z=%.1f（堆心 z=%.1f）⇒ 可能掉进水里/地形下",
                        d.id, c->GetPositionZ(), cz);
                // 模板血量可能没跟 SQL 对齐（实测只有几千）⇒ 强制拉到 100 万，2 分钟打不死
                // 共享堆时一堆人围打：100 万撑不住（17 人 × 500 dps × 60s ≈ 51 万，留余量）
                if (d.lowHpDummy)
                {
                    // [2026-10-30] 低血木桩：核心对 "斩杀(5308)" 这类技能有 TargetAuraState=2（目标 <20% 血）硬门，
                    //   500 万血木桩永远进不了窗 ⇒ 专门造一个 12% 血的木桩来验证低血段循环。
                    c->SetMaxHealth(200000);
                    c->SetHealth(24000);            // 12%
                }
                else
                {
                    c->SetMaxHealth(5000000);
                    c->SetHealth(c->GetMaxHealth());
                }
                d.dummies.push_back(c->GetObjectGuid());
            }
            // 召唤完立刻让假人咬 bot 一口：核心的"进入战斗"是双向的，先把假人→bot 这条建立起来，
            //   免得状态机的第一次 Attack 因为 combat manager 还没初始化而被拒。
            if (Creature* first = map->GetCreature(d.dummies[0]))
            {
                if (first->GetCombatManager().IsInEvadeMode())
                {
                    first->GetCombatManager().SetEvadeState(EVADE_NONE);
                    first->GetCombatManager().StopEvade();
                }
                // 同上：假人主动咬 bot 会让它自己走到 bot 脸上（远程场景致命），只给近战用
                    /* 假人只当木桩：不主动咬 bot（否则它会自己走到 bot 脸上，远程职业进 8 码死角） */
            }
            dpsfsm::SetScenarioTargets(d.guid, d.dummies, d.id);   // pack 只数自己的假人（带 runId 防串）
            return !d.dummies.empty();
        }

        // [2026-11-01 站长口径] 坦克实测的嘲讽计数（按法术 id，见下方 TankTauntCasts 的实现）：
        //   ReportDummy 在它定义之前就要用 ⇒ 先声明。**不需要** DummyRun 的完整定义（只用引用）。
        uint64 TankTauntCasts(Player* bot, DummyRun const& d);

        void ReportDummy(DummyRun& d, Player* bot, char const* result)
        {
            if (d.reported)
                return;
            d.reported = true;

            uint64 dmg = 0, pet = 0, melee = 0, casts = 0;
            std::string top;
            if (bot)
            {
                dmg = bot->botDamageDealt > d.dmg0 ? bot->botDamageDealt - d.dmg0 : 0;
                pet = bot->botPetDamageDealt > d.pet0 ? bot->botPetDamageDealt - d.pet0 : 0;
                melee = bot->botMeleeHits > d.melee0 ? bot->botMeleeHits - d.melee0 : 0;
                casts = bot->botCasts > d.casts0 ? bot->botCasts - d.casts0 : 0;

                std::vector<std::pair<uint32, uint64>> list;
                for (auto const& kv : bot->botSpellCounts)
                {
                    uint64 const before = d.spells0.count(kv.first) ? d.spells0[kv.first] : 0;
                    if (kv.second > before)
                        list.push_back(std::make_pair(kv.first, kv.second - before));
                }
                std::sort(list.begin(), list.end(),
                    [](std::pair<uint32, uint64> const& a, std::pair<uint32, uint64> const& b) { return a.second > b.second; });
                for (size_t i = 0; i < list.size() && i < 6; ++i)
                {
                    if (!top.empty()) top += ",";
                    top += std::to_string(list[i].first) + ":" + std::to_string(list[i].second);
                }
            }

            std::string extra = "";
            if (!d.armLabel.empty())
            {
                extra += "arm=" + d.armLabel + " ";   // 参数并发调优靠这个字段归组
                // [2026-11-01 站长口径·并行 A/B] 本臂用的是哪一堆（桩基名 + 堆心）：
                //   同专精多臂时对照 `[DUMMY] ... arm= pile= dummies=[...]` 就能确认互不串堆。
                if (!d.pileTag.empty())
                {
                    extra += "pile=" + d.pileTag;
                    extra += "(" + std::to_string(int(d.pileX)) + "," + std::to_string(int(d.pileY)) + ") ";
                }
            }
            if (bot)
            {
                // 属性：用来判断这一轮到底是不是"毕业装"（法伤 / 攻强）
                extra += "sp=" + std::to_string(int(bot->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FIRE)));
                extra += " ap=" + std::to_string(int(bot->GetTotalAttackPowerValue(BASE_ATTACK))) + " ";
                // 武器子类（证明刺杀贼是不是双匕首：16=dagger）
                {
                    Item* mh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
                    Item* oh = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
                    // 远程职业是否真的带着 "ranged" 策略（引擎的接近距离靠它判断）
                    extra += bot->GetPlayerbotAI()
                        && bot->GetPlayerbotAI()->HasStrategy("ranged", BotState::BOT_STATE_COMBAT)
                        ? "ranged=1 " : "ranged=0 ";
                    // 近战诊断：主手是否真有武器、攻击计时是否正常、是否在近战范围内、武器技能
                    if (d.meleeSpec)
                    {
                        Item* mhi = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND);
                        Unit* v = bot->GetVictim();
                        extra += "mh=" + std::to_string(mhi ? int(mhi->GetEntry()) : -1);
                        extra += " wtimer=" + std::to_string(bot->getAttackTimer(BASE_ATTACK));
                        extra += " inreach=" + std::to_string(v ? (bot->CanReachWithMeleeAttack(v) ? 1 : 0) : -1);
                        extra += " delay=" + std::to_string(mhi && mhi->GetProto() ? int(mhi->GetProto()->Delay) : -1);
                        extra += " ";
                    }
                    extra += "wep=" + std::to_string(mh && mh->GetProto() ? int(mh->GetProto()->SubClass) : -1)
                           + "/" + std::to_string(oh && oh->GetProto() ? int(oh->GetProto()->SubClass) : -1) + " ";
                }
                // pack = 该场景里 bot 半径 10/30 码看到的敌对数量（1 目标场景应当只有自己的假人）
                int const pack10 = bot->IsInWorld() ? dpsfsm::PackCount(bot, 10.0f) : 0;
                int const pack30 = bot->IsInWorld() ? dpsfsm::PackCount(bot, 30.0f) : 0;
                extra += "pack=" + std::to_string(pack10) + "/" + std::to_string(pack30);
                extra += " combat=fsm";
                extra += " incombat=";
                extra += bot->IsInCombat() ? "1" : "0";
                extra += " victim=";
                extra += (bot->GetVictim() ? bot->GetVictim()->GetName() : "-");
                // [2026-11-01 站长口径·并行 A/B] victim 的 guid（木桩同名，只有 guid 能证明"打的是自己那堆"）
                extra += " victimGuid=" + std::to_string(bot->GetVictim() ? bot->GetVictim()->GetGUIDLow() : 0);
                // [2026-11-01 站长口径] 治疗实测的收尾数字：有效治疗量以核心 `botHealingDone`
                //   （`Unit::DealHeal` 的 gain，即**真实有效量**）为准，与 FSM 自己的估算值分开报。
                if (d.healTest)
                {
                    uint64 const hdone = bot->botHealingDone > d.heal0 ? bot->botHealingDone - d.heal0 : 0;
                    double const hsec = d.durationMs / 1000.0;
                    extra += " heal=" + std::to_string((unsigned long long)hdone);
                    extra += " hps=" + std::to_string(uint32(hsec > 0.0 ? double(hdone) / hsec : 0.0));
                    extra += " tankguid=" + std::to_string(d.healTankGuid);
                    Player* tk = d.healTankGuid ? FindPlayerAny(d.healTankGuid) : nullptr;
                    if (tk)
                        extra += " tankHp=" + std::to_string(uint32(tk->GetHealthPercent())) + "%";
                }
                // [2026-11-01 站长口径] 坦克实测的收尾数字（验收指标见 DESIGN §14.2）：
                //   主坦收尾血量 / 死亡次数 / 嘲讽次数（按法术 id）；
                //   FSM 自己的嘲讽·加怪·保命次数。
                if (d.tankTest)
                {
                    dpsfsm::TankStats ts;
                    dpsfsm::GetTankStats(d.guid, ts);
                    extra += " tankguid=" + std::to_string(d.guid);
                    extra += " tankHp=" + std::to_string(uint32(bot->GetHealthPercent())) + "%";
                    extra += " taunts=" + std::to_string((unsigned long long)TankTauntCasts(bot, d));
                    extra += " fsmTaunts=" + std::to_string(ts.taunts);
                    extra += " pickups=" + std::to_string(ts.pickups);
                    extra += " surv=" + std::to_string(ts.survivals);
                    extra += " deaths=" + std::to_string(d.tankDeaths);
                    extra += " adds=" + std::to_string((uint32)d.dummies.size());
                }
            }
            double const sec = d.durationMs / 1000.0;
            double const total = double(dmg + pet);
            sLog.outError("[DUMMY] id=%u spec=%s bot=%s guid=%u targets=%u dur=%.1fs result=%s %s dmg=%llu pet=%llu total=%llu dps=%.1f casts=%llu melee=%llu top=%s",
                d.id, d.spec.c_str(), bot ? bot->GetName() : "?", d.guid, d.targets, sec, result, extra.c_str(),
                (unsigned long long)dmg, (unsigned long long)pet, (unsigned long long)total,
                sec > 0.0 ? total / sec : 0.0, (unsigned long long)casts, (unsigned long long)melee,
                top.empty() ? "-" : top.c_str());

            dpsfsm::ClearScenarioTargets(d.guid, d.id);
            dpsfsm::ClearScenarioHealTargets(d.guid, d.id);
            dpsfsm::ClearScenarioTank(d.guid);
            dpsfsm::ClearScenarioPrep(d.guid);       // [2026-11-01 站长口径] 准备窗口不能跨轮残留
            // 收尾：撤假人 + 停手
            if (bot && bot->IsInWorld())
            {
                // [2026-10-29 实测] 共享堆不能在这里删：堆主先收尾会把别人的木桩一起删掉
                //   （其余 15 个专精全部 aborted(dummy-gone)）。共用的靠召唤时的定时消失。
                if (!d.sharedPile)
                {
                    if (Map* map = bot->GetMap())
                        for (ObjectGuid const& g : d.dummies)
                            if (Creature* c = map->GetCreature(g))
                                c->ForcedDespawn();
                }
                bot->CombatStopWithPets(true);
                if (d.healTest)
                {
                    if (Player* tank = FindPlayerAny(d.healTankGuid))
                    {
                        tank->CombatStopWithPets(true);
                        if (tank->GetGroup() == bot->GetGroup()) tank->RemoveFromGroup();
                    }
                    bot->RemoveFromGroup();
                }
            }
        }

        bool TickHealTest(DummyRun& d, Player* bot, uint32 now)
        {
            // [2026-11-01 站长口径·实测修] **传送飞行途中什么都不做**。
            //   根因（gdb 栈）：`WorldObject::GetMap()` 在 `m_currMap` 为空时直接 assert 关服
            //   （日志最后一行就是 `GetMap(): m_currMap`），而传送（尤其同图 near-teleport）
            //   在"发出 TeleportTo 之后、玩家的 HandleTeleportAck 之前"这一段 `GetMap()` 是空的。
            //   复现路径：`ApplyDummySetup` 刚把 bot 传送到场地 → 同一/下一 tick 就进治疗通道就位 →
            //   `bot->SummonCreature()`（内部调 GetMap）⇒ 崩服；同一代码路径的其它场景只是没撞上这个时间窗。
            //   这里统一在入口等传送落地：不在世界 / 正在传送 ⇒ 这一 tick 直接返回，下一 tick 再来。
            if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
                return false;

            Player* tank = d.healTankGuid ? FindPlayerAny(d.healTankGuid) : nullptr;
            // 主坦在传送途中也算"暂时不可用"（同一个 GetMap 断言：后面要用 tank->GetMap() 找木桩）
            if (tank && (!tank->IsInWorld() || !tank->IsAlive() || tank == bot || tank->IsBeingTeleported()))
                tank = nullptr;

            if (!tank && d.healInCombatDone)
            {
                // A running measurement owns one patient. Transient teleports may
                // settle, but losing that patient must never silently change samples.
                Player* previous = FindPlayerAny(d.healTankGuid);
                if (previous && previous->IsAlive())
                    return false;
                ReportDummy(d, bot, "aborted(patient-lost)");
                return true;
            }

            if (!tank)
            {
                // 优先挑一个**已经在线的**坦克职业 bot（战士/圣骑士/德鲁伊）
                static uint32 const kTankCls[] = { CLASS_WARRIOR };
                std::set<uint32> used;
                used.insert(d.guid);
                for (auto const& other : s_dummies)
                    if (other.id != d.id)
                    {
                        used.insert(other.guid);
                        used.insert(other.healTankGuid);
                        used.insert(other.tankRivalGuid);
                    }
                for (uint32 cls : kTankCls)
                {
                    if (Player* p = FindOnlineBotOfClass(cls, used))
                    {
                        tank = p;
                        break;
                    }
                }
                // 没有在线的：拉一个候选上线（只拉一次，等 60 秒）
                if (!tank && !d.healTankLoginAt)
                {
                    std::vector<Candidate> pool = LoadCandidates(60, std::vector<uint32>(used.begin(), used.end()));
                    for (auto const& c : pool)
                    {
                        if (c.cls != CLASS_WARRIOR || c.guid == d.guid)
                            continue;
                        uint32 const accountId = sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(c.guid));
                        if (!accountId)
                            continue;
                        d.healTankGuid = c.guid;
                        sRandomPlayerbotMgr.AddPlayerBot(c.guid, accountId);
                        d.healTankLoginAt = now ? now : 1;
                        sLog.outError("[HEAL-TEST] id=%u 主坦 guid=%u 登录中…", d.id, c.guid);
                        break;
                    }
                }
                if (!tank)
                {
                    // [2026-11-01 站长口径·实测修] **别在"主坦只是正在传送"时把它当成丢了**。
                    //   原来只要 `!tank->IsInWorld()` 就判 tank=nullptr ⇒ 掉进"重挑主坦"分支，
                    //   `d.healInCombatDone=false` ⇒ 下面**重新就位**：主坦被传送回原点 +
                    //   `SetHealthPercent(100)` + 新召唤一只木桩 + **重取基线 heal0**。
                    //   实测中曾出现治疗读条被场景重置反复清零：
                    //   主坦血量被莫名拉回 100%、`heal=0`、`casts` 只有 1~3 次。
                    //   传送是场景自己触发的（"被拖走就拉回来"），不是主坦没了 ⇒ 等它回来即可。
                    if (d.healTankGuid)
                    {
                        if (Player* prev = FindPlayerAny(d.healTankGuid))
                            if (prev != bot && prev->IsAlive())
                                return false;
                    }
                    if (d.healTankLoginAt && now - d.healTankLoginAt > 60000)
                    {
                        ReportDummy(d, bot, "aborted(no-tank)");
                        return true;
                    }
                    return false;
                }
                d.healTankGuid = tank->GetGUIDLow();
                d.healInCombatDone = false;
            }

            // 首次就位：站位 + 登记病人 + 取基线
            //   [2026-11-01 站长口径·实测修] **一次运行只做一次**：只有"这一轮还没有就位"才走。
            //   原来的条件里还带了 `d.healTankGuid != tank->GetGUIDLow()`，配合上面的误判会反复就位。
            if (!d.healInCombatDone)
            {
                d.healInCombatDone = true;
                d.healTankGuid = tank->GetGUIDLow();
                if (bot->GetMapId() != d.mapId)
                    bot->TeleportTo(d.mapId, d.x, d.y, d.z, 0.0f);
                if (tank->IsMounted())
                    tank->Unmount();
                tank->CombatStopWithPets(true);
                // 主坦站在治疗者东侧 6 码（治疗射程 40，6 码保证 LOS/射程都不成为变量）
                tank->TeleportTo(d.mapId, d.x + 6.0f, d.y, d.z, 3.14f);
                tank->RemoveSpellsCausingAura(SPELL_AURA_PERIODIC_HEAL);
                tank->SetHealthPercent(100.0f);
                if (uint32 const mm = tank->GetMaxPower(POWER_MANA))
                    tank->SetPower(POWER_MANA, mm);

                // [2026-11-01 站长口径] **给主坦一个真 target（木桩）**：
                //   只是"扣血"不够 —— 不在战斗里时 bot 会**自己吃食物回血**（实测约 200 点/秒，
                //   正好抵掉半个伤害源，HPS 全是噪声：dmgTotal=16249 而 healer 的 botHealingDone 只有 7506，
                //   差额被主坦自己的进食吃掉了）。给它一个敌对木桩当 victim ⇒ 常驻战斗状态，
                //   进食/回血那套全部不触发，掉血只剩我们这一路。
                //   木桩本身仍是 STUNNED|PACIFIED（不还手、不移动），不改变任何战斗逻辑。
                {
                    Creature* c = bot->SummonCreature(190014, d.x + 6.0f, d.y, d.z, 0.0f,
                        TEMPSPAWN_TIMED_OR_DEAD_DESPAWN, d.durationMs + 120000, false, false, 0, 14);
                    if (c)
                    {
                        c->setFaction(14);
                        c->GetCombatManager().SetEvadeState(EVADE_NONE);
                        c->GetCombatManager().StopEvade();
                        c->GetMotionMaster()->MoveIdle();
                        c->SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_STUNNED | UNIT_FLAG_PACIFIED);
                        c->SetMaxHealth(5000000);
                        c->SetHealth(c->GetMaxHealth());
                        d.dummies.clear();
                        d.dummies.push_back(c->GetObjectGuid());
                    }
                    else
                        sLog.outError("[HEAL-TEST] id=%u 主坦木桩召唤失败（entry=190014 模板不存在？）", d.id);
                }
                d.healDummyGuid = d.dummies.empty() ? ObjectGuid() : d.dummies[0];

                std::vector<ObjectGuid> targets;
                targets.push_back(tank->GetObjectGuid());
                //   这里真配对：治疗者当队长、主坦入队。队伍只用于确定治疗目标，不改战斗逻辑。
                // Isolate this test from a previous local healer/tank pairing.
                bot->RemoveFromGroup();
                tank->RemoveFromGroup();
                if (!bot->GetGroup() && !tank->GetGroup())
                {
                    Group* grp = new Group();
                    bool ok = false;
                    if (grp->AddLeaderInvite(bot))
                    {
                        grp->RemoveInvite(bot);
                        if (grp->Create(bot->GetObjectGuid(), bot->GetName()))
                        {
                            sObjectMgr.AddGroup(grp);
                            grp->AddMember(tank->GetObjectGuid(), tank->GetName());
                            ok = true;
                        }
                    }
                    if (!ok)
                        delete grp;
                    sLog.outError("[HEAL-TEST] id=%u %s：%s(队长) + %s", d.id,
                        ok ? "已组队" : "组队失败",
                        bot->GetName(), tank->GetName());
                }
                dpsfsm::SetScenarioHealTargets(d.guid, targets, tank->GetGUIDLow(), d.id);

                // [2026-11-01 站长口径] 掉血速率：**优先用 heal_dps（HP 点/秒）**；
                //   没给就按 `heal_pct`（默认 5%/秒 的主坦血量）自动算 —— 这样同一套参数
                //   在裸装/毕业装的坦克身上都是"同一比例的伤害"，可跨轮比较。
                uint32 const tankMaxHp = tank->GetMaxHealth();
                if (d.healDps <= 0.0)
                    d.healDps = double(tankMaxHp) * d.healPct / 100.0;

                bot->SetHealth(bot->GetMaxHealth());
                bot->SetPower(POWER_MANA, bot->GetMaxPower(POWER_MANA));
                d.heal0 = bot->botHealingDone;
                d.healTankHp0 = tank->GetHealth();
                d.healDmgAt = now ? now : 1;
                d.startMs = now;
                // 报告基线（治疗通道不走 SpawnDummies，那几个基线在这里补）
                d.dmg0 = bot->botDamageDealt;
                d.pet0 = bot->botPetDamageDealt;
                d.melee0 = bot->botMeleeHits;
                d.casts0 = bot->botCasts;
                d.spells0 = bot->botSpellCounts;
                sLog.outError("[HEAL-TEST] id=%u 开跑：healer=%s(tab=%u premade=[%s]) tank=%s guid=%u maxHp=%u dps=%.0f点/秒 floor=%u%% 时长=%us",
                    d.id, bot->GetName(), uint32(d.tab), d.premade.c_str(), tank->GetName(),
                    tank->GetGUIDLow(), tankMaxHp, d.healDps, d.healFloorPct, d.durationMs / 1000);
                return false;
            }

            if (!bot->IsInCombat())
                bot->SetInCombatState(false, nullptr);
            bot->GetCombatManager().TriggerCombatTimer(false);

            // 主坦必须**一直咬着木桩**：脱战就会自己进食回血，把伤害源的账彻底搅乱
            Creature* hd = (tank->GetMap() && d.healDummyGuid) ? tank->GetMap()->GetCreature(d.healDummyGuid) : nullptr;
            if (hd && hd->IsAlive())
            {
                if (hd->GetCombatManager().IsInEvadeMode())
                {
                    hd->GetCombatManager().SetEvadeState(EVADE_NONE);
                    hd->GetCombatManager().StopEvade();
                }
                if (tank->GetVictim() != hd)
                    tank->Attack(hd, true);
                // 被拖走就拉回木桩边上（木桩不动，主坦必须留在近战范围）
                if (!tank->IsWithinDist3d(hd->GetPositionX(), hd->GetPositionY(), hd->GetPositionZ(), 10.0f))
                {
                    tank->CombatStopWithPets(true);
                    tank->TeleportTo(d.mapId, hd->GetPositionX() + 2.0f, hd->GetPositionY(), hd->GetPositionZ(), 3.14f);
                    tank->Attack(hd, true);
                }
            }

            // 稳定掉血：按 heal_dps 点/秒扣，扣到地板为止
            if (now - d.healDmgAt >= 500)
            {
                uint32 const spanMs = WorldTimer::getMSTimeDiff(d.healDmgAt, now);
                d.healDmgAt = now;
                uint32 const maxHp = tank->GetMaxHealth();
                uint32 const floorHp = uint32(double(maxHp) * double(d.healFloorPct) / 100.0);
                uint32 const cur = tank->GetHealth();
                int32 dmg = int32(d.healDps * double(spanMs) / 1000.0);
                if (dmg < 1)
                    dmg = 1;
                if (cur > floorHp)
                {
                    if (uint32(dmg) > cur - floorHp)
                        dmg = int32(cur - floorHp);
                    if (!tank->IsInCombat())
                        tank->SetInCombatState(false, nullptr);
                    tank->ModifyHealth(-dmg);
                    tank->damageTakenTotal += uint32(dmg);
                    d.healDmgTotal += uint32(dmg);
                }
            }

            // 主坦被人拽走就拉回来（治疗射程/视线是这个场景唯一的变量，不能被它污染）
            if (!tank->IsWithinDist3d(d.x + 6.0f, d.y, d.z, 12.0f))
                tank->TeleportTo(d.mapId, d.x + 6.0f, d.y, d.z, 3.14f);
            if (!bot->IsWithinDist3d(d.x, d.y, d.z, 12.0f))
                bot->TeleportTo(d.mapId, d.x, d.y, d.z, 0.0f);

            if (now - d.startMs >= d.durationMs)
            {
                ReportDummy(d, bot, "done");
                return true;
            }
            // [2026-11-01 诊断] 每 10 秒一条：主坦血量 / 累计扣血 / 实际掉血速率。
            //   用来区分"伤害源没生效"和"治疗真的顶住了"（二者在 HPS 上看不出区别）。
            if (!d.lastPulseMs || WorldTimer::getMSTimeDiff(d.lastPulseMs, now) >= 10000)
            {
                d.lastPulseMs = now;
                double const esec = double(WorldTimer::getMSTimeDiff(d.startMs, now)) / 1000.0;
                sLog.outError("[HEAL-TEST-DIAG] id=%u tank=%s hp=%u/%u(%.0f%%) dmgTotal=%u elapsed=%.0fs "
                    "dps=%.0f healer_power=%.0f%% healerHp=%.0f%%",
                    d.id, tank->GetName(), tank->GetHealth(), tank->GetMaxHealth(),
                    double(tank->GetHealthPercent()), d.healDmgTotal, esec,
                    esec > 0.5 ? double(d.healDmgTotal) / esec : 0.0,
                    double(bot->GetPowerPercent()), double(bot->GetHealthPercent()));
            }
            return false;
        }

        // ==========================================================================
        // [2026-11-01 站长口径] **坦克实测通道**（`prot:tank_test=1` / `bear:tank_test=1`）
        //
        //   要解决的是"DPS 木桩不会打人"：坦克的仇恨/生存/嘲讽在木桩场景里全都触发不了。
        //   做法 = 复用 heal_test 那条已跑通的通道（同一块已知平地、同一套场景钩子），只换内容：
        //     ① 召唤 N 只**敌对且会打人**的假人（`tank_test_adds`，默认 2）持续攻击主坦
        //        —— 主坦 = 本臂的 bot 自己（不再像治疗那样另找第二只）；
        //     ② 可选再起一只 DPS bot 抢仇恨（`tank_test_dps=1`）：
        //        它只咬**最后一只**假人 ⇒ 那只怪的 victim 会离开主坦 ⇒ 恰好把
        //        `Pickup`（加怪接管）/`Taunt`（丢仇恨）两条路径都逼出来；
        //     ③ 每 10 秒一条 `[TANK-TEST-DIAG]`：每只怪的 victim、每只怪的仇恨余量、
        //        嘲讽次数（按法术 id 计）、主坦血量/死亡次数。
        //   ⚠ 这里只造"敌人 + 仇恨竞争"，**不碰拉怪路线/走位/波次**（DESIGN §14.3）。
        // ==========================================================================
        // 嘲讽类法术的固定 TBC id（355 Taunt / 6795 Growl / 5209 Challenging Roar）。
        //   按 id 数统计实际嘲讽施法，避免依赖内部计数器。
        //   [2026-11-01 站长口径·防护骑] 加上 31789 Righteous Defense（防骑唯一的真嘲讽）。
        //   62124 Hand of Reckoning 在 TBC 库里**不存在**（查过 spell_template：无此行），
        //   这里先挂着 —— 将来库里补了、或换 WotLK 库，计数自动生效；现在恒 0 不影响任何判定。
        static uint32 const s_tankTauntIds[] = { 355, 6795, 5209, 31789, 62124 };

        uint64 TankTauntCasts(Player* bot, DummyRun const& d)
        {
            if (!bot)
                return 0;
            uint64 n = 0;
            for (uint32 id : s_tankTauntIds)
            {
                auto const it = bot->botSpellCounts.find(id);
                if (it == bot->botSpellCounts.end())
                    continue;
                auto const it0 = d.spells0.find(id);
                uint64 const before = (it0 == d.spells0.end()) ? 0 : it0->second;
                if (it->second > before)
                    n += it->second - before;
            }
            return n;
        }

        // 抢仇恨的对照 DPS：优先远程（站位不抢近战位），没有就退到近战职业。
        //   [2026-11-01 实测] 只找"已经在线的"不够：仿真启动时随机 bot 默认不自动登录，
        //   一条批里只有坦克自己上线 ⇒ 永远没有仇恨竞争、嘲讽/加怪接管测不到（实测第 1 轮
        //   `tank_test_dps=1` 但 "没有可用的 DPS bot"）。所以**没有在线的就从候选池拉一个上线**
        //   （与 StartArms 给坦克登录走同一条路 `sRandomPlayerbotMgr.AddPlayerBot()`）。
        //   [2026-11-01 站长口径·防护骑] **必须和主坦同阵营**：防骑的 `righteous defense` 是
        //   `TARGET_UNIT_TARGET_FRIENDLY` 的"把咬他的怪转给我"，对**敌对玩家**根本放不出
        //   （核心 `RighteousDefense::OnCheckTarget` 要 `PLAYER_CONTROLLED` 或 `CanAssistSpell`）。
        //   实测第 1 轮：主坦 Amdern 是矮人（联盟）、抢仇恨的 DPS 是 Zhenzi 巨魔（部落）⇒
        //   嘲讽路径永远走不到（`taunts=0`）。战/熊的 taunt 对敌对目标也能用，所以这条历来没暴露。
        uint32 PickTankRivalGuid(Player* tank)
        {
            static uint32 const kCls[] = { CLASS_MAGE, CLASS_WARLOCK, CLASS_HUNTER,
                                           CLASS_ROGUE, CLASS_SHAMAN, CLASS_PRIEST };
            std::set<uint32> used;
            if (tank)
                used.insert(tank->GetGUIDLow());
            // 同阵营优先：第 1 遍严格同阵营，第 2 遍任意阵营兜底
            //   （一个同阵营的都没有时，仍然保留"有仇恨竞争"这个前提 —— 比整轮没竞争更接近要测的东西）。
            for (int wantSame = 1; wantSame >= 0; --wantSame)
            {
                for (uint32 cls : kCls)
                {
                    PlayerBotMap& bots = sRandomPlayerbotMgr.GetAllBots();
                    for (auto const& kv : bots)
                    {
                        Player* p = kv.second;
                        if (!p || !p->IsInWorld() || !p->IsAlive() || !p->GetPlayerbotAI())
                            continue;
                        if (p->getClass() != cls || p->GetLevel() < 60 || used.count(p->GetGUIDLow()))
                            continue;
                        if (wantSame && tank && p->GetTeam() != tank->GetTeam())
                            continue;
                        return p->GetGUIDLow();
                    }
                }
            }
            std::vector<Candidate> pool = LoadCandidates(60, {});
            // [2026-11-01 实测] 冷启动时**一个随机 bot 都不在线**（RandomBotAutologin 0）⇒ 上面
            //   两遍扫都空、一定走到这里；所以候选池也必须按阵营过滤，否则又会拉一个敌对 bot 上来
            //   （实测第 1 轮：主坦矮人、抢仇恨的是巨魔 ⇒ 防骑嘲讽永远放不出）。
            //   阵营用与核心同一条口径：`Player::TeamForRace(race)`（别自己写 race 表）。
            for (int wantSame = 1; wantSame >= 0; --wantSame)
            {
                for (uint32 cls : kCls)
                {
                    for (auto const& c : pool)
                    {
                        if (c.cls != cls || (tank && c.guid == tank->GetGUIDLow()))
                            continue;
                        if (wantSame && tank && Player::TeamForRace(c.race) != tank->GetTeam())
                            continue;
                        uint32 const accountId = sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(c.guid));
                        if (!accountId)
                            continue;
                        sRandomPlayerbotMgr.AddPlayerBot(c.guid, accountId);
                        return c.guid;
                    }
                }
            }
            return 0;
        }

        // 返回 true = 这一轮已结束（已经 ReportDummy，调用方负责从 s_dummies 里摘掉）。
        bool TickTankTest(DummyRun& d, Player* bot, uint32 now)
        {
            Player* tank = bot;
            if (!tank || !tank->IsInWorld())
                return false;
            Map* map = tank->GetMap();
            if (!map)
                return false;

            // ---- 首次就位：站位 / 召唤会打人的敌人 / 登记坦克场景 ----
            if (!d.tankSetupDone)
            {
                d.tankSetupDone = true;
                if (tank->IsMounted())
                    tank->Unmount();
                if (tank->GetMapId() != d.mapId)
                    tank->TeleportTo(d.mapId, d.x, d.y, d.z, 0.0f);
                tank->CombatStopWithPets(true);
                tank->TeleportTo(d.mapId, d.x, d.y, d.z, 3.14f);
                tank->SetHealthPercent(100.0f);
                if (uint32 const mr = tank->GetMaxPower(POWER_RAGE))
                    tank->SetPower(POWER_RAGE, mr);

                d.dummies.clear();
                for (uint32 i = 0; i < d.tankAdds; ++i)
                {
                    // 围在主坦 3 码外散开（都在近战范围，但互不重叠）
                    float const ang = 3.14159265358979f * (0.35f + 1.3f * float(i));
                    float const px = d.x + cos(ang) * 3.0f;
                    float const py = d.y + sin(ang) * 3.0f;
                    Creature* c = tank->SummonCreature(190014, px, py, d.z, 0.0f,
                        TEMPSPAWN_TIMED_OR_DEAD_DESPAWN, d.durationMs + 120000, false, false, 0, 14);
                    if (!c)
                    {
                        sLog.outError("[TANK-TEST] id=%u 召唤会打人的假人失败（entry=190014 模板不存在？）", d.id);
                        break;
                    }
                    c->setFaction(14);      // 敌对：否则主坦/状态机都打不了
                    c->GetCombatManager().SetEvadeState(EVADE_NONE);
                    c->GetCombatManager().StopEvade();
                    // [2026-11-01 站长口径] 与 DPS 木桩**相反**：这里必须**会动、会打**，
                    //   否则没有威胁来源、也没有"怪在打别人"可测。模板侧的 STUNNED|PACIFIED 要摘掉。
                    c->RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_STUNNED | UNIT_FLAG_PACIFIED);
                    // 血量拉满：45 秒的主坦伤害打不死它，整轮稳定（模板本身 100 万，这里再兜一次）
                    c->SetMaxHealth(5000000);
                    c->SetHealth(c->GetMaxHealth());
                    // 模板 190014 的 MinMeleeDmg/MaxMeleeDmg 都是 0（它是"不还手"的训练假人）
                    //   ⇒ 伤害必须在运行期补：直接给主手伤害的 BASE_VALUE 再重算物理伤害。
                    //   这是"按点/次的伤害源"，与 heal_test 的 ModifyHealth 速率等价但走真平砍。
                    c->SetModifierValue(UNIT_MOD_DAMAGE_MAINHAND, BASE_VALUE, float(d.tankAddDmg));
                    c->UpdateDamagePhysical(BASE_ATTACK);
                    if (c->AI())
                        c->AI()->AttackStart(tank);
                    c->SetInCombatWith(tank);
                    d.dummies.push_back(c->GetObjectGuid());
                    sLog.outError("[TANK-TEST] id=%u 加怪 #%u entry=190014 dmg=%.0f/次 hp=%u（会攻击主坦）",
                        d.id, i + 1, d.tankAddDmg, c->GetMaxHealth());
                }
                if (d.dummies.empty())
                {
                    ReportDummy(d, bot, "aborted(no-adds)");
                    return true;
                }

                // 这一轮按**坦克图**跑（熊德靠它区分猫/熊；战士不依赖但语义一致），
                //   同时把敌人登记成"场景目标"：EngageScenarioTarget / pack 统计 / 引擎让位
                //   全都吃同一份登记（与 DPS 侧同一个入口，不另造一套选目标逻辑）。
                dpsfsm::SetScenarioTank(d.guid, true);
                dpsfsm::SetScenarioTargets(d.guid, d.dummies, d.id);

                // 可选：再起一只 DPS bot 抢仇恨（只咬最后一只 ⇒ 那只怪的 victim 会离开主坦）
                if (d.tankDpsRival)
                {
                    d.tankRivalGuid = PickTankRivalGuid(tank);
                    if (d.tankRivalGuid)
                    {
                        Player* rival = FindPlayerAny(d.tankRivalGuid);
                        if (rival && rival->IsInWorld())
                        {
                            if (rival->IsMounted())
                                rival->Unmount();
                            rival->CombatStopWithPets(true);
                            rival->TeleportTo(d.mapId, d.x + 8.0f, d.y, d.z, 3.14f);
                            sLog.outError("[TANK-TEST] id=%u 仇恨竞争 DPS = %s(guid=%u)",
                                d.id, rival->GetName(), d.tankRivalGuid);
                        }
                        else
                            sLog.outError("[TANK-TEST] id=%u 仇恨竞争 DPS guid=%u 登录中（到位后自动开咬）",
                                d.id, d.tankRivalGuid);
                    }
                    else
                        sLog.outError("[TANK-TEST] id=%u tank_test_dps=1 但没有可用的 DPS bot ⇒ 本轮没有仇恨竞争",
                            d.id);
                }

                d.dmg0 = tank->botDamageDealt;
                d.pet0 = tank->botPetDamageDealt;
                d.melee0 = tank->botMeleeHits;
                d.casts0 = tank->botCasts;
                d.spells0 = tank->botSpellCounts;
                d.startMs = now;
                sLog.outError("[TANK-TEST] id=%u 开跑：tank=%s(tab=%u premade=[%s]) maxHp=%u 加怪=%u 每只伤害=%.0f/次 竞争=%d 时长=%us",
                    d.id, tank->GetName(), uint32(d.tab), d.premade.c_str(), tank->GetMaxHealth(),
                    (uint32)d.dummies.size(), d.tankAddDmg, d.tankDpsRival ? 1 : 0, d.durationMs / 1000);
                return false;
            }

            // ---- 每 tick：敌人不会自己"忘掉"主坦（没 victim / 目标死了才补咬）----
            for (ObjectGuid const& g : d.dummies)
            {
                Creature* c = map->GetCreature(g);
                if (!c || !c->IsAlive())
                    continue;
                if (c->GetCombatManager().IsInEvadeMode())
                {
                    c->GetCombatManager().SetEvadeState(EVADE_NONE);
                    c->GetCombatManager().StopEvade();
                }
                Unit* v = c->GetVictim();
                // ⚠ 正在打别人（DPS bot / 其它人）时**不要碰** —— 那正是要测的"丢仇恨/加怪"
                if (!v || !v->IsAlive())
                    if (c->AI())
                        c->AI()->AttackStart(tank);
            }

            // ---- 可选：仇恨竞争 DPS 一直咬最后一只怪 ----
            Player* rival = d.tankRivalGuid ? FindPlayerAny(d.tankRivalGuid) : nullptr;
            if (rival && (!rival->IsInWorld() || !rival->IsAlive()))
                rival = nullptr;
            if (rival)
            {
                if (!rival->IsWithinDist3d(d.x + 8.0f, d.y, d.z, 25.0f))
                    rival->TeleportTo(d.mapId, d.x + 8.0f, d.y, d.z, 3.14f);
                Unit* rv = rival->GetVictim();
                if ((!rv || !rv->IsAlive() || rv == tank) && !d.dummies.empty())
                {
                    if (Creature* c = map->GetCreature(d.dummies.back()))
                    {
                        // 远程职业必须传 melee=false（否则会走进近战位平砍、还会把怪的位置带乱）
                        bool const rivalMelee = (rival->getClass() == CLASS_ROGUE
                            || rival->getClass() == CLASS_SHAMAN);
                        if (c->IsAlive() && rival->GetVictim() != c)
                            rival->Attack(c, rivalMelee);
                    }
                }
                // [2026-11-01 站长口径·防护骑] **把最后一只怪真的交给 DPS 咬住**（只做一次）：
                //   不做这一步，主坦开打就把每只怪都咬死了 ⇒ `Taunt`/`Pickup` 永远进不去，
                //   防骑的 `righteous defense`（要求"被打的是友方玩家"）也就无从验证。
                //   留在 DPS 身上的那只怪不会被上面的"没 victim 就补咬主坦"抢回去（victim 活着就不碰）。
                if (!d.tankRivalEngaged && rival->IsInWorld() && !d.dummies.empty())
                {
                    if (Creature* c = map->GetCreature(d.dummies.back()))
                    {
                        if (c->IsAlive())
                        {
                            if (c->AI())
                                c->AI()->AttackStart(rival);
                            c->SetInCombatWith(rival);
                            d.tankRivalEngaged = true;
                            sLog.outError("[TANK-TEST] id=%u 仇恨竞争：把最后一只怪交给 %s 咬住"
                                "（主坦丢仇恨/加怪通道才有得测）", d.id, rival->GetName());
                        }
                    }
                }
            }

            // 主坦被拖走就拉回来（走位不归坦克 FSM；这里只保证场景变量可控）
            if (!tank->IsWithinDist3d(d.x, d.y, d.z, 12.0f))
                tank->TeleportTo(d.mapId, d.x, d.y, d.z, 3.14f);

            // ---- 每 10 秒一条断言日志 ----
            if (!d.tankDiagAt || WorldTimer::getMSTimeDiff(d.tankDiagAt, now) >= 10000)
            {
                d.tankDiagAt = now;
                int onMe = 0;
                int nAdds = 0;
                float worstLead = 0.0f;
                std::string victims;
                for (ObjectGuid const& g : d.dummies)
                {
                    Creature* c = map->GetCreature(g);
                    if (!c || !c->IsAlive())
                    {
                        victims += " dead";
                        continue;
                    }
                    ++nAdds;
                    Unit* v = c->GetVictim();
                    bool const isTank = (v == tank);
                    if (isTank)
                        ++onMe;
                    victims += isTank ? " tank" : (v ? std::string(" ") + v->GetName() : std::string(" none"));
                    float const mine = c->getThreatManager().getThreat(tank);
                    float const rt = rival ? c->getThreatManager().getThreat(rival) : 0.0f;
                    float const lead = (rt > 0.0f) ? (mine / rt) : (mine > 0.0f ? 99.0f : 0.0f);
                    if (nAdds == 1 || lead < worstLead)
                        worstLead = lead;
                }
                dpsfsm::TankStats ts;
                dpsfsm::GetTankStats(d.guid, ts);
                // [2026-11-01 站长口径·防护骑] 嘲讽**来源**字段：`taunt=rd|reckoning`。
                //   rd 再细分 direct（按站长口径直接对敌人放）/ help（退到对 victim 放的真实语义），
                //   因为 TBC 核心的 `Righteous Defence` 只认友方目标（取证见 DpsFsm.cpp 的大段注释）。
                //   `taunts=` 仍是**按法术 id** 数的总次数。
                sLog.outError("[TANK-TEST-DIAG] id=%u tank=%s hp=%u/%u(%.0f%%) adds=%d onme=%d "
                    "taunts=%llu fsmTaunts=%u pickups=%u surv=%u deaths=%u lead=%.2f "
                    "tauntsrc=rd:%u(direct:%u,help:%u),reck:%u victims=[%s ]",
                    d.id, tank->GetName(), tank->GetHealth(), tank->GetMaxHealth(),
                    double(tank->GetHealthPercent()), nAdds, onMe,
                    (unsigned long long)TankTauntCasts(tank, d), ts.taunts,
                    ts.pickups, ts.survivals, d.tankDeaths, double(worstLead),
                    ts.tauntRd, ts.tauntRdDirect, ts.tauntRdHelp, ts.tauntReck, victims.c_str());
            }

            if (now - d.startMs >= d.durationMs)
            {
                ReportDummy(d, bot, "done");
                return true;
            }
            return false;
        }

        void TickDummies(uint32 now)
        {
            for (auto it = s_dummies.begin(); it != s_dummies.end();)
            {
                DummyRun& d = *it;

                Player* bot = FindPlayerAny(d.guid);
                if (!bot || !bot->GetPlayerbotAI())
                {
                    if (d.waitingLogin && now - d.startMs < 90000)
                    {
                        ++it;
                        continue;
                    }
                    ReportDummy(d, nullptr, "aborted(offline)");
                    it = s_dummies.erase(it);
                    continue;
                }

                // [2026-10-29 崩溃修] 刚登录的 bot 可能还没进世界（m_currMap 为空），
                //   这时做 Unmount/TeleportTo/GetMap 会触发核心断言 "GetMap(): m_currMap" 直接关服。
                if (!bot->IsInWorld() || !bot->IsAlive())
                {
                    // [2026-11-01 站长口径] **坦克实测：主坦被打死要计数并原地复活**。
                    //   否则这条 run 再也不会被 tick（这道门直接 continue）⇒ 整轮永远收不了尾，
                    //   `主坦死亡数` 也永远读不到。
                    if (d.tankTest && bot->IsInWorld() && !bot->IsAlive())
                    {
                        ++d.tankDeaths;
                        bot->ResurrectPlayer(1.0f);
                        bot->SetHealthPercent(100.0f);
                        if (uint32 const mr = bot->GetMaxPower(POWER_RAGE))
                            bot->SetPower(POWER_RAGE, mr);
                        sLog.outError("[TANK-TEST] id=%u 主坦 %s 死亡（累计 %u 次）⇒ 原地复活继续本轮",
                            d.id, bot->GetName(), d.tankDeaths);
                    }
                    ++it;
                    continue;
                }

                if (!d.setupDone)
                    ApplyDummySetup(d, bot);
                if (!d.setupDone)
                {
                    ReportDummy(d, bot, "aborted(specialization-setup)");
                    it = s_dummies.erase(it);
                    continue;
                }

                // [2026-11-01 站长口径] 治疗通道：**不走木桩堆那条路**（它需要假人、接战、平砍），
                //   只做"主坦稳定掉血 + 治疗者按 HealCore 加血"。收尾由它自己 Report。
                if (d.healTest)
                {
                    bool const finished = TickHealTest(d, bot, now);
                    if (finished)
                    {
                        dpsfsm::ClearScenarioHealTargets(d.guid, d.id);
                                    it = s_dummies.erase(it);
                        continue;
                    }
                    ++it;
                    continue;
                }

                // [2026-11-01 站长口径] 坦克通道：同样**不走木桩堆**（木桩不还手），
                //   改成"会打人的敌人 + 可选 DPS 竞争"。收尾由 TickTankTest 自己 Report。
                if (d.tankTest)
                {
                    bool const finished = TickTankTest(d, bot, now);
                    if (finished)
                    {
                        dpsfsm::ClearScenarioTank(d.guid);
                        dpsfsm::ClearScenarioTargets(d.guid, d.id);
                                    if (Player* rival = d.tankRivalGuid ? FindPlayerAny(d.tankRivalGuid) : nullptr)
                            if (rival->IsInWorld())
                                rival->CombatStopWithPets(true);
                        it = s_dummies.erase(it);
                        continue;
                    }
                    ++it;
                    continue;
                }

                // [2026-10-30] 单组场景（`.rndbot sim dummy`）没在启动时给堆心：按老规矩摆在 bot 东侧
                //   standDist 码处（ApplyDummySetup 刚算好近战/远程的 standDist）。dummyall/arms 已自带堆心。
                if (!d.pileSet && !d.pileOwner)
                {
                    // [2026-10-30 修] 假人不是摆在堆心，而是摆在**堆心正东 PILE_DUMMY_R 码**处
                    //   （见下面 SummonCreature 的 px = cx + cos(ang)*r，第 0 个 ang=0）。
                    //   所以堆心必须从 bot 站位往回退一个 PILE_DUMMY_R，bot 才真的离 0 号假人 standDist 码。
                    //   原来写 d.x + standDist ⇒ 近战 bot 离假人 3+2 = **正好 5.00 码 = ATTACK_DISTANCE**，
                    //   而 CanReachWithMeleeAttack() 是严格 `<`（Object.cpp GetCombinedCombatReach 的下限就是
                    //   ATTACK_DISTANCE）⇒ 整场 0 次平砍、十字军打击永远"超出射程"、inreach=0。
                    d.pileX = d.x + d.standDist - PILE_DUMMY_R;
                    d.pileY = d.y;
                    d.pileZ = d.z;
                    d.pileSet = true;
                }

                // BIS 流水：每 tick 只穿一件（站长口径），穿完刷新武器技能/伤害再开始计时
                if (!d.gearReady && bot->IsInWorld())
                {
                    std::string error;
                    playerbot::UpdateFixedBotGear(bot,error);
                    if (!error.empty()) { ++it; continue; }
                    if (!d.bisPending.empty())
                    {
                        auto const item = d.bisPending.front();
                        d.bisPending.erase(d.bisPending.begin());
                        if (ItemPrototype const* proto = sObjectMgr.GetItemPrototype(item.second))
                        {
                            bool const twoHand = (proto->InventoryType == INVTYPE_2HWEAPON
                                || proto->InventoryType == INVTYPE_RANGED || proto->InventoryType == INVTYPE_RANGEDRIGHT
                                || proto->InventoryType == INVTYPE_THROWN);
                            bool ok = true;
                            if (!(item.first == EQUIPMENT_SLOT_OFFHAND && twoHand))
                            {
                                if (Item* it2 = bot->StoreNewItemInInventorySlot(item.second, 1))
                                    ai::EquipAction::EquipItem(bot->GetPlayerbotAI(), bot, it2, true);
                                else
                                    ok = false;
                            }
                            // [2026-10-30 实测] 穿装偶发失败（背包/唯一性/双手冲突）会留下空槽
                            //   ——最致命的是主手空着（`mh=-1`，dps 掉到 10~20）。失败就重排队重试。
                            if (!ok && ++d.bisRetry[item.second] <= 3)
                                d.bisPending.push_back(item);
                            else if (!ok)
                                sLog.outError("[DUMMY] id=%u spec=%s BIS 穿戴失败 slot=%u item=%u（已重试 3 次）",
                                    d.id, d.spec.c_str(), (uint32)item.first, item.second);
                        }
                        ++it;
                        continue;                 // 这一 tick 只做这一件
                    }

                    d.gearReady = true;
                    static uint16 const weaponSkills[] = {
                        SKILL_AXES, SKILL_2H_AXES, SKILL_BOWS, SKILL_CROSSBOWS, SKILL_DAGGERS,
                        SKILL_FIST_WEAPONS, SKILL_GUNS, SKILL_MACES, SKILL_2H_MACES, SKILL_POLEARMS,
                        SKILL_STAVES, SKILL_SWORDS, SKILL_2H_SWORDS, SKILL_THROWN, SKILL_WANDS };
                    for (uint16 sk : weaponSkills)
                        bot->SetSkill(sk, bot->GetLevel() * 5, bot->GetLevel() * 5);
                    bot->UpdateDamagePhysical(BASE_ATTACK);
                    bot->UpdateDamagePhysical(OFF_ATTACK);
                    bot->UpdateAllStats();
                    d.dmg0 = bot->botDamageDealt;
                    d.pet0 = bot->botPetDamageDealt;
                    d.melee0 = bot->botMeleeHits;
                    d.casts0 = bot->botCasts;
                    d.spells0 = bot->botSpellCounts;
                    d.startMs = now;           // 装备齐了才开始计时
                    // [2026-10-30] 自检：确认这套装备确实是按**本专精**的 BIS 穿的
                    //   （实测出现过 feral sp=1324/ap=863、enhance sp=998/ap=594 这种"穿了法系装"）
                    {
                        int const spNow = int(bot->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FIRE));
                        int const apNow = int(bot->GetTotalAttackPowerValue(BASE_ATTACK));
                        // 猎人/增强/野性这类"吃攻强"的专精不看 sp，按物理装备判定
                        bool const physicalGear = d.meleeSpec || d.cls == CLASS_HUNTER
                            || d.spec == "enhance" || d.spec == "feral";
                        bool const looksWrong = physicalGear ? (apNow < 1200 && spNow > 400)
                                                             : (spNow < 300 && apNow > 1500);
                        if (looksWrong)
                            sLog.outError("[DUMMY] id=%u spec=%s 装备自检异常：sp=%d ap=%d（本专精 melee=%d）",
                                d.id, d.spec.c_str(), spNow, apNow, d.meleeSpec ? 1 : 0);
                    }
                    if (d.meleeSpec && !bot->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
                    {
                        // [2026-10-30 实测] 偶发主手仍空（arms 5 目标整场 casts=0、dps=0）。
                        //   兜底：退一步用 EquipGearBest 让它自己挑一把能用的武器，别带着空手跑测试。
                        sLog.outError("[DUMMY] id=%u spec=%s 流水完成后**主手仍为空** ⇒ 回退 EquipGearBest", d.id, d.spec.c_str());
                        { PlayerbotFactory fac(bot, 70); fac.EquipGearBest(); }
                        bot->SetSkill(SKILL_SWORDS, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->SetSkill(SKILL_2H_SWORDS, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->SetSkill(SKILL_AXES, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->SetSkill(SKILL_2H_AXES, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->SetSkill(SKILL_MACES, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->SetSkill(SKILL_2H_MACES, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->SetSkill(SKILL_POLEARMS, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->SetSkill(SKILL_STAVES, bot->GetLevel() * 5, bot->GetLevel() * 5);
                        bot->UpdateDamagePhysical(BASE_ATTACK);
                        bot->UpdateDamagePhysical(OFF_ATTACK);
                    }
                    sLog.outError("[DUMMY] id=%u spec=%s BIS 流水完成：sp=%d ap=%d",
                        d.id, d.spec.c_str(),
                        int(bot->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FIRE)),
                        int(bot->GetTotalAttackPowerValue(BASE_ATTACK)));
                }

                // [2026-10-29 站长口径] 一堆木桩、所有专精同一轮一起打：
                //   pileOwner 的 run 自己不召假人，等堆主召好后"加入"同一堆（各自仍然只数自己声明的目标）。
                if (d.pileOwner)
                {
                    DummyRun* owner = nullptr;
                    for (auto& other : s_dummies)
                        if (other.id == d.pileOwner && !other.dummies.empty())
                        {
                            owner = &other;
                            break;
                        }
                    if (!owner)
                    {
                        if (now - d.startMs > 90000)
                        {
                            ReportDummy(d, bot, "aborted(no-pile)");
                            it = s_dummies.erase(it);
                            continue;
                        }
                        ++it;
                        continue;
                    }

                    d.dummies = owner->dummies;
                    // 站位坐标在 StartDummyAll 里就算好了（按自己那堆的堆心 + 角度），这里直接用 d.x/d.y。
                    //   ⚠️ 曾经这里重新按 DUMMY_SPOT_X 算，导致外围两堆的近战被传到中间那堆，永远够不着自己的木桩。
                    float const cx = d.x;
                    float const cy = d.y;
                    if (bot->IsMounted())
                        bot->Unmount();
                    bot->TeleportTo(d.mapId, cx, cy, d.z, 0.0f);
                    d.x = cx;
                    d.y = cy;
                    dpsfsm::SetScenarioTargets(d.guid, d.dummies, d.id);
                    d.dmg0 = bot->botDamageDealt;
                    d.pet0 = bot->botPetDamageDealt;
                    d.melee0 = bot->botMeleeHits;
                    d.casts0 = bot->botCasts;
                    d.spells0 = bot->botSpellCounts;
                    d.startMs = now;
                    d.pileOwner = 0;      // 已加入
                    sLog.outError("[DUMMY] id=%u spec=%s 加入共享木桩堆（%u 个），站位角度 %.2f",
                        d.id, d.spec.c_str(), (uint32)d.dummies.size(), d.ringAngle);

                    // [2026-10-31 根因修复·共享堆] 环形成员同样会被地形挡视线
                    //   （实测 dummyall 里 affliction 0/0、shadow 113/0，而单专精路径修好后 6/6 有效）。
                    //   这里补一次 LOS 自检：不通视就沿"朝堆心方向逐步靠拢"重试，取第一个通视的落点。
                    if (Creature* d0 = (bot->GetMap() && !d.dummies.empty())
                            ? bot->GetMap()->GetCreature(d.dummies[0]) : nullptr)
                    {
                        bool losOk = bot->IsWithinLOSInMap(d0, true);
                        if (!losOk)
                        {
                            for (float r : { 12.0f, 8.0f, 5.0f, 3.0f })
                            {
                                float const nx = d.pileX + std::cos(d.ringAngle) * (r + PILE_DUMMY_R);
                                float const ny = d.pileY + std::sin(d.ringAngle) * (r + PILE_DUMMY_R);
                                float nz = d.z;
                                bot->GetMap()->GetHeight(nx, ny, nz, false);
                                bot->TeleportTo(d.mapId, nx, ny, nz, 0.0f);
                                if (bot->IsWithinLOSInMap(d0, true))
                                {
                                    d.x = nx; d.y = ny; d.z = nz;
                                    losOk = true;
                                    break;
                                }
                            }
                        }
                        sLog.outError("[DUMMY] id=%u spec=%s 共享堆站位自检 los=%d pos=(%.1f,%.1f,%.1f)",
                            d.id, d.spec.c_str(), losOk ? 1 : 0, d.x, d.y, d.z);
                    }
                }

                // 传送落地后才召唤假人
                if (d.dummies.empty())
                {
                    if (bot->GetMapId() != d.mapId)
                    {
                        if (now - d.startMs > 60000)
                        {
                            ReportDummy(d, bot, "aborted(no-teleport)");
                            it = s_dummies.erase(it);
                            continue;
                        }
                        ++it;
                        continue;
                    }
                    if (!SpawnDummies(d, bot))
                    {
                        ReportDummy(d, bot, "aborted(no-dummy)");
                        it = s_dummies.erase(it);
                        continue;
                    }
                    // [2026-11-01 站长口径·并行 A/B] 每臂一行列出**自己那堆**木桩的 guid：
                    //   收尾行里另有 victimGuid=，两者对照就能证明"各臂只打自己的堆"。
                    {
                        std::string gl;
                        for (ObjectGuid const& g : d.dummies)
                        {
                            if (!gl.empty()) gl += ",";
                            gl += std::to_string(g.GetCounter());
                        }
                        sLog.outError("[DUMMY] id=%u spec=%s arm=%s pile=%s dummies=[%s]",
                            d.id, d.spec.c_str(), d.armLabel.empty() ? "-" : d.armLabel.c_str(),
                            d.pileTag.empty() ? "-" : d.pileTag.c_str(), gl.c_str());
                    }
                    // [2026-10-31 站长口径·测量台] 每轮开跑前**清冷却**（所有路径统一）。
                    //   以前只有单专精路径清，`arms`/`dummyall` 没有 ⇒ 2 分钟级大招（冰冷血脉/召唤水元素）
                    //   会从上一条臂继承，同一套参数跨批差 30%+。参数必须传 false 才真清服务端冷却。
                    bot->RemoveAllCooldowns(false);
                    // [2026-11-01 站长口径] 每轮开跑前**把血/蓝拉满 + 清有害光环**（所有路径统一）
                    //   —— 开局蓝量是最大方差源（实测 26~34% vs 90%+），必须在计时起点重置。
                    //   这一处是"本轮真正的开始"（`d.startMs` 就在下面刷新），所以日志每轮恰好一条。
                    ResetDummyVitals(d, bot);
                    // 基线改成"假人到手之后"，避免把传送前的动作算进来
                    d.dmg0 = bot->botDamageDealt;
                    d.pet0 = bot->botPetDamageDealt;
                    d.melee0 = bot->botMeleeHits;
                    d.casts0 = bot->botCasts;
                    d.spells0 = bot->botSpellCounts;
                    d.startMs = now;
                    // [2026-11-01 站长口径] A. **准备窗口**（`prep_seconds`，默认 0 = 关）：
                    //   先把场景目标登记好（runId 变化会清掉上一轮的图腾账本 = 干净开局），
                    //   然后**不接战**，让状态机在脱战状态跑 Prep（萨满 = 四槽图腾）；
                    //   窗口到点才重置基线、正式开始计时（45/150 秒**不含**这几秒）。
                    if (d.prepMs)
                    {
                        dpsfsm::SetScenarioTargets(d.guid, d.dummies, d.id);
                        d.prepUntilMs = now + d.prepMs;
                        dpsfsm::SetScenarioPrep(d.guid, d.prepUntilMs);
                        sLog.outError("[DUMMY] id=%u spec=%s prep=%us 准备窗口开始（脱战，不计入计时）",
                            d.id, d.spec.c_str(), d.prepMs / 1000);
                    }
                    else
                        sLog.outError("[DUMMY] id=%u spec=%s 假人已就位 %u 个，开始计时", d.id, d.spec.c_str(), (uint32)d.dummies.size());

                    // [2026-10-31 根因修复] 落点网格 `y = SPOT_Y + 14*((id/3)%2)` 的第二排（row1）
                    //   与自己的假人之间被 **vmap 地形挡住视线** ⇒ 核心 `Spell::CheckCast` 对所有
                    //   对敌法术返回 `SPELL_FAILED_LINE_OF_SIGHT(44)` ⇒ 整轮只有自身法术落地、
                    //   dmg=0、永不进战斗（实测 22 轮：row0 11/11 成功、row1 11/11 全零，完全按行分布）。
                    //
                    //   源码里本来就有 LOS 自检，但它在 `ApplyDummySetup()` 里执行，那时 `d.dummies`
                    //   还是空的（假人尚未召唤），被 `if (!d.dummies.empty())` 整块跳过 —— 死代码。
                    //   这里在**召唤成功之后**再自检一次：不通视就沿候选偏移挪 bot（挪的是落点，
                    //   每秒钉位用的正是 d.x/d.y/d.z，所以会一直生效）。
                    if (Creature* d0 = (bot->GetMap() && !d.dummies.empty())
                            ? bot->GetMap()->GetCreature(d.dummies[0]) : nullptr)
                    {
                        bool losOk = bot->IsWithinLOSInMap(d0, true);
                        if (!losOk)
                        {
                            static float const losOffs[6][2] = { {0.0f, 0.0f}, {-6.0f, 0.0f}, {0.0f, -6.0f},
                                                                 {-12.0f, 0.0f}, {0.0f, -12.0f}, {-6.0f, -6.0f} };
                            for (auto const& o : losOffs)
                            {
                                float nx = d.x + o[0], ny = d.y + o[1], nz = d.z;
                                bot->GetMap()->GetHeight(nx, ny, nz, false);
                                bot->TeleportTo(d.mapId, nx, ny, nz, 0.0f);
                                if (bot->IsWithinLOSInMap(d0, true))
                                {
                                    d.x = nx; d.y = ny; d.z = nz;
                                    losOk = true;
                                    break;
                                }
                            }
                        }
                        sLog.outError("[DUMMY] id=%u spec=%s 站位自检 los=%d pos=(%.1f,%.1f,%.1f)",
                            d.id, d.spec.c_str(), losOk ? 1 : 0, d.x, d.y, d.z);
                    }

                    // [2026-10-31 修] **假人召唤完成后再声明一次场景目标**，并强制接战。
                    //   之前 SetScenarioTargets 在 dummies 还空时也被调用过；空目标集会让
                    //   EngageScenarioTarget 直接返回 ⇒ GetVictim() 一直为空 ⇒
                    //   状态机在 "no-victim" 处整轮让路（实测约 1/3 轮次 0 伤害，旧路径同样复现）。
                    // [2026-11-01 站长口径] 有准备窗口时**不在这里接战**：目标已在上面登记过，
                    //   窗口结束后由下面的"准备窗口收尾"重新登记并接战。
                    if (!d.prepMs)
                    {
                        dpsfsm::SetScenarioTargets(d.guid, d.dummies, d.id);
                        if (!d.dummies.empty())
                        {
                            if (Creature* d0 = bot->GetMap() ? bot->GetMap()->GetCreature(d.dummies[0]) : nullptr)
                            {
                                if (d0->IsAlive() && !bot->GetVictim())
                                {
                                    if (d0->GetCombatManager().IsInEvadeMode())
                                    {
                                        d0->GetCombatManager().SetEvadeState(EVADE_NONE);
                                        d0->GetCombatManager().StopEvade();
                                    }
                                    bot->CombatStopWithPets(true);
                                    // Idle ignore-threat targets need an explicit pull. Engage only this run's dummy.
                                    d0->EngageInCombatWith(bot);
                                    bot->Attack(d0, d.meleeSpec);
                                    sLog.outError("[DUMMY] id=%u 召唤完成后强制接战：victim=%s",
                                        d.id, bot->GetVictim() ? bot->GetVictim()->GetName() : "-");
                                }
                            }
                        }
                    }   // if (!d.prepMs)：准备窗口里不接战，等窗口收尾
                }

                // [2026-11-01 站长口径] A. **准备窗口进行中：不接战，只让状态机跑 Prep**。
                //   假人不还手，只要没 attacker 就不会进战斗；万一引擎/上一轮残留把 bot 拽进战斗，
                //   这里每 tick 清掉（否则图腾就要在"战斗中"补，等于没改）。
                if (d.prepUntilMs)
                {
                    if (now < d.prepUntilMs)
                    {
                        if (bot->GetVictim())
                            bot->AttackStop();
                        if (bot->IsInCombat())
                            bot->CombatStopWithPets(true);
                        ++it;
                        continue;
                    }
                    // 窗口到点 ⇒ 正式计时从这一刻起算（清掉准备期间的伤害/施法基线）
                    d.prepUntilMs = 0;
                    dpsfsm::ClearScenarioPrep(d.guid);
                    ResetDummyVitals(d, bot);
                    d.dmg0 = bot->botDamageDealt;
                    d.pet0 = bot->botPetDamageDealt;
                    d.melee0 = bot->botMeleeHits;
                    d.casts0 = bot->botCasts;
                    d.spells0 = bot->botSpellCounts;
                    d.startMs = now;
                    d.lastWinMs = 0;
                    d.lastWinDmg = 0;
                    d.probed3s = false;
                    d.lastPulseMs = 0;
                    // 重新登记一次场景目标（同一 runId ⇒ 不重置 FSM 记忆，图腾账本保住 = 战斗里不用重铺）
                    dpsfsm::SetScenarioTargets(d.guid, d.dummies, d.id);
                    sLog.outError("[DUMMY] id=%u bot=%s spec=%s prep=%us 结束，开始计时",
                        d.id, bot->GetName(), d.spec.c_str(), d.prepMs / 1000);
                }

                // [2026-11-01 站长口径·A] **每个 tick 校一次"打的是不是自己这堆木桩"**。
                //   病根（实测 `[DUMMY] id=22 spec=arcane`）：引擎在状态机 Decline 的 tick 里自己挑目标，
                //   把 victim 换成了同场的另一只仿真 bot（`victim=Nenrus victimGuid=51`），之后 90 秒
                //   `[DPS-WIN] dps=0.0`，整轮 dps=326.8 / casts=18；而同批 frost=829.7、arcane 另两轮 856~1022。
                //   多臂同批（5~17 只 bot 站在同一条 GM 岛上）就是这个坑的高发场景。
                //   放在"每 1 秒拽回"之前、**每 tick** 做：只读一次 GetVictim + set 查表，零额外开销；
                //   非场景 bot 里它第一行就返回 false（副本/线上一个字节不变）。
                if (d.gearReady && !d.dummies.empty())
                {
                    if (!bot->GetVictim() && bot->GetMap())
                        if (Creature* dummy = bot->GetMap()->GetCreature(d.dummies.front()))
                            if (dummy->IsAlive() && !dummy->IsInCombat())
                                dummy->EngageInCombatWith(bot);
                    dpsfsm::EnforceScenarioVictim(bot->GetPlayerbotAI());
                }

                if (now - d.lastAttackMs > 1000)
                {
                    d.lastAttackMs = now;
                    Map* map = bot->IsInWorld() ? bot->GetMap() : nullptr;
                    if (!map)
                    {
                        ++it;
                        continue;
                    }
                    Creature* first = map ? map->GetCreature(d.dummies[0]) : nullptr;
                    if (!first || !first->IsAlive())
                    {
                        ReportDummy(d, bot, "aborted(dummy-gone)");
                        it = s_dummies.erase(it);
                        continue;
                    }
                    if (!bot->IsWithinDist3d(d.x, d.y, d.z, 28.0f) || bot->GetMapId() != d.mapId)
                        bot->TeleportTo(d.mapId, d.x, d.y, d.z, 0.0f);
                    // [2026-10-31 根因] 假人是 SummonCreature 出来的、没有 home 点，被打几次后
                    //   CombatManager 会把它标成 **evade**；而核心对 evade 目标的施法/攻击一律非法
                    //   ⇒ 那一轮所有伤害技能都被拒，只剩自身法术（实测失败轮 top= 只有冰冷血脉+水元素）。
                    //   这里每秒无条件清一次（不只是没目标时清），保证整轮可打。
                    {
                        static uint32 s_lastClearMs = 0;
                        if (!s_lastClearMs || WorldTimer::getMSTimeDiff(s_lastClearMs, now) >= 1000)
                        {
                            s_lastClearMs = now;
                            for (ObjectGuid const& dg : d.dummies)
                            {
                                Creature* dc = bot->GetMap() ? bot->GetMap()->GetCreature(dg) : nullptr;
                                if (dc && dc->GetCombatManager().IsInEvadeMode())
                                {
                                    dc->GetCombatManager().SetEvadeState(EVADE_NONE);
                                    dc->GetCombatManager().StopEvade();
                                }
                            }
                        }
                    }

                    // [2026-10-31] 开跑 3 秒：如果一点伤害都没有，把"为什么打不到"的现场抄下来
                    if (!d.probed3s && now - d.startMs >= 3000)
                    {
                        d.probed3s = true;
                        if (bot->botDamageDealt == d.dmg0)
                            sLog.outError("[ENGAGE-3S] id=%u spec=%s victim=%s dummies=%u "
                                "casting=%d gcd_ready=%d inrange=%d moving=%d stunned=%d alive=%d",
                                d.id, d.spec.c_str(),
                                bot->GetVictim() ? bot->GetVictim()->GetName() : "-",
                                uint32(d.dummies.size()),
                                bot->IsNonMeleeSpellCasted(false) ? 1 : 0,
                                1,
                                first ? (bot->CanReachWithMeleeAttack(first) ? 1 : 0) : -1,
                                bot->IsMoving() ? 1 : 0,
                                bot->hasUnitState(UNIT_STAT_STUNNED) ? 1 : 0,
                                bot->IsAlive() ? 1 : 0);
                    }

                    if (now - d.lastPulseMs > 10000)
                    {
                        d.lastPulseMs = now;
                        sLog.outError("[DUMMY-PULSE] id=%u bot=%s incombat=%d victim=%s dummy=%s alive=%d dist=%.1f "
                            "moving=%d gen=%u mounted=%d canattack=%d hostileBack=%d evade=%d faction=%u dummypos=(%.1f,%.1f)",
                            d.id, bot->GetName(), bot->IsInCombat() ? 1 : 0,
                            bot->GetVictim() ? bot->GetVictim()->GetName() : "-",
                            first ? first->GetName() : "-", first ? (first->IsAlive() ? 1 : 0) : -1,
                            first ? bot->GetDistance(first) : -1.0f,
                            bot->IsMoving() ? 1 : 0, uint32(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()),
                            bot->IsMounted() ? 1 : 0,
                            first ? (sServerFacade.IsHostileTo(bot, first) ? 1 : 0) : -1,
                            first ? (sServerFacade.IsHostileTo(first, bot) ? 1 : 0) : -1,
                            first ? (first->GetCombatManager().IsInEvadeMode() ? 1 : 0) : -1,
                            first ? first->GetFaction() : 0,
                            first ? first->GetPositionX() : 0.0f, first ? first->GetPositionY() : 0.0f);
                    }
                    // [2026-10-30] 装备流水没走完之前先不要交战：边穿边打会让攻击状态被装备变更
                    //   打断，出现"有武器、在战斗、够得着，但整场 0 平砍"（arms 约 4 成轮次）。
                    if (!d.gearReady)
                    {
                        ++it;
                        continue;
                    }

                    // [2026-10-30 gdb 抓栈] MoveChase 是**场景驱动自己**发的（TickDummies），
                    //   一开打就把远程 bot 拽进近战（18.9 → 2.2 码，自动射击进死区）。
                    //   ⇒ 场景驱动层把远程 bot 钉回站位（不动引擎、不动状态机）。
                    if (!d.meleeSpec && bot->IsInWorld() && !bot->IsWithinDist3d(d.x, d.y, d.z, 2.0f))
                        bot->GetMotionMaster()->MovePoint(0, d.x, d.y, d.z, FORCED_MOVEMENT_RUN);

                    if (!bot->GetVictim())
                    {
                        // 先清 evade：召唤物没有 home 点会被标成回城，Unit::Attack 直接拒绝
                        if (first->GetCombatManager().IsInEvadeMode())
                        {
                            first->GetCombatManager().SetEvadeState(EVADE_NONE);
                            first->GetCombatManager().StopEvade();
                        }
                        // [2026-10-29] 直接用 bot->Attack() 会被 bot 自己的 AI 立刻清掉
                        //   （实测：整场 incombat=1 / victim=- / casts=0，只有魔杖自动射击在打）。
                        //   走引擎自己的 "attack anything" 动作才是和副本里同一条路径。
                        Event pullEvent("attack anything", first->GetObjectGuid());
                        bool const acted = bot->GetPlayerbotAI()->DoSpecificAction("attack anything", pullEvent, true);
                        bool const direct = bot->GetVictim() ? false : bot->Attack(first, d.meleeSpec);
                        // 动作路径偶尔不落地（实测 elemental/affliction 整场 incombat=0），
                        //   补一次直接 Attack —— 现在先把坐骑下了，Unit::Attack 不会再被 mount 检查挡掉
                        if (!bot->GetVictim() && !bot->IsMounted() && first->IsAlive())
                            bot->Attack(first, d.meleeSpec);
                        // Unit::Attack 有个坑：如果 bot 还挂在目标的 m_attackers 里（但自己的 m_attacking 已清空），
                        //   _addAttacker 返回 false ⇒ Attack 直接失败，而且之后每次都失败（实测整场 victim 拿不到）。
                        //   先 CombatStop 把这个状态清干净，再咬一次。
                        if (!bot->GetVictim() && !bot->IsMounted() && first->IsAlive())
                        {
                            if (first->GetCombatManager().IsInEvadeMode())
                            {
                                first->GetCombatManager().SetEvadeState(EVADE_NONE);
                                first->GetCombatManager().StopEvade();
                            }
                            bot->CombatStopWithPets(true);
                            bot->Attack(first, d.meleeSpec);
                        }
                        if (!bot->GetVictim() && bot->IsMounted())
                        {
                            bot->Unmount();
                            sLog.outError("[DUMMY-PULSE] id=%u bot 又骑上坐骑了，强制下马", d.id);
                        }
                        // [2026-10-30 gdb 取证] 这句会让**假人**去追 bot（UnitAI::AttackStart →
                        //   MoveChase(bot, 0)），假人贴到 2~3 码后猎人落进 8 码死角、自动射击停摆。
                        //   只在近战场景保留这条"进入战斗"的兜底；远程场景不许假人动。
                            /* 假人只当木桩：不主动咬 bot（否则它会自己走到 bot 脸上，远程职业进 8 码死角） */
                        // [2026-10-31 诊断] 开跑 5 秒还没造成任何伤害 ⇒ 打一行"为什么没接战"的现场快照。
                        //   实测约 1/3 轮次整轮 0 伤害（incombat=0 casts=0），但报告里 victim 有值，
                        //   说明"进战斗"这一步偶发失败。这里不猜，先把状态抄下来。
                        if (bot->botDamageDealt == d.dmg0 && now - d.startMs > 5000)
                        {
                            sLog.outError("[ENGAGE-STUCK] id=%u bot=%s spec=%s victim=%s mounted=%d "
                                "evade=%d pos=(%.1f,%.1f,%.1f) dummypos=(%.1f,%.1f,%.1f) dist=%.1f "
                                "canattack=%d attacker=%d combat=%d casting=%d stunned=%d rooted=%d",
                                d.id, bot->GetName(), d.spec.c_str(),
                                bot->GetVictim() ? bot->GetVictim()->GetName() : "-",
                                bot->IsMounted() ? 1 : 0,
                                first ? (first->GetCombatManager().IsInEvadeMode() ? 1 : 0) : -1,
                                bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
                                first ? first->GetPositionX() : 0.0f, first ? first->GetPositionY() : 0.0f,
                                first ? first->GetPositionZ() : 0.0f,
                                first ? bot->GetDistance(first) : -1.0f,
                                first ? (bot->CanAttack(first) ? 1 : 0) : -1,
                                bot->getAttackerForHelper() ? 1 : 0,
                                bot->IsInCombat() ? 1 : 0,
                                bot->IsNonMeleeSpellCasted(false) ? 1 : 0,
                                bot->hasUnitState(UNIT_STAT_STUNNED) ? 1 : 0,
                                bot->hasUnitState(UNIT_STAT_ROOT) ? 1 : 0);
                        }

                        sLog.outError("[DUMMY-PULSE] id=%u 出手: action=%d direct=%d victim=%s attacker=%d",
                            d.id, acted ? 1 : 0, direct ? 1 : 0,
                            bot->GetVictim() ? bot->GetVictim()->GetName() : "-",
                            bot->getAttackerForHelper() ? 1 : 0);
                    }
                }

                // [2026-10-31] 每 10 秒记一条窗口 DPS（bot + 宠物），供画瞬时曲线
                {
                    uint32 const WIN_MS = 10000;
                    uint64 const cur = bot->botDamageDealt + bot->botPetDamageDealt;
                    if (!d.lastWinMs)
                    {
                        d.lastWinMs = d.startMs;
                        d.lastWinDmg = d.dmg0 + d.pet0;
                    }
                    if (now >= d.lastWinMs + WIN_MS)
                    {
                        uint64 const delta = cur > d.lastWinDmg ? cur - d.lastWinDmg : 0;
                        double const winSec = (now - d.lastWinMs) / 1000.0;
                        sLog.outError("[DPS-WIN] id=%u spec=%s t=%.0f win=%.1f dps=%.1f cum=%llu",
                            d.id, d.spec.c_str(), (now - d.startMs) / 1000.0, winSec,
                            winSec > 0.0 ? double(delta) / winSec : 0.0,
                            (unsigned long long)(cur > (d.dmg0 + d.pet0) ? cur - (d.dmg0 + d.pet0) : 0));
                        d.lastWinMs = now;
                        d.lastWinDmg = cur;
                    }
                }

                if (now - d.startMs >= d.durationMs)
                {
                    ReportDummy(d, bot, "ok");
                    it = s_dummies.erase(it);
                    continue;
                }
                ++it;
            }
        }

    } // namespace

    // -----------------------------------------------------------------------
    std::list<std::string> HandleCommand(Player* master, const std::string& param, AccountTypes security)
    {
        std::list<std::string> messages;
        char const* who = master ? master->GetName() : "console";

        if (security < SEC_GAMEMASTER)
        {
            messages.push_back("只有 GM 能用仿真命令。");
            return messages;
        }

        if (!sPlayerbotAIConfig.simMode)
        {
            messages.push_back("仿真模式未开启：需要 AiPlayerbot.SimMode = 1（云端必须是 0）。");
            return messages;
        }

        std::vector<std::string> args;
        {
            std::string cur;
            for (char c : param)
            {
                if (c == ' ' || c == '\t')
                {
                    if (!cur.empty()) { args.push_back(cur); cur.clear(); }
                }
                else
                    cur += c;
            }
            if (!cur.empty())
                args.push_back(cur);
        }

        // pullhere <guid> [x y z]: fix the stand point of the boss this bot is
        // fighting. The tank keeps its normal seat, so after it has aggro it drags
        // the boss onto the point and the formation is centred there.
        if (args.size() >= 2 && args[0] == "pullhere")
        {
            Player* actor = FindPlayerInWorld(uint32(atoi(args[1].c_str())));
            if (!actor || !actor->GetPlayerbotAI() || !actor->IsInWorld())
                return {"pullhere requires an in-world public bot"};
            Unit* victim = actor->GetVictim();
            Creature* boss = victim && victim->IsCreature() ? static_cast<Creature*>(victim) : nullptr;
            if (!boss)
                return {"pullhere requires the bot to have a creature target"};
            ai::spread::Point here{actor->GetPositionX(), actor->GetPositionY(), actor->GetPositionZ(), 0, 0};
            if (args.size() >= 5)
            {
                here.x = float(atof(args[2].c_str()));
                here.y = float(atof(args[3].c_str()));
                here.z = float(atof(args[4].c_str()));
            }
            // Persist, so the point survives the pull and applies to every later
            // copy of this boss. The cache is refreshed by the rule loader.
            WorldDatabase.PExecute("REPLACE INTO ai_playerbot_boss_point (map,boss_entry,x,y,z) VALUES (%u,%u,%.5f,%.5f,%.5f)",
                actor->GetMapId(), boss->GetEntry(), here.x, here.y, here.z);
            ai::spread::SetBossPoint(actor->GetMapId(), boss->GetEntry(), here);
            sLog.outString("[PULLHERE] map=%u entry=%u x=%.3f y=%.3f z=%.3f",
                actor->GetMapId(), boss->GetEntry(), here.x, here.y, here.z);
            return {"pullhere stored for the current target"};
        }

        // Explicit scenario login must work with RandomBotAutologin=0: rndbot add
        // only enqueues AddRandomBot and cannot start that disabled scheduler.
        if ((args.size() == 6 || args.size() == 11) && args[0] == "bosslogin")
        {
            if (master || !sPlayerbotAIConfig.simMode) return {"boss scene login requires local SimMode console"};
            std::set<uint32> requested;
            for (size_t i = 1; i < args.size(); ++i)
            {
                uint32 const guid = uint32(atoi(args[i].c_str()));
                uint32 const account = sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(guid));
                char const* reason = nullptr;
                if (!guid) reason = "zero-guid";
                else if (!requested.insert(guid).second) reason = "duplicate-in-command";
                else if (!account) reason = "no-account";
                else if (!sPlayerbotAIConfig.IsInRandomAccountList(account)) reason = "account-not-random";
                else if (sRandomPlayerbotMgr.IsSpecQuarantinedCached(guid)) reason = "spec-quarantined";
                else if (playerbot::IsBotRecruitmentReserved(guid)) reason = "recruitment-reserved";
                if (!reason)
                {
                    for (auto const& run : s_dummies)
                        if (guid == run.guid || guid == run.healTankGuid || guid == run.tankRivalGuid) { reason = "active-measurement-member"; break; }
                }
                if (reason)
                {
                    sLog.outError("[BOSS-LOGIN-REFUSED] guid=%u account=%u reason=%s", guid, account, reason);
                    return {"boss scene login refuses duplicate/non-public/quarantined/reserved guid"};
                }
            }
            for (uint32 guid : requested)
                if (!FindPlayerAny(guid)) sRandomPlayerbotMgr.AddPlayerBot(guid, sObjectMgr.GetPlayerAccountIdByGUID(GuidOf(guid)));
            return {"boss scene five explicit login requests queued; await actual in-world acknowledgments"};
        }

        // Dedicated five-bot full native Boss fight. The old mechcheck remains
        // available as a single-ability diagnostic, never a full-fight substitute.
        if (args.size() == 3 && args[0] == "bossfight")
        {
            std::string const action = args[2];
            args[0] = "mechcheck";
            if (action == "status") args[2] = "states";
            else if (action == "stop") args[2] = "stopgroup";
            else if (action == "reset") args[2] = "resetgroup";
            else { args[2] = "boss"; args.push_back(action); }
        }

        if (args.size() >= 3 && args[0] == "mechcheck")
        {
            Player* actor = FindPlayerInWorld(uint32(atoi(args[1].c_str())));
            if (master || !actor || !actor->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(actor)
                || actor->GetPlayerbotAI()->HasRealPlayerMaster() || actor->IsBeingTeleported())
                messages.push_back("mechcheck requires console and an in-world public fixed-gear bot in local SimMode");
            else if (args.size() == 3 && (args[2] == "malacrasssetup" || args[2] == "malacrasspeek"))
                messages.push_back(simmechanic::MalacrassScene(actor, args[2] == "malacrasssetup"));
            else if (args[2] == "stage" || args[2] == "stageclean" || args[2] == "raidstage" || args[2] == "raidstageclean" || args[2] == "roadstageclean")
            {
                bool const karazhan = args[2] == "raidstageclean";
                bool const eagleRoad = args[2] == "roadstageclean";
                bool const zulAman = args[2] == "raidstage";
                bool const clean = args[2] == "stageclean" || karazhan || eagleRoad;
                size_t const end = (karazhan || zulAman || eagleRoad) ? 17u : 12u;
                bool const savedRaid = zulAman && args.size() == end + 1u;
                if ((!savedRaid && args.size() != end + (clean ? 1u : 0u))
                    || ((clean || savedRaid) && !atoi(args[end].c_str()))
                    || (args[4] != "normal" && args[4] != "heroic")
                    || (zulAman && (args[3] != "568" || args[4] != "normal"))
                    || (eagleRoad && (args[3] != "568" || args[4] != "normal" || args[end] != "24549"))
                    || (karazhan && (args[3] != "532" || args[4] != "normal"
                        || (args[end] != "16457" && args[end] != "15691" && args[end] != "16524" && args[end] != "15690" && args[end] != "15688" && args[end] != "17225"))))
                    messages.push_back("mechcheck leader stage[clean]|raidstage|raidstageclean|roadstageclean map normal|heroic x y z remaining_members [boss; raidstage: saved_instance]");
                else
                {
                    std::vector<Player*> members = { actor };
                    for (size_t i = 8; i < end; ++i) members.push_back(FindPlayerInWorld(uint32(atoi(args[i].c_str()))));
                    messages.push_back(simmechanic::Stage(members, uint32(atoi(args[3].c_str())),
                        args[4] == "heroic" ? DUNGEON_DIFFICULTY_HEROIC : DUNGEON_DIFFICULTY_NORMAL,
                        float(atof(args[5].c_str())), float(atof(args[6].c_str())), float(atof(args[7].c_str())), clean ? uint32(atoi(args[end].c_str())) : 0,
                        savedRaid ? uint32(atoi(args[end].c_str())) : 0));
                }
            }
            else
                messages.push_back(simmechanic::Handle(actor, args));
            return messages;
        }

        // Console-only, SimMode-only native resurrection fixture. Never enabled on production.
        if (args.size() >= 4 && args[0] == "rescheck")
        {
            Player* caster = FindPlayerInWorld(uint32(atoi(args[1].c_str())));
            Player* patient = FindPlayerInWorld(uint32(atoi(args[2].c_str())));
            if (master || !caster || !patient || caster == patient
                || !caster->GetPlayerbotAI() || !patient->GetPlayerbotAI()
                || !playerbot::UsesFixedBotGear(caster) || !playerbot::UsesFixedBotGear(patient)
                || caster->GetPlayerbotAI()->HasRealPlayerMaster() || patient->GetPlayerbotAI()->HasRealPlayerMaster()
                || caster->IsInCombat() || patient->IsInCombat()
                || caster->IsBeingTeleported() || patient->IsBeingTeleported())
            {
                sLog.outError("[RESCHECK-REJECT] console=%u caster=%u patient=%u cFixed=%u pFixed=%u cMaster=%u pMaster=%u cCombat=%u pCombat=%u cTeleport=%u pTeleport=%u",
                    uint32(!master), uint32(caster != nullptr), uint32(patient != nullptr),
                    uint32(caster && playerbot::UsesFixedBotGear(caster)), uint32(patient && playerbot::UsesFixedBotGear(patient)),
                    uint32(caster && caster->GetPlayerbotAI() && caster->GetPlayerbotAI()->HasRealPlayerMaster()),
                    uint32(patient && patient->GetPlayerbotAI() && patient->GetPlayerbotAI()->HasRealPlayerMaster()),
                    uint32(caster && caster->IsInCombat()), uint32(patient && patient->IsInCombat()),
                    uint32(caster && caster->IsBeingTeleported()), uint32(patient && patient->IsBeingTeleported()));
                messages.push_back("rescheck requires console and two idle public fixed-gear bots in local SimMode");
                return messages;
            }
            std::string const mode = args[3];
            if (mode == "setup" && caster->IsAlive() && patient->IsAlive())
            {
                caster->RemoveFromGroup(); patient->RemoveFromGroup();
                Group* group = new Group();
                bool ok = group->AddLeaderInvite(caster);
                if (ok)
                {
                    group->RemoveInvite(caster);
                    ok = group->Create(caster->GetObjectGuid(), caster->GetName());
                }
                if (!ok) { delete group; messages.push_back("rescheck group creation failed"); return messages; }
                sObjectMgr.AddGroup(group);
                group->AddMember(patient->GetObjectGuid(), patient->GetName());
                float const distance = args.size() > 4 ? float(atoi(args[4].c_str())) : 6.0f;
                if (distance < 2 || distance > 60) { messages.push_back("rescheck distance must be 2..60"); return messages; }
                caster->TeleportTo(1, DUMMY_SPOT_X, DUMMY_SPOT_Y, DUMMY_SPOT_Z, 0);
                patient->TeleportTo(1, DUMMY_SPOT_X + distance, DUMMY_SPOT_Y, DUMMY_SPOT_Z, 0);
            }
            else if (mode == "kill" && patient->IsAlive() && caster->IsInMap(patient))
            {
                Unit::DealDamage(patient, patient, patient->GetHealth(), nullptr, INSTAKILL, SPELL_SCHOOL_MASK_NORMAL, nullptr, false);
            }
            else if (mode == "ghost" && !patient->IsAlive())
            {
                WorldPacket packet(CMSG_REPOP_REQUEST, 1); packet << uint8(0);
                patient->GetSession()->HandleRepopRequestOpcode(packet);
            }
            else if (mode == "resume")
                patient->GetPlayerbotAI()->ChangeStrategy("+dead", BotState::BOT_STATE_DEAD);
            else if (mode == "unmount")
                caster->GetPlayerbotAI()->Unmount();
            if (caster->IsBeingTeleported() || patient->IsBeingTeleported())
            { messages.push_back("rescheck setup teleport pending; use state after acknowledgment"); return messages; }
            auto* context = caster->GetPlayerbotAI()->GetAiObjectContext();
            ObjectGuid const selectedGuid = context->GetValue<ObjectGuid>("party member to resurrect")->Get();
            Unit* selected = caster->GetPlayerbotAI()->GetUnit(selectedGuid);
            char const* spell = caster->getClass() == CLASS_PRIEST ? "resurrection" :
                caster->getClass() == CLASS_PALADIN ? "redemption" :
                caster->getClass() == CLASS_SHAMAN ? "ancestral spirit" : "rebirth";
            Action* action = context->GetAction(spell);
            SpellCastResult check = SPELL_CAST_OK;
            caster->GetPlayerbotAI()->CanCastSpell(spell, patient, 0, nullptr, false, false, false, &check);
            sLog.outError("[RESCHECK-CAST] mounted=%u shadowform=%u result=%u",
                uint32(caster->IsMounted()), uint32(caster->HasAura(15473)),
                uint32(check));
            sLog.outError("[RESCHECK] caster=%u patient=%u state=%u ghost=%u request=%u distance=%.1f sameMap=%u selected=%u spell=%s id=%u useful=%u possible=%u casterCombat=%u patientCombat=%u casting=%u",
                caster->GetGUIDLow(), patient->GetGUIDLow(), uint32(patient->GetDeathState()),
                uint32(patient->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST)), uint32(patient->isRessurectRequested()),
                caster->GetDistance(patient), uint32(caster->IsInMap(patient)), selected ? selected->GetGUIDLow() : 0,
                spell, context->GetValue<uint32>("spell id", spell)->Get(), uint32(action && action->isUseful()),
                uint32(action && action->isPossible()), uint32(caster->IsInCombat()), uint32(patient->IsInCombat()),
                uint32(caster->IsNonMeleeSpellCasted(false)));
            messages.push_back("rescheck snapshot recorded");
            return messages;
        }

        if (args.size() >= 2 && args[0] == "verifybot")
        {
            Player* p = FindPlayerInWorld(uint32(atoi(args[1].c_str())));
            if (!p || !p->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(p)
                || p->GetPlayerbotAI()->HasRealPlayerMaster() || p->IsInCombat() || p->IsBeingTeleported())
            {
                messages.push_back("verifybot requires an idle public bot in this local simulation");
                return messages;
            }
            std::string const action = args.size() > 2 ? args[2] : "state";
            uint32 naked = 0;
            if (action == "naked")
            {
                for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
                    if (p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                    {
                        WorldPacket packet(CMSG_AUTOSTORE_BAG_ITEM, 3);
                        packet << uint8(INVENTORY_SLOT_BAG_0) << slot << uint8(NULL_BAG);
                        p->GetSession()->HandleAutoStoreBagItemOpcode(packet);
                    }
                for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
                    if (p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)) ++naked;
                sLog.outError("[VERIFYBOT] guid=%u stripped_remaining=%u", p->GetGUIDLow(), naked);
            }
            if (action == "repair" || action == "naked" || action == "spec")
            {
                std::string error;
                playerbot::BotSpecialization const* spec = action == "spec" && args.size() > 3
                    ? playerbot::FindBotSpecialization(args[3]) : playerbot::GearSpecialization(p);
                bool const ok = spec && playerbot::ApplyBotSpecialization(p, *spec, error);
                sLog.outError("[VERIFYBOT] guid=%u action=%s ready=%u error=%s", p->GetGUIDLow(), action.c_str(), uint32(ok), error.c_str());
                messages.push_back(ok ? "verifybot specialization/gear ready" : "verifybot repair failed: " + error);
            }
            // Local five-bot staging only. Use known, ordinary friendly spells:
            // no aura injection, triggered casts, resources or cooldown resets.
            if (action == "partybuff" && args.size() == 5)
            {
                Player* ally = FindPlayerInWorld(uint32(atoi(args[3].c_str())));
                uint32 const id = uint32(atoi(args[4].c_str()));
                if (!ally || !p->GetGroup() || p->GetGroup() != ally->GetGroup()
                    || p->GetGroup()->GetMembersCount() != 5 || !p->IsInMap(ally)
                    || !p->GetMap()->IsDungeon() || p->GetMap()->IsRaid() || !p->HasSpell(id)
                    || !p->IsAlive() || !ally->IsAlive()) return messages;
                for (GroupReference* ref = p->GetGroup()->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* member = ref->getSource();
                    if (!member || !member->GetPlayerbotAI() || !playerbot::UsesFixedBotGear(member)
                        || member->IsInCombat() || member->IsBeingTeleported()
                        || member->GetPlayerbotAI()->HasRealPlayerMaster()) return messages;
                }
                switch (id)
                {
                    case 25389: case 25312: case 25433: case 26990: case 27126:
                    case 25392: case 32999: case 39374: case 26991: case 27127:
                    case 25431: case 27124: case 30482: case 28189: case 9634: case 33736: case 27044:
                        if (p->IsNonMeleeSpellCasted(false)) break;
                        if ((id == 26990 || id == 26991) && p->HasAura(9634))
                            p->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);
                        p->SetStandState(UNIT_STAND_STATE_STAND);
                        p->CastSpell(ally, id, TRIGGERED_NONE);
                        break;
                    default: break;
                }
            }
            if (action == "drink")
            {
                p->SetPower(POWER_MANA, p->GetMaxPower(POWER_MANA) / 20);
                Event recovery("simulation verification");
                bool const ok = p->GetPlayerbotAI()->DoSpecificAction("drink", recovery, true);
                messages.push_back(ok ? "verifybot drinking started" : "verifybot drinking did not start");
            }
            uint32 slots = 0;
            for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
                if (p->GetItemByPos(INVENTORY_SLOT_BAG_0, slot)) ++slots;
            std::string buffs;
            for (auto const& entry : p->GetSpellAuraHolderMap())
                if (entry.second && !entry.second->IsDeleted() && entry.second->IsPositive())
                    buffs += std::to_string(entry.second->GetId()) + ",";
            sLog.outError("[VERIFYBOT] guid=%u equipped=%u mana=%u/%u stand=%u drinking=%u hpExact=%u/%u buffs=%s",
                p->GetGUIDLow(), slots, p->GetPower(POWER_MANA), p->GetMaxPower(POWER_MANA),
                uint32(p->getStandState()), uint32(ai::refreshment::Drinking(p)),
                p->GetHealth(), p->GetMaxHealth(), buffs.empty() ? "-" : buffs.c_str());
            return messages;
        }

        if (args.empty() || args[0] == "status")
        {
            uint32 active = 0;
            for (auto const& run : s_dummies)
                if (!run.reported) ++active;
            messages.push_back("假人测量=" + std::to_string(active)
                + "，角色制备=" + (s_prepare.active ? "运行中" : "空闲"));
            messages.push_back("可用命令: prepare / dummy / dummyall / dummy-stop / arms / armsfile / profile / bosslogin / bossfight / mechcheck / rescheck / verifybot / pullhere / dpsx");
            return messages;
        }

        // [2026-10-26 站长口径] **DPS 仇恨门豁免**的游戏内管理命令（写库 + 原地刷新内存）：
        //   .rndbot sim dpsx add            → 把**你当前选中的怪**加进当前地图的豁免表
        //   .rndbot sim dpsx del            → 把当前选中的怪移出
        //   .rndbot sim dpsx add <entry>    → 手动指定 entry（选中不是怪时用）
        //   .rndbot sim dpsx list [map]     → 列出（map 省略 = 你当前地图）
        //   命中表里的 (map, entry)：DPS 不必等坦克仇恨即可开打（Protean Spawn 这类必须尽快杀的怪）。
        if (!args.empty() && args[0] == "dpsx")
        {
            if (args.size() < 2)
            {
                messages.push_back("用法：.rndbot sim dpsx add|del [entry]（省略 entry = 当前选中的怪）| list [map]");
                return messages;
            }

            if (args[1] == "list")
            {
                uint32 mapId = (args.size() >= 3) ? uint32(atoi(args[2].c_str()))
                                                  : (master ? master->GetMapId() : 0);
                uint32 cnt = 0;
                if (auto qr = mapId
                        ? WorldDatabase.PQuery("SELECT `map`,`entry`,`note` FROM ai_playerbot_boss_rule WHERE kind='exempt' AND enabled=1 "
                                               "AND `map`=%u ORDER BY `entry`", mapId)
                        : WorldDatabase.PQuery("SELECT `map`,`entry`,`note` FROM ai_playerbot_boss_rule WHERE kind='exempt' AND enabled=1 "
                                               "ORDER BY `map`,`entry`"))
                {
                    do
                    {
                        Field* f = qr->Fetch();
                        messages.push_back("dpsx map=" + std::to_string(f[0].GetUInt32())
                            + " entry=" + std::to_string(f[1].GetUInt32())
                            + " " + f[2].GetCppString());
                        ++cnt;
                    } while (qr->NextRow());
                }
                if (!cnt)
                    messages.push_back("dpsx: 空" + (mapId ? ("（map=" + std::to_string(mapId) + "）") : ""));
                return messages;
            }

            // map：默认 = 发起命令的人所在地图
            uint32 const mapId = master ? master->GetMapId() : 0;

            // entry：显式给了就用；否则取"当前选中的目标"
            uint32 entry = 0;
            if (args.size() >= 3)
                entry = uint32(atoi(args[2].c_str()));
            if (!entry && master)
            {
                if (Unit* sel = master->GetMap()->GetUnit(master->GetSelectionGuid()))
                    if (sel->GetTypeId() == TYPEID_UNIT)
                        entry = sel->GetEntry();
            }
            if (!mapId || !entry)
            {
                messages.push_back("dpsx: 取不到目标——先用鼠标选中一只怪，或写成 .rndbot sim dpsx add <entry>");
                return messages;
            }

            if (args[1] == "add")
            {
                WorldDatabase.DirectPExecute("REPLACE INTO ai_playerbot_boss_rule (kind,params,`map`,`entry`,`note`) "
                    "VALUES ('exempt',JSON_OBJECT(),%u,%u,'%s 由 GM 命令添加')", mapId, entry, master ? master->GetName() : "GM");
                dpsexempt::Reload();
                messages.push_back("dpsx: 已加入 map=" + std::to_string(mapId) + " entry=" + std::to_string(entry)
                    + "（DPS 不必等坦克仇恨即可开打）");
            }
            else if (args[1] == "del")
            {
                WorldDatabase.DirectPExecute("DELETE FROM ai_playerbot_boss_rule WHERE kind='exempt' AND `map`=%u AND `entry`=%u",
                    mapId, entry);
                dpsexempt::Reload();
                messages.push_back("dpsx: 已移除 map=" + std::to_string(mapId) + " entry=" + std::to_string(entry));
            }
            else
                messages.push_back("用法：.rndbot sim dpsx add|del [entry]（省略 entry = 当前选中的怪）| list [map]");
            return messages;
        }

        // [2026-10-26 站长口径] 卡视野点库：离线把"贴墙 + 本图怪看不见"的点批量算好写库，
        //   战斗时只做"取最近点 + 现场复核"，不再现场盲扫。

        if (args[0] == "profile")
        {
            messages.push_back(BuildBotProfiles());
            return messages;
        }

        if (args[0] == "prepare")
        {
            uint32 count = args.size() > 1 ? uint32(atoi(args[1].c_str())) : 20;
            if (count < 1) count = 1;
            if (count > 1000) count = 1000;   // [站长 2026-10-20] 每批 1000 个空壳
            StartPrepare(count, messages);
            // [2026-11-02] `.rndbot sim prepare <n> keep` ⇒ 制备完不下线，留在线上供 start 直接组队。
            if (args.size() > 2 && args[2] == "keep")
            {
                s_prepare.keepOnline = true;
                messages.push_back("prepare keep=1：制备完成后保持在线（开图时不再重复登录）");
            }
            return messages;
        }

        if (args[0] == "dummy")
        {
            // .bot sim dummy <spec> [targets=1] [seconds=120] [pinnedGuid=0] [respec=1] [lowHpDummy=0]
            if (args.size() < 2)
            {
                messages.push_back("用法：.bot sim dummy <spec> [targets=1] [seconds=120] [pinnedGuid=0] [respec=1] [lowHpDummy=0]；"
                    "spec = fire/frost/arcane/arms/fury/combat/assassination/bm/marks/affliction/destro/enhance/elemental/feral/balance/ret/shadow");
                return messages;
            }
            uint32 targets = args.size() > 2 ? uint32(atoi(args[2].c_str())) : 1;
            uint32 seconds = args.size() > 3 ? uint32(atoi(args[3].c_str())) : 120;
            uint32 pinBot = args.size() > 4 ? uint32(atoi(args[4].c_str())) : 0;
            // 第 6 个参数仅保留 respec=0 的兼容位置；不存在 FSM/legacy 行为对照。
            bool const respec = !(args.size() > 5 && atoi(args[5].c_str()) == 0);
            bool const lowHp = args.size() > 6 && atoi(args[6].c_str()) != 0;
            StartDummy(messages, args[1], targets, seconds, pinBot, respec, lowHp);
            return messages;
        }

        if (args[0] == "arms")
        {
            if (args.size() < 4)
            {
                messages.push_back("用法：.rndbot sim arms <targets> <seconds> <spec[:label]:key=value|spec[@]> [...]"
                    "（同专精可开多个臂，各占一堆、同批并行；批级选项 arms_max=N / same_spec_max=M）");
                return messages;
            }
            uint32 targets = uint32(atoi(args[1].c_str()));
            uint32 seconds = uint32(atoi(args[2].c_str()));
            std::vector<std::string> arms(args.begin() + 3, args.end());
            StartArms(messages, arms, targets, seconds);
            return messages;
        }

        // [2026-10-31] 控制台命令行走的是 CliRunnable 的 fgets(commandbuf[256]) ⇒ 一行最多 255 字符。
        //   组合搜索一个臂要带 10 组 k=v（约 200 字符），17 个臂要 3.4KB，直接发命令必然被截断
        //   （实测 17 臂只解析到 2 个、第二个 label 还被砍了一半）⇒ 参数改从**文件**读：
        //   `.rndbot sim armsfile <targets> <seconds> <path>`，文件每行一个 `spec:k=v,...`（# 开头跳过）。
        if (args[0] == "armsfile")
        {
            if (args.size() < 4)
            {
                messages.push_back("用法：.rndbot sim armsfile <targets> <seconds> <file>"
                    "（文件每行一个 spec:key=value,... 或 spec:@；带标签写 spec:label:k=v,...（同名专精可多臂），"
                    "或写成 spec:k=v,...,label=xxx；批级选项单独一行：arms_max=N / same_spec_max=M（默认 4）；"
                    "# 开头为注释；"
                    "治疗实测写 holy:heal_test=1,heal_dps=500；"
                    "坦克实测写 prot:tank_test=1,tank_test_adds=2[,tank_test_dps=1]，熊德写 bear:…）");
                return messages;
            }
            uint32 targets = uint32(atoi(args[1].c_str()));
            uint32 seconds = uint32(atoi(args[2].c_str()));
            std::ifstream in(args[3].c_str());
            if (!in)
            {
                messages.push_back("armsfile: 打不开文件 " + args[3]);
                return messages;
            }
            std::vector<std::string> arms;
            std::vector<uint32> pins;      // 与 arms 一一对应：0 = 自动挑 bot
            std::string line;
            while (std::getline(in, line))
            {
                // 去 CR/前后空白
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
                    line.pop_back();
                size_t const b = line.find_first_not_of(" \t");
                if (b == std::string::npos) continue;
                line = line.substr(b);
                if (line.empty() || line[0] == '#') continue;
                // 可选固定 bot：`spec|<guid>|k=v,...`（没有 '|' 就是老格式 `spec:k=v,...`）
                size_t const p1 = line.find('|');
                if (p1 != std::string::npos)
                {
                    std::string const spec = line.substr(0, p1);
                    size_t const p2 = line.find('|', p1 + 1);
                    uint32 const guid = uint32(atoi(line.substr(p1 + 1,
                        p2 == std::string::npos ? std::string::npos : p2 - p1 - 1).c_str()));
                    std::string const params = (p2 == std::string::npos) ? "@" : line.substr(p2 + 1);
                    arms.push_back(spec + ":" + params);
                    pins.push_back(guid);
                }
                else
                {
                    arms.push_back(line);
                    pins.push_back(0);
                }
            }
            if (arms.empty())
            {
                messages.push_back("armsfile: 文件里没有臂 " + args[3]);
                return messages;
            }
            StartArms(messages, arms, targets, seconds, pins);
            return messages;
        }

        if (args[0] == "dummyall")
        {
            uint32 targets = args.size() > 1 ? uint32(atoi(args[1].c_str())) : 1;
            uint32 seconds = args.size() > 2 ? uint32(atoi(args[2].c_str())) : 60;
            StartDummyAll(messages, targets, seconds);
            return messages;
        }

        if (args[0] == "dummy-stop")
        {
            for (auto& d : s_dummies)
            {
                Player* bot = FindPlayerAny(d.guid);
                ReportDummy(d, bot, "stopped");
            }
            s_dummies.clear();
            messages.push_back("假人场景已全部停止");
            return messages;
        }

        messages.push_back("旧全本仿真及离线路线工具已移除；使用 sim status 查看现行诊断命令。");
        return messages;
    }

    // -----------------------------------------------------------------------
    void Update()
    {
        pvp_lab_native::Tick();
        TickPrepare();
        TickDummies(Now());
    }

    // [2026-11-06] 招募与仿真互斥（见 SimScenario.h）：只回答"当前"占用，不封历史名单。
    bool IsBotReserved(unsigned int guid)
    {
        if (!guid)
            return false;
        if (simmechanic::Probes().count(guid))
            return true;

        for (auto const& d : s_dummies)
        {
            if (d.reported)
                continue;
            if (d.guid == guid || d.pinnedGuid == guid || d.healTankGuid == guid || d.tankRivalGuid == guid)
                return true;
        }

        return false;
    }

}
