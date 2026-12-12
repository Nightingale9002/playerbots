# PlayerBots 离线回归

## 多目标单种 DoT 与毁灭术团队方向

从模块根目录运行 `python3 tests/CombatDecisionLayersTest.py`、`python3 tests/ShadowDotTimingTest.py --negative-controls` 和 `python3 tests/WarlockTeamPolicyTest.py --negative-controls`。

输出层夹具直接抽取专精 DoT 档案和共享预铺执行器，覆盖五种专精、当前目标参与、前五目标上限、逐怪仇恨、已有自己 DoT 跳过与原生施法拒绝后继续下一只。暗牧夹具同时执行实际单目标时间轮，检查多目标预铺不被当前目标触的期限阻塞，并以恢复旧阻塞条件作负对照。术士夹具执行实际团队配置判据、填充法术、宠物选择与两处准备入口：同套毁灭天赋按织影/灼烧/其他强化暗影箭术士选择方向，填充与牺牲宠物一致，错误增益仅脱战替换并重新等待宠物成熟；恢复“已有牺牲决定填充”的旧实现会失败。

三项使用 ASan/UBSan；团队成员、天赋、光环、威胁与施法结果是显式输入，不代表游戏内 DPS、易伤覆盖率或副本实测。群攻夹具 `IllhoofAoeTest.py`、`IgnoreAoeAdmissionTest.py` 复用真实单种 DoT 档案。

## 全专精爆发与消仇恨时间轴

在本地 WSL 的 PlayerBots 模块根目录执行：

```sh
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -fno-pie -no-pie -I. tests/CombatCooldownPolicyTest.cpp -o /tmp/combat-cooldown-policy
/tmp/combat-cooldown-policy
python3 tests/CombatCooldownRuntimeTest.py --output-dir /tmp/combat-cooldown-runtime
```

纯策略测试含独立小步数值参照，检查击杀时间、缺口/到线时间、短战保留大牌、完整 15–20 秒窗口而非仅起手余量、可用消仇恨衔接、暂停段 DoT、无坦克增长、威胁下降/HP 回升/时钟回绕和免疫提前结束。集成测试直接编译完整 `CombatCooldowns.cpp` 与抽取的实际 `TickPlannedBurst()`，按真实专精枚举和学会技能覆盖九职业 27 专精及熊坦职责，检查共同准入、输出执行、资源/保命保留、碎裂单场预算、跨目标隔离、隐身等待、冰箱不清仇恨/提前取消、低温限制和实际重置后的第二次冰箱。重置筛选与抽取的核心急冷/准备就绪/伺机待发谓词对照。

两项均使用 ASan/UBSan。世界、原生施法结果与 DBC 数值是显式夹具；结果不证明游戏内 DPS、真实机制或全职业实战表现。完整本地构建仍须另外执行。

## 莫加尔误导分工与远程首领禁攻

从模块根目录运行 `python3 tests/MaulgarCombatPolicyTest.py`。测试包含生产 `MaulgarTargetPolicy.h`，逐字抽取候选伤害目标、普通攻击准入、法术准入前缀、起手角色分配、原生进战观察与AI等待门，以 ASan/UBSan 检查近战及猎人宠物禁攻18835/18832（含次级命中）、其他目标和已有免疫/保护不变、三个实体坦仅接收误导、三猎人各自分工、双术士保留，以及实体坦无开怪步骤时的进战观察；真人主T由 bot 驱动读秒时，真人无起手 step、误导接收者仍是真人、原生进战才记录，真人猎人也不进 bot 起手调度。夹具包含232项断言。

角色、世界对象、事件与时钟为显式接口桩；法术准入只执行禁攻所在前缀。测试不证明导航安全、实际误导仇恨/弹道、原生战斗标记传播或一秒同步。`--compile-only` 仅编译夹具，不执行断言。

## 邪蹄小鬼群伤

从模块根目录运行 `python3 tests/IllhoofAoeTest.py`。测试抽取生产 `DpsFsm.cpp → TryEncounterAddAoe()`，以 ASan/UBSan 检查多职业和多术士互不占用群伤窗口、移除人工8秒限频后由读条/GCD控制施放，以及小鬼双阈值、锁链优先、策略开关、移动和失败施法。`--source` 可指定旧版 DpsFsm.cpp 作负对照。

