# Boss 拉位模型回归

从 PlayerBots 模块根目录运行：

```sh
g++ -std=c++17 -Wall -Wextra -Werror -O2 -I. tests/BossPullGeometryTest.cpp -o /tmp/boss-pull-test
/tmp/boss-pull-test
```

测试直接调用生产 [BossPullGeometry.h](<../playerbot/BossPullGeometry.h>)，覆盖Boss未到位时坦克不能先入座、失仇恨/施法/追击距离不可用时等待、Boss移动时不能入座、所有方向的坦克安全座位边界，以及72种当前2码容差闭环模型（两种追击距离、12个方向、3种初始偏差）。模拟包含一秒移动重发节流和施法中断，每个场景需最终稳定20秒。模型只模拟追击迟滞与移动，不模拟真实navmesh、Boss AI、移动所有权或网络，不作为真实圣女战斗验收。

已知限制：`BOSS_PULL_TIGHT=1 /tmp/boss-pull-test` 是额外0.5码容差压力复现，目前有场景不收敛、返回1。当前数据库仍是2码，没有因本次改动收紧容差；不得把普通模型通过解释为已支持任意更小容差。真实游戏的Boss停靠误差仍待本地战斗日志测量。
