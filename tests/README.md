# Boss 移动回归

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

当前遭遇执行器集成变形、恐惧、放逐、休眠、束缚亡灵、忏悔、致盲与制裁之锤；实际候选还受已学技能、目标类型、原生免疫、冷却和已有 DoT 约束。“最大”指这些已集成候选槽，不代表职业全技能覆盖。猎人冰冻陷阱的放置与触发目标调度尚未接入；不能把学会陷阱或召出陷阱 GO 记作目标已经受控。