世界对象、技能可用性和施法结果采用接口桩；测试不证明实际伤害、种子爆炸、仇恨预算或完整邪蹄战斗。小鬼仇恨豁免另由角色库 `20261126_illhoof_imp_threat.sql` 设置，Boss本体仍受原仇恨门控制。

## Boss 多坦带位分配

从模块根目录运行 `python3 tests/BossTankAssignmentTest.py`。测试直接执行生产固定座位分配、换坦后的座位/路径交接、带位执行条件和圣女唤醒返程归属，以 ASan/UBSan 覆盖持怪坦优先、内圈超员、主副坦交换、旧路径失效、两种坦克更新顺序，以及非坦克/团外目标不接管。旧分配丢失持怪坦的输入作为负对照。地图路径与移动接口采用桩，不代表游戏带位验收。

## 职业救急、移动抢占与跨目标抢救

从 PlayerBots 模块根目录运行：

```sh
g++ -std=c++17 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -fno-pie -no-pie -I. tests/EmergencyFsmPolicyTest.cpp -o /tmp/emergency-policy-test
/tmp/emergency-policy-test
python3 tests/EmergencyExecutionTest.py
```

`EmergencyFsmPolicyTest.cpp` 直接测试生产计划器和抢救时序判据，穷举 3,670,016 个职业/输入组合检查容量、去重和脱战门禁，并覆盖满血冰环/闪避、队友救援和控制打断优先级。
`EmergencyExecutionTest.py` 逐字提取生产目标扫描、原生施法准入、抢占、救急辅助技能与跨目标治疗函数，以 ASan/UBSan 检查追击/射程/免疫/LOS、队友宠物、单怪防御冰环不受仇恨门阻挡、控制保护、未接战怪保护、可用替代技能才中断、移动不被瞬发夺走、自然迅捷/神恩术后续治疗、治疗引导不因低血无条件取消，以及当前病人更危急或群疗已覆盖时保留原读条。

世界对象、DBC、法术结果和伤害采样均为显式接口桩；这些测试不证明真实技能命中、驱散生效、递减、导航或副本死亡率。完整模块仍需本地 WSL 构建，游戏效果需另行实测。

治疗选人和读条保护另运行 `python3 tests/HealerTargetPriorityTest.py`。67项检查中62项实际执行抽取的生产函数、5项为静态接入检查，覆盖需照顾的坦克优先于治疗/DPS/宠物、既有HoT与显式治疗职责、保留有用坦克读条及确有时序收益才抢占。目标收集、技能可用性和命中采用接口桩；不代表真实治疗吞吐或游戏生存率。

## 凯尔萨斯凤凰仇恨与近战避让

从模块根目录运行 `python3 tests/KaelthasPhoenixPolicyTest.py`。C++17 ASan/UBSan执行1307次断言，覆盖生产凤凰/蛋归属、坦克持续目标、远程60%转火、Boss清场门、近战安全位置准入及Burn角色掩码。`TankFocusTarget()` 实际执行；完整FSM的目标入口、状态分支、嘲讽与无敌限制为单独抽取的生产片段，另有4项静态接入检查。世界对象、近战可达和动作接口使用显式桩，不证明实际仇恨、导航、技能生效或原生P2稳定性。

## 当前攻击目标接敌移动

从 PlayerBots 模块根目录运行 `python3 tests/ApproachMovementTest.py`。
测试抽取真实 `ShouldControlThreat()`、核心灰怪等级判据、接敌准入、障碍扫描、路径复核和站位求解函数，以 ASan/UBSan 验证野外普通怪、灰怪、单人及无活坦克队伍复用现有豁免；同级副本怪有活坦克、控制保护、其他怪物、危险区和失败寻路仍阻挡。地图对象、准备/攻击保护依赖和导航采用可控夹具，不等同真实 map530 游戏验收。

## 输出、免疫与爆发回归

从核心仓库根目录运行（这些测试和核心预览接口一起维护）：

```sh
python3 dev/tests/bot_output_fixture.py
g++ -std=c++17 -Wall -Wextra -Werror -O2 -Isrc/modules/PlayerBots dev/tests/arcane_fill_policy.cpp -o /tmp/arcane-fill-policy
/tmp/arcane-fill-policy
g++ -std=c++17 -Wall -Wextra -Werror -O2 -Isrc/modules/PlayerBots dev/tests/curator_burst_policy.cpp -o /tmp/curator-burst-policy
/tmp/curator-burst-policy
```

三项分别编译真实控制头/提取的实际FSM免疫与估算函数（明确mock单位/DBC/地图，含UBSan），直接测试生产伤害评分公式、直接测试生产Boss三态策略。覆盖单体免疫阻止原生施法、AOE全免疫/混合目标、模板和实时伤害免疫、唤醒读条/引导/光环、治疗与回蓝不误封及输出物品保留冷却。它们不是实际装备DPS测量，不模拟完整职业循环或真实Boss战；游戏验收仍需单独运行。

无限物品施法另运行 `python3 tests/ItemUseAdmissionTest.py` 和 `python3 tests/FsmStrategyActionsTest.py`。两者以 ASan/UBSan 执行提取的核心物品准入、实际使用与反应分派函数，检查真实物品/无限物品的策略一致性、普通法术继续受山鹰限制、物品仍遵守目标与爆发限制，以及连续失败不抢断读条、控制维护不被普通补给抢占。世界、原生冷却/距离结果和施法槽切换是显式接口桩；不替代 DBC 或游戏内验收。

## 爆炸移动与烈焰花环

从 PlayerBots 模块根目录运行：

```sh
g++ -std=c++17 -Wall -Wextra -Werror -O2 -I. tests/ExplosionMovementPolicyTest.cpp -o /tmp/explosion-movement-test
/tmp/explosion-movement-test
python3 tests/EncounterMovementLockTest.py
```

`ExplosionMovementPolicyTest.cpp` 直接测试生产 `ExplosionMovementPolicy.h → Decide()/DepartureDue()`，覆盖安全半径边界、整个读条期间安全区外等待、技能结束回位，以及按路径长度/跑速/减速提前出发。`EncounterMovementLockTest.py` 用小型地图/队伍接口桩编译真实 `EncounterSpreadPolicy.h → MovementLockRules()` 和 `EncounterMovementLock.h → Active()`，ASan/UBSan覆盖施法开始、真人队友中花环、跨实例隔离、死亡/离世界、Boss重置/死亡、光环消失和其他技能或Boss不误锁。核心转向失败及位移锁回归从核心根目录运行 `python3 dev/tests/facing_movement_lock.py`。

这些是生产判据的离线验证，不模拟真实移动生成器、服务端强制位移、导航或完整Boss时间轴；不等同花环期间零主动位移、爆炸免伤及王子及时出圈的游戏验收。

## Boss 拉位模型回归

从 PlayerBots 模块根目录运行：

```sh
g++ -std=c++17 -Wall -Wextra -Werror -O2 -I. tests/BossPullGeometryTest.cpp -o /tmp/boss-pull-test
/tmp/boss-pull-test
```

测试直接调用生产 [BossPullGeometry.h](<../playerbot/BossPullGeometry.h>)，覆盖Boss未到位时坦克不能先入座、失仇恨/施法/追击距离不可用时等待、Boss移动时不能入座、所有方向的坦克安全座位边界，以及72种当前2码容差闭环模型（两种追击距离、12个方向、3种初始偏差）。模拟包含一秒移动重发节流和施法中断，每个场景需最终稳定20秒。模型只模拟追击迟滞与移动，不模拟真实navmesh、Boss AI、移动所有权或网络，不作为真实圣女战斗验收。

已知限制：`BOSS_PULL_TIGHT=1 /tmp/boss-pull-test` 是额外0.5码容差压力复现，目前有场景不收敛、返回1。当前数据库仍是2码，没有因本次改动收紧容差；不得把普通模型通过解释为已支持任意更小容差。真实游戏的Boss停靠误差仍待本地战斗日志测量。

## 德莉希亚多目标控制匹配

从 PlayerBots 模块根目录运行：

```sh
g++ -std=c++17 -Wall -Wextra -Werror -O2 -I. tests/DelrissaControlPolicyTest.cpp -o /tmp/delrissa-control-test
/tmp/delrissa-control-test
```

测试直接调用生产 DelrissaControlPolicy.h → MatchControls()，用独立整数枚举 oracle 核对最大不同目标数与次级质量。穷举全部 65,536 个四对四可行图的两组权重（含负权），另测 10,000 个 0–8 控制槽随机图和越界边，共 141,072 例。测试保证同一控制槽不会重复分配；不模拟技能命中、递减、徽章解控、职业循环或原生 Boss 战斗。

运行 `python3 tests/DelrissaAdmissionPerfTest.py`，以 ASan/UBSan 执行生产 `Rank()`、`Leader()`、`Current()` 与 `AssignedControl()`。3 万次无关目标准入应为零规划调用；另检查八种随从的控制指派、无效请求与原有 250ms 缓存刷新。`--source-file` 可指定修复前头文件作负对照。世界对象和 `Build()` 是显式接口桩，计数只证明无关目标不再进入规划器，不代表真实扫图耗时、完整规划性能或游戏帧率。

当前遭遇执行器集成变形、恐惧、放逐、休眠、束缚亡灵、忏悔、致盲与制裁之锤；实际候选还受已学技能、目标类型、原生免疫、冷却和已有 DoT 约束。“最大”指这些已集成候选槽，不代表职业全技能覆盖。猎人冰冻陷阱只在目标已接近猎人时尝试脚下放置；远处目标的接近/触发调度尚未接入，召出陷阱 GO 不代表目标已经受控。

## 奥法 3+3 尾窗与手动 push

从 PlayerBots 模块根目录运行：

```sh
python3 tests/ArcaneTailWindowTest.py
python3 tests/PushOpeningTest.py
```

`ArcaneTailWindowTest.py` 抽取真实 `CastChecked()`、`ArcaneFrostBudgetMs()` 和 `TickArcaneMaintain()`，用明确的时钟、读条/GCD、资源与施法接口桩验证填充余量、三发上限、阈值内奥冲及临时失败后的下次决策重试。`--source` 可指定修复前源码进行负对照。

`PushOpeningTest.py` 抽取真实起手准入、职业前置、移动准入，以及命令请求、起手等待和战斗推进的对应条件片段。覆盖防骑/战士/熊的手动准入、防骑已有或缺失圣印、姿态/形态、目标有效性、自动拉怪保留准备门，以及 push 忽略闲置怪但仍检查导航、危险区域和竞技场边界。`--before-dir` 可指定四份修复前快照进行负对照。

两套测试用 UBSan 编译生产函数或条件片段；队伍、DBC、法术结果和路径环境是接口桩，不是完整命令链、真实导航或游戏内战斗验收。

## 妖术领主失控目标与优先击杀

运行 `python3 tests/MalacrassControlLossTest.py`。夹具以ASan/UBSan执行真实控制匹配、存活成员筛选、遭遇规划、保留控制/伤害保护和焦点分派：有补位者先补控（包括备用法师变羊接替野兽休眠），无补位者进入稳定击杀队列；仍在放逐免疫的怪等原生免疫到期后进入焦点。小鬼的ignore规则使坦克继续看Boss，DPS仍击杀小鬼。prio5目标在遭遇焦点刷新时保留，死亡后回到遭遇队列。世界、技能知识、控制可用性与攻击执行采用接口桩，不证明真实仇恨接管或战斗通过。`NeutralOrderedFocusTest.py`另覆盖图腾prio5/ignore29的候选准入、坦克排除与遭遇期间只接受明确优先目标的抢占筛选。

## 远程与治疗被近战追击

从 PlayerBots 模块根目录运行 `python3 tests/MeleeTargetEscapeTest.py`。

近身躲避与治疗切换另运行 `python3 tests/MeleeEscapeCastGateTest.py`。测试编译完整生产避让控制器、核心移动所有权和实际 FSM 返回分支，以 ASan/UBSan 覆盖连续 120 次移动启动失败时只取消初始读条、躲避持续占用普通施法、路线恢复后续走及安全后恢复治疗。也覆盖被放逐的已参战近战怪、接怪坦克区域、路线失效及较高优先地板/机制/座位；`--source` 可指定旧控制头作负对照。世界、追击范围、导航及样条启动采用显式桩，不证明真实寻路、治疗落地或完整副本通过。

测试用 ASan/UBSan 编译真实 `MeleeTargetEscape.h` 和核心移动所有权判据，验证当前攻击目标、8 码体积距离边界、治疗/远程角色、读条中断、多敌人拉开及单次地面路径。8 码避险优先于普通跟随/攻击，服从阵型、Boss 座位和机制站位：覆盖远程与治疗已站定时不启动避险、机制中途激活时释放旧避险路径，以及活跃移动和同轮静止占位双向仲裁。也检查失去追击目标时释放移动，以及障碍、危险区域、闲置怪、竞技场和原生位移限制的拒绝结果。另静态检查 `UpdateAI()` 中的入口排在治疗取消、跟随、FSM 生存、反应和读条等待之前。

夹具还执行真实 `UpdateAI()` 逃生分支及瞬发救急准入，检查 FSM/非 FSM 同次更新均尝试救急，冷却不可用时继续跑开，普通动作不能抢回移动。实际救急执行器另由 `EmergencyExecutionTest.py` 覆盖。

世界对象、角色、移动执行、技能结果和导航采用显式接口桩；不证明真实 navmesh 可达性、风筝效果或游戏内生存率。完整模块需本地 WSL 构建，实际战斗仍待游戏内验收。

## Pullback 收尾、自动攻击与控场分配

从模块根目录运行 `python3 tests/PullbackResumeCcTest.py`。

夹具编译真实脱战收尾函数、FSM 无目标与所有权条件、pullback 结束条件片段、共享控制目标选择器和 FSM 控制入口。检查旧移动所有权释放、拉怪结束动作调用、新待执行命令保留、无目标 DPS 交回普通选敌，以及 prio 4 优先于 3、排除 2/1/0、免疫与已有控制不阻塞其他候选。保留被魅惑队友的独立控制准入，并检查近身冰冻陷阱以猎人自身为施法目标。

测试使用 ASan/UBSan；队伍、法术、世界、移动与拉怪结束动作的接口是桩，不能替代真实战斗、自动攻击或陷阱触发验收。`--before-dir` 可指定修复前源码快照作负对照。

## 打断等级、队伍控制协同与萨满震击

从模块根目录运行 `python3 tests/InterruptCoordinationTest.py`。

夹具以 ASan/UBSan 编译生产 `PartyControl.h`、打断等级准入、施法目标选择器和原生目标准入中的对应条件。检查打断只接受 prio 3/4/5、高等级施法者优先于当前输出目标、原生队友/宠物控制读条与已有光环避免重复交技能，以及控制来不及落地时仍允许立即打断。读条取消或结束即释放，不对失败尝试增加固定占用时限；尚未命中且已脱离当前读条槽的飞行法术不在本次协同范围内。

静态接线检查覆盖增强/元素 FSM、六处普通策略的烈焰震击输出、三版本大地震击专用打断入口及移除输出回退。世界对象、技能数据与施法结果是接口桩，不能证明游戏内命中、共享冷却可用率或完整职业输出表现。

## 等待坦克仇恨时恢复射程

从模块根目录运行 `python3 tests/ThreatWaitMovementTest.py`。

夹具以 ASan/UBSan 编译真实停手函数、DPS 射程移动分派和仇恨准入的目标有效性前置判断。检查等待仇恨不占用移动、不会逐 tick 取消接近路径、尚未进入战斗的 DPS 可接近正在攻击队伍的目标，以及猎人独立射程分派和座位/机制/避险移动优先级。失效的尸体、已移除或跨地图目标不再阻塞脱战引擎。`--before-dir` 可指定修复前源码快照作负对照；输出仇恨阈值由 `DpsThreatThresholdTest.py` 单独检查。

2026-12-02：普通小怪固定余量上限降至200，非Boss可嘲讽精英降至500。`DpsThreatThresholdTest.py`执行生产阈值选择与比例边界；`RemainingHealthThreatTest.py`以ASan/UBSan执行完整生产仇恨门、精英群伤预算与尾刀证明，检查零仇恨、等号停手、持续输出、较低配置值、显式条目规则、路线Boss/世界Boss及免嘲讽例外。世界、坦克归属与法术执行使用显式桩，不作为游戏实测；通用预算夹具不模拟遭遇指派坦克主人。

世界对象、具体射程执行与技能停手是接口桩；不证明真实导航、完整战斗循环或游戏内恢复输出效果。

## 手动拉怪优先级与 summon 收尾

从模块根目录运行 `python3 tests/ManualPullOrdersTest.py`。

夹具以 ASan/UBSan 编译真实防骑起手选择、召唤准备、跟随发送者分支、手动移动预占函数及核心移动仲裁。检查驱邪术仅用于亡灵/恶魔，冷却、缺蓝、未学会时回退，技能发出后保留同一技能准入；手动 pull/push/pullback 优先于自动移动且不逐 tick 重启路线。summon 取消当前战斗与施法、重置待执行动作并清除萨满图腾，发送者优先于队长成为跟随目标，普通 follow/reset 可解除覆盖；真人角色不被重置。

世界对象、完整 AI Reset 和 Follow 动作采用接口桩；不证明实际传送、导航或游戏内战斗效果。`CombatCarryMovementTest.py` 继续检查五码小步、仇恨节奏与指令取消，`CombatPullbackMovementTest.py` 检查完整返程。

## 救急控制准入与瞬发最终失败

从模块根运行`python3 tests/CrowdControlOrderTest.py`、`python3 tests/EmergencyExecutionTest.py`、`python3 tests/ControlExecutionTest.py`和`python3 tests/ItemUseAdmissionTest.py`。控制策略225项检查覆盖救急恐惧的等级链、当前击杀目标、未接战敌人和已控保护，以及普通长控保留选人规则、已获准的放逐不受输出仇恨门阻挡。救急执行测试验证最终目标准入/打断预约拒绝前保留原读条，并在原生返回失败时不记成功行动；控制执行状态测试继续执行原生记录器。物品入口3048项含Prepare阶段最终拒绝的回传。

从核心仓库运行`python3 dev/tests/bot_spell_start_result.py`。该测试提取生产`Spell::SpellStart()/Prepare()`，执行170项ASan/UBSan检查；`--source`可传修复前的Spell.cpp作为负对照，旧版把79次配置的最终拒绝均返回成功。读条、触发施法、引导、下一次近战、自动射击及原生并发/起手拒绝分别覆盖。世界、事件、DBC和cast最终解析是显式接口桩，不模拟实际目标选择、命中、递减或副本走位。


## FSM 策略扫描性能

运行 `python3 tests/FsmStrategyActionsTest.py` 检查生产策略/反应分派语义，运行 `python3 tests/FsmStrategyActionsTest.py --benchmark` 测量同一生产扫描器的固定注册表。`--source-file` 可指定修复前源码作对照；基准输出每 tick 动作查找、策略查找和堆分配次数，以及五轮计时中位数。分配只在扫描期间计数，包含显式接口桩自身的分配，不包含夹具构造/析构。

扫描内的检查窗口列表和触发器去重树共用 8KB 临时内存区，超出后继续使用标准上游分配器；不缓存目标准入、不跳过触发器、不调整反应优先级或刷新频率。离线计时受运行环境和计数器影响，不能将临时分配下降或单次计时变化换算为游戏帧率提升。


## 中文招募与25人补位

运行`python3 tests/RaidRecruitmentTest.py`。41组检查执行生产招募命令、只读专精推断、真人先锁定名额的两阶段席位匹配、异步继续、取消及公告组装。新增28种专精×有无AI辅助的真人识别，验证真人猎人、四名真人术士和已有同专精bot时的真人治疗先占额，补员过程中真人名额保持稳定；覆盖真人人数1至25、已有bot数量变化、三种职责排列共75种补位组合，核对只补缺额、原成员/专精保留、总计25人和五个五人小队。另覆盖旧GM测试预设、重复请求、权限/成员状态/岗位缺口，以及500种合法小队排列。`补位10`尚未接入；旧`.添加 10p`保持原测试语义。

天赋树/职责输入、SQL候选、原生登录/邀请与聊天收发使用接口桩，不能据此认定真人混编Boss开场、接怪或治疗策略通过。`--compile-only`只生成和编译夹具，不执行测试；`--source`可指定其他招募源码。

## 地面预警扫描复用

运行 `python3 tests/GroundWarningScanTest.py`，以 ASan/UBSan 执行生产 40 码网格筛选、烈焰风暴/加亚莱炸弹登记和通用脚本预警片段。检查两类地图的相同单位范围扫描由两次合并为一次，保留普通/英雄技能、半径读取、登记顺序、预警时钟、Boss归属及失效来源过滤；其他地图仍只扫一次。`--source-file` 可指定修复前 AoeValues.cpp 作负对照。

世界、法术表、脚本接口与 Hazard 容器为显式桩，测试不覆盖整个危险检测函数或真实扫描耗时；真实 Hazard 生命周期另运行 `python3 tests/JanalaiBombHazardTest.py`。

危险源存储更新另运行 `python3 tests/HazardStorageUpdateTest.py`。202项ASan/UBSan检查抽取生产Value/ManualSetValue、注册活性门、读写分派与StoredHazardsValue/AddHazardValue，检查读值快照隔离、更新顺序、重复来源刷新、追加、重置以及缺失/失效值拒写。64条存量连续256次刷新的载荷复制由65536次降为0；世界查找与载荷身份为显式桩，不是游戏耗时测量。`--source-file`/`--source-header`支持修复前负对照。真实Hazard身份与生命周期继续由`JanalaiBombHazardTest.py`的47项检查覆盖，其值接口为桩；两套覆盖范围不混用。


## 就位确认职责锁定（10人与莫加尔25人）

从模块根运行 `python3 tests/EncounterReadyPlanTest.py`。添加 `--compile-only --output-dir <目录>` 可只编译、不执行测试。

夹具包含生产职责头文件，逐字抽取核心原生就位请求/回复、快照生命周期与站位角色查询。一次二进制执行覆盖30组场景：10人未确认时原自动路径、确认后角色/主坦锁定、回复不重复分配、混编1至25真人、bot固定岗优先、可选输出职业变化、必要技能缺口、患者归属、阵容/小队/专精变化失效、临时形态保持职责、Boss及实例边界；真人猎人只占最后的误导名额（bot 误导优先），避免真人顶掉 bot 的误导岗；同时执行原 EncounterGroupPlanTest 的95项断言。世界对象、SQL、战斗检测与聊天传输为显式接口桩，不模拟导航、技能命中、真人操作或Boss战斗。

2026-12-03：ASan/UBSan一次执行通过30组、76项新增断言及95项原有分组断言。证据位于工作区 `_agent_tmp/ready_duties_20261203/`。MaulgarCombatPolicyTest 的开场夹具已增加已锁定职责接口桩，本轮只编译该旧夹具。

## 暴风雪引导与满级替换

从模块根运行 `python3 tests/GlobalAreaThreatFsmTest.py --negative-controls --output-dir <目录>`。夹具抽取核心 `SpellState`、生产 `CheckChannelCast()`、`TickChannelReeval()`、`UpgradeBlizzardChannel()`、落点准入与 `CastIdAt()`，覆盖原落点清空、一级转最高已学等级、两怪减速保留、实际落点目标数、仇恨变化、冷却/GCD/法力等原生检查失败保留引导，以及控场、精英和每秒节流。三个负对照分别恢复旧读条状态、旧暗牧入口和无升级行为，要求行为断言能识别回归。

世界对象、逐怪仇恨判断、原生施法探测和发出结果为显式替身；此夹具不运行服务器或副本。`FsmDispatchTest.py` 另验证完整 AI Update 在施法等待前调用观察入口并释放取消后的等待；`TankPullOrdersTest.py --before-pull-header <旧头文件>` 可用旧清战斗函数验证 pull/push 不应清除本人、机器人队员或真人的战斗标记。

## 地狱火城墙移动参数

从模块根运行 `python3 tests/RampartsMovementTest.py`。ASan/UBSan执行生产 `DpsFsm.cpp → TargetCannotMove()`，区分正常追来的目标与脚本禁用战斗移动但速度正常的奥摩尔，并保留定身、眩晕、控制及零移速判据；同时包含生产内外环参数与座位分配，检查近战内圈、外圈间距超过光环安全距离、单治疗覆盖范围、一人一席及旧圣女容量保留。Unit状态为接口桩，不执行导航或Boss实战。

`GroundHazardRulesTest.py`另覆盖纳杉地面物件类型、与同entry生物规则隔离、非法类型及不适用的光环条件拒绝；规则读取失败保留旧快照。
