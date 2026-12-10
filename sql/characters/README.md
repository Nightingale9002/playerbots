# PlayerBots 角色库 SQL 索引

鹰道闲怪避让忽略：[20261209_gauntlet_ignore_add.sql](20261209_gauntlet_ignore_add.sql)。目标角色库，先具备 `20261208_ignore_cc.sql` 的 SMALLINT 结构，并加载支持 `512/add`、0..1023 的程序。仅给24159/24225合入512，保留已有优先级、其他ignore位和元数据；复跑零变更。只抑制未接战怪的主动避让，原生仇恨、实际危险和控制规则照常；鹰道每次拉怪另外检查实时巡逻窗口。本轮仅授权本地验证，不能随发布自动覆盖云端标记。

鹰道及夜之魇标记增量合入云端：[20261209_gauntlet_ignore_merge_cloud.sql](20261209_gauntlet_ignore_merge_cloud.sql)。2026-12-09 18:2x 站长选定「增量同步」＝只补本地有、云端缺的位，云端已有位一律不删：24159 16→528、17261 64→320、24664/24761 0→4，24225（512）与190014（4）用 `INSERT IGNORE` 新增；其余275行逐字段未变，共281行。每条语句带位判断，复跑零变更。优先级、来源、原因和其他ignore位不动；300秒缓存自动刷新，无需重启或reload。同日站长补充规则：**0 值不得覆盖非零值**（双向），回拉已按此修正——17261 的 priority 由 0 改回 5（云端执行 `20261208_nightbane_skeleton_priority.sql`，读回 5/320）；23580（Amani'shi Warbringer）保留本地 priority 1，云端仍为 0，属已记录的已知差异，未擅自上云。

夜之魇骷髅进攻驱散：[20261206_nightbane_skeleton_decur.sql](20261206_nightbane_skeleton_decur.sql)。目标角色库，需已有 `ai_playerbot_priority_target.ignore_mode`；仅为缺失的 17261 新增 `prio0 / ignore64`，重复执行保留所有已有值。64 只禁止进攻驱散与偷取，友方驱散照常。2026-12-08站长追加的最终规则见下面两份新补丁，旧补丁不负责覆盖现有优先级。

独立控制忽略位：[20261208_ignore_cc.sql](20261208_ignore_cc.sql)。需已有目标规则表及 `ignore_mode`；将TINYINT扩为SMALLINT UNSIGNED，原有所有行和值保留，复跑不再改列。配套代码新增 `256/cc`，文字命令只切换该位，不改变优先级或其他位；禁止新施加长控、定身和昏迷，减速、普通伤害、纯打断及友方施法继续原规则，不清除或忽略已有真实控制。应用256前须配套支持0..511的新二进制，旧程序只支持0..255，不能把数据库配置完成当成运行已生效。

夜之魇骷髅优先击杀及禁止控场：[20261208_nightbane_skeleton_priority.sql](20261208_nightbane_skeleton_priority.sql)。先应用上项结构迁移；站长明确授权只将17261设为 `prio5` 并合入 `cc256`，保留已有64等位、source/reason及其他字段、其他所有目标。缺行默认5/320；已有64时结果为5/320。复跑零变更；普通自动长控只接收prio3/4或显式控制标记，cc位另在选择和公共施法准入拒绝新控制，不依赖优先级。2026-12-09 18:3x 云端按站长「改回5」实际执行并读回 `prio5/ignore320`，仅17261一行变化，其余280行逐字段不变。

本服自定义 bot SQL 统一放在本目录；核心的 NPC、法术、物品、世界/角色机制 SQL 留在主仓库 `dev/`。按代码归属分类，不按文件名是否包含 boss/bot 分类。新 bot SQL 不再进入核心 dev 编号队列，也不沿用核心的最大编号 marker。现有编号只保留历史身份。

本目录是增量补丁和明确的建表入口，**不是可以递归执行的整库安装包**。基础数据仍从主仓库 [独立数据包](<../../../../../contrib/playerbot-data/README.md>) 导入；导入旧基线后须按需要重放后续补丁，不能用旧包覆盖当前手调值。上游 `sql/world/classic`、`sql/world/wotlk`、`sql/other` 不是本服当前角色库升级入口，不因本次整理而重放。

- 根目录：当前角色库的结构/数据补丁，逐份按下表选择。除另有说明，目标均为 `tbccharacters`。
- [manual/](<manual/ai_playerbot_ahbot.sql>)：仅手动建库使用，不能作为升级或重放链。
- `deprecated/`：禁用归档，全部保持 `.sql.disabled`。文件里的旧路径、旧生效说明是历史原文，以本索引为准。
- core 侧原 bot 归档中的三份纯核心脚本（测试假人、自动门重生清理）留在主仓库 `dev/deprecated/core-sql/`，仍禁用。

## 当前有效性核查（2026-11-20）

“语法/结构可执行”“当前代码会读取”“可以保留配置地重跑”是不同结论。迁移前的28份启用 SQL 已在独立临时角色库逐份执行两次，均无 SQL 错误、第二次内容一致；其中仍存在覆盖当前手调值和删除表的脚本，不能由这个结果推断全部适合重放。临时库来自本地 MySQL 9.3.0 当前19张相关表的独立复制，业务表前后哈希一致，临时库已删除。本轮没有执行云端 SQL，也没有新增战斗实测。

### 保留的增量与建表脚本

| 文件 | 当前结论、前提与重跑影响 |
|---|---|
| [门努三个可击杀图腾转火与堕落新星排除](<20261204_mennu_totem_priority.sql>) | 角色库，需已有priority_target及ignore_mode。18176/18177/20208设prio5、ignore29（坦克/仇恨/未接战许可/自动逃跑），补上"不入战图腾"的集火资格（`AllowsIdleTarget()` 读 combat 位8）；18179堕落新星图腾原生免死，设prio0、ignore3（全角色不选）。2026-12-06站长仅对此次门努4项目标变更明确授权；脚本会覆盖这4项的prio/ignore，保留已有source/reason和其他字段及全部其他目标，禁止作为普通同步覆盖手调值的通用模板。复用既有300秒缓存自动刷新，无需reload。躲避新星由下项危险源表表达。本地应用及幂等复跑通过，云端已备份、执行、逐字段回读；普通难度实战待补。 |
| [危险源登记表（要躲/不躲）](<20261204_ground_hazard_table.sql>) | 角色库独立建表，无前置bot表。`GroundHazardRules.h → Load()` 每5秒读取：avoid=1 的召唤物登记为 `stored hazards`（半径可由法术 SchoolDamage 推导，`dodge_roles` 可只让部分角色躲）；avoid=0 表示"已知但不要躲"（该转火的图腾、要站住吃的机制），不登记避让并压掉同一 entry 的通用自光环推断。首灌把原来写死在 `AoeValues.cpp` 的暗影裂隙16129、地狱火17646迁进表，门努新星图腾18179按 33132 的15码登记；门努三个可击杀图腾写 avoid=0。表缺失时保留上一份空快照，不影响启动；新机制只需加行。本地实机验收待补。 |
| [莫加尔已验证接怪点](<20261203_maulgar_verified_points.sql>) | 角色库，需已有encounter_group。仅将主坦/大团两处旧种子坐标恢复为2026-12-02 19:26本地实际开战点；完整旧坐标匹配，保留手调点位、职责和职业配置，复跑零变更。新建表种子同步更新；运行时仍须验证全程无add、误导双端射程和治疗覆盖，不以点位复用代替实战验收。 |
| [莫加尔欧尔姆、盲眼及地狱犬忽略自动逃跑](<20261202_maulgar_ignore_flee.sql>) | 角色库，需已有priority_target及ignore_mode。18834/18836/18847仅合并flee位16，覆盖自动逃跑及治疗近战避让；首领正面、旋风及其他机制避险独立保留。缺行默认prio0，已有优先级、其余ignore位及注释保留；现有300秒缓存自动刷新，无需reload或重启。 |
| [防战128档恢复合法远程武器](<20261201_protection_phase1_ranged.sql>) | 角色库，需已有固定配装表。仅将phase=1防战远程栏错误的30023萨满图腾恢复为28772凤凰之日怒长弓，避免整套换装事务被职业合法性检查拒绝；保留自定义值和缺行，复跑零变更。完整fixed_gear入口包含相同修正，缓存按现有60秒刷新，脱战后换装。 |
| [狂暴战141档恢复双持](<20261201_fury_phase2_dual_wield.sql>) | 角色库，需已有固定配装表。仅将phase=2狂暴战已知的32248双手长柄/空副手组合，一次改为32236涨潮与30881恶行之刃（均为141级单手武器）。主副手共同匹配旧值，保留自定义组合和缺行，复跑零变更；完整fixed_gear入口包含相同修正。缓存按现有60秒刷新，脱战后换装。 |
| [点名优先治疗表](<20261130_priority_heal_aura.sql>) | 角色库独立建表，无前置bot表。`BossHealPriority.h → Rules()`每5秒读debuff与启用状态，通用治疗无地图限制；所有表内点名一律补满血，不用普通安全血线提前停止。初始祖尔金43093重伤投掷、42583爪击之怒、43153山猫冲锋；救急优先，保护另行处理。`INSERT IGNORE`保留已有手调行。 |
| [祖尔金忽略自动逃跑](<20261130_zuljin_ignore_flee.sql>) | 角色库，需已有priority_target及ignore_mode。仅为祖尔金23863合并flee位16，覆盖追兵逃跑及治疗8码近战避让；地板与旋风避险仍走独立机制。缺行默认prio0，已有优先级、其余ignore位及注释保留。运行时按现有300秒缓存自动刷新读取，无需reload或重启，可复跑。 |
| [妖术领主图腾及小鬼目标规则](<20261130_malacrass_target_rules.sql>) | 角色库，需已有priority_target及ignore_mode。24320火焰新星图腾设prio5、ignore29（坦克/仇恨/未接战/自动逃跑），由DPS在原生6秒倒计时内击杀，不注册提前避让；42血来自本地NPC模板。24244小鬼缺行默认prio4、ignore5（坦克/仇恨），保留已有优先级；控制者死亡且无人补控时由遭遇击杀队列释放。重复执行仅合并所需ignore位，不覆盖其他位。 |
| [熊坦128档四件玛洛恩](<20261129_bear_phase1_four_malorne.sql>) | 角色库，需已有固定配装表。phase=1熊坦头33972/32088改为29098、肩33300改为29100，与已有手29097、腿29099组成四件玛洛恩；胸33579冬眠外衣与大地守卫者保留。替代同日的两件套方案；按旧ID定向更新，可复跑，完整fixed_gear入口包含相同修正。四件套熊形态额外1400护甲已核对本地ItemSet及法术数据；实际穿戴和承伤待进场验收。 |
| [熊坦128档防御装备修正](<20261129_bear_phase1_defensive_gear.sql>) | 角色库，需已有固定配装表。将33972法系头改为32088野兽怒火兜帽、27757巨兽之杖改为29171大地守卫者。头部随后由上项四件套补丁接替，主手修正保留；旧补丁复跑不会覆盖玛洛恩头。 |
| [防骑最低档法伤主手](<20261128_protection_paladin_mainhand.sql>) | 角色库，需已有固定配装表。仅将phase=0、防骑主手的28522纯洁碎片改为32660晶铸之剑（同装等115，121法伤、30耐力、11格挡等级）。其他主手及缺行保留，复跑零变更；完整fixed_gear入口包含相同修正。缓存每60秒按需刷新，现有换装事务脱战后执行。 |
| [清理重复Boss驱散](<20261125_retire_redundant_boss_dispels.sql>) | 需已有custom_strategy表；按公共owner=0、name、idx和完整旧action_line精确匹配，删除18条纯驱散规则，1条混合规则仅保留斯卡洛克`use trinket!95`。不按Boss名整组删除，不重排idx，私人或已修改规则保留；复跑零变更。普通驱散由既有治疗FSM、职业cure和猎人宁神路径处理。本地隔离库验证首跑18删/1改、复跑0、10组旧值保护及回退通过，实际本地库同样18删/1改后复跑0；未云端执行。独立数据包同步移除相同候选，导入旧基线后仍须应用本补丁；既有策略缓存按正常重建/维护读取，不通过reload生效。 |
| [指定Debuff原生自解/外援](<20261125_debuff_recovery_rules.sql>) | 独立建表与白名单种子，目标角色库，无前置bot表。`DebuffRecovery.h → Rules()`每5秒读取。指定map/boss/debuff与最低层数，自身石像→自身无敌/冰箱/斗篷→他人保护；仅原生能力可清的动作生效，真实Debuff消失才成功。37066锁喉1层、邪蹄玩家献祭30115为1层；反馈原始3层种子由下项两层补丁替代（2026-11-25）。INSERT IGNORE保留所有现有阈值、动作mask与enabled；保护不能清奥术反馈/暗影献祭，不对坦克或Boss当前目标使用，有可用自解者优先。 |
| [维萨鲁斯两层原生清层](<20261125_vexallus_two_stack_cleanse.sql>) | 前置为上项规则表，仅585/24744/44335改为2层，action_mask保留原值并增加盗贼斗篷位16；缺行默认mask22（无敌2、冰箱4、斗篷16）。保留enabled及其他规则，可复跑。斗篷仅用已学31224，原生触发35729按学派清除反馈；分配器在0层也检查清层能力和真实CD，优先让同一可清层DPS跨波连吃两只，2层停止追加并交现有FSM原生清层/消失观测。普通驱散、石像和保护不能清反馈。 |
| [维萨鲁斯连锁闪电间距](<20261125_vexallus_chain_separation.sql>) | 需247建立encounter_tactics与encounter_cooldown。仅缺少585/24744行时INSERT IGNORE间隔11，其余战术字段0、enabled1；已有手调或禁用行完整保留。`EncounterTactics.h → For()`由现有站位逻辑读取。保留治疗射程/LOS等约束，不能由静态配置推断宠物、固定坦克或近战已经零连跳；遭遇效果以本地隔离实测为准。 |
| [有符号prio与独立仇恨开关](<20261120_signed_target_rules.sql>) | 需已有 priority_target。为拆分 ignore 之前的迁移，仅旧库升级时使用。已添加 ignore_mode 的库须使用下方新补丁。priority改为有符号，缺列时添加no_threat_wait并迁移旧六项及馆长光芒的仇恨豁免。四种光芒设为-1，复跑保留已手调的光芒仇恨开关。旧6转5并保留豁免，埃兰开启开关并保留现有优先级，邪蹄的17267设为-1。独立临时库验证了首次执行、复跑和负值读写。 |
| [独立的目标忽略档位](<20261120_target_ignore.sql>) | 先应用上方有符号补丁。新增 ignore_mode，旧负值转换为忽略档位和默认排序。四种光芒初始设 prio 5、ignore 1。复跑保留后续配置。 |
| [旧未接战机制目标许可](<20261126_attack_unengaged_targets.sql>) | 旧版结构入口，先于下项迁移使用。首次加列为17954纳迦蒸馏器、17248恶魔之链、24675凤凰卵开启；2026-11-27起由ignore掩码8替代，迁移后不要重放本项恢复旧列。 |
| [加亚莱幼龙忽略仇恨旧实验](<20261127_janalai_hatchling_threat.sql>) | 2026-11-28 已被下一项替代，不再重放：旧实验为23598增加ignore4。 |
| [取消加亚莱幼龙忽略仇恨](<20261128_janalai_hatchling_threat.sql>) | 角色库，需已有priority_target.ignore_mode；仅移除23598的threat=4位，保留其他ignore位、priority、source与reason，复跑幂等，缺行不新增。使用主目标正常仇恨判断及剩余血量伤害预算；普通AOE副目标不否决整片AOE，特殊坦克仇恨机制仍保留。 |
| [未接战许可迁入ignore掩码](<20261127_ignore_combat_mask.sql>) | 角色库，需已有priority_target与ignore_mode。将所有旧attack_unengaged=1的许可按位合并到ignore_mode的8位，再删除旧列；没有旧列时跳过。魔导师平台魔能水晶24722新增8位，保留既有prio及其余位。`.bot ignore combat`等于8，`flee`等于16；2026-11-28新增`interrupt`=32（不打断）、`decur`=64（不对该怪进攻驱散，含法术偷取，友方驱散照常），数字0..127可组合，13=坦克跳过+忽略仇恨+未接战许可，96=不打断+不进攻驱散。新位复用现有TINYINT UNSIGNED列，无需额外迁移。combat仅bot已战斗时允许攻击未接战目标；flee使该类追兵不触发bot主动逃跑，其他未豁免追兵仍按正常规则处理。原生不可攻击、角色、控制和仇恨门继续生效；运行时只读ignore_mode，可复跑，无需reload。 |
| [凯尔萨斯凤凰仇恨豁免](<20261126_kaelthas_phoenix_threat.sql>) | 角色库，需已有 priority_target 与 ignore_mode。按站长指定将24674凤凰设 ignore4（仅忽略仇恨），已有 prio 和其余列保持；转火由副本血量/清场策略决定。静态幂等写入，可复跑。 |
| [邪蹄小鬼群伤仇恨豁免](<20261126_illhoof_imp_threat.sql>) | 角色库，需已有 priority_target 与 ignore_mode。将17267小鬼设 ignore5（坦克不主动攻击、DPS忽略仇恨），已有 prio 和其余列保持；缺行默认prio0。仅作用于小鬼，邪蹄本体仍检查仇恨；可复跑。 |
| [break_los结构升级](<20261112_avoid_spell_break_los.sql>) | 从contrib迁入。旧版无条件ADD COLUMN在当前schema实测1060；现改为缺列才加。缺列时首次/复跑、已有列且手调值为1时复跑均通过，缺基础表仍报错。 |
| [240 沙法尔](<240_20261114_shaffar_position_and_rotation.sql>) | **部分有效**。删除 `custom_strategy` 的两条冲突攻击规则仍有效；更新 `boss_ability` 部分已不再被运行时代码读取。需先有基础策略表。 |
| [241 策略配置基础表](<241_20261115_encounter_strategy_profiles.sql>) | 当前仍读 profile/binding，但会 DELETE/INSERT id=1 和两条绑定，恢复早期60°/4°与容量0/0。只在初始化或明确重置时使用，之后依次应用255、258、260、261；不要当普通无副作用重跑脚本。 |
| [242 光环避让](<242_20261115_aura_owned_hazard_rules.sql>) | `AuraHazardRules.h → Rules()` 仍读，重置指定两条音爆光环规则。 |
| [244 旅者优先级](<244_20261115_vorpil_traveler_priority.sql>) | 当前目标优先级仍读；覆盖19226/20664两行，需基础优先级表。 |
| [245 删除冲突转火](<245_20261115_vorpil_remove_conflicting_add_switch.sql>) | 有效的精确删除；252也包含同一条清理，245保留为独立历史补丁。 |
| [247 站位/冷却参数](<247_20261115_blackheart_continuous_spread.sql>) | `EncounterTactics.h → For()` 仍读两张表；会重置布莱卡特参数及开场冷却列表，不能保留这些行的手调。 |
| [248 删除无界逃跑](<248_20261115_vorpil_remove_unbounded_tank_flee.sql>) | 当前策略引擎仍会读，精确删除仍有效。 |
| [249 遭遇add半径](<249_20261116_vorpil_add_boss_range.sql>) | `PossibleAttackTargetsValue.cpp → ThreatTier()` 的实时范围过滤仍使用；覆盖沃匹尔两行，先于252。 |
| [252 退役nearest-add规则](<252_20261116_retire_nearest_adds_rules.sql>) | add半径和自定义策略清理仍有效；保留核心 dev/253 的治疗图腾修复依赖。脚本末尾“22行”是当时基线，不是未来数据库总行数约束。 |
| [255 锥角修正](<255_20261117_quagmirran_acid_cone_82.sql>) | **部分有效**。DB更新受60°旧值守卫；实际伤害优先用DBC锥角。普通547/17942还受代码 AbilityRules 覆盖，英雄547/19894等DB绑定仍可受此值影响。 |
| [256 远程距离](<256_20261117_quagmirran_ranged_distance.sql>) | 当前tactics仍读。UPSERT会把两行 `separation` 写回4；完成初始化后必须再应用257，不能单独重跑后就认为保留了当前20码配置。 |
| [257 距离间隔](<257_20261117_quagmirran_separation.sql>) | 只把4改成20；通用站位路径的距离参数，不等于tracked_cone的角度参数。 |
| [258 角度间隔](<258_20261117_quagmirran_angular_separation.sql>) | 只把profile角度增量4改成20；与255一样，普通boss有代码覆盖，英雄DB绑定保留用途。 |
| [260 锥容量结构](<260_20261117_quagmirran_cone_capacity_react_on_target.sql>) | 缺列才加、已有参数不重置。应在241之后、261之前；末尾验收SELECT依赖 `encounter_binding`，因此不能在空库中单独当完整建库脚本。 |
| [261 启用容量/反应](<261_20261117_quagmirran_enable_cone_capacity.sql>) | 依赖260两列；无条件写profile1为2/1，会覆盖手调。普通boss代码已固定相同参数，英雄DB绑定仍保留用途；旧注释里的549/19894有误，241实际绑定是547/19894。 |
| [262 鬼灵战马恐惧](<262_20261117_532_spectral_charger_fear.sql>) | `DpsFsm.cpp → ShUpdateFoeFlags()` 仍读；覆盖532/15547的恐惧/施法标志。 |
| [263 圣女场地](<263_20261117_532_maiden_hold_center.sql>) | **部分有效**。BossArena场地边界仍读；启用spread profile时hold移动会让位于统一站位，实际战斗中心来自boss_point。重跑会覆盖这两行坐标/容差。 |
| [spread_rule_schema](<spread_rule_schema.sql>) | 当前加载器仍读；IF NOT EXISTS只保证缺表时建表，不会给已有旧表补列。几何字段中已有部分由代码布局策略决定，不能把所有列当作实时站位旋钮。 |
| [spread_rule_bindings](<spread_rule_bindings.sql>) | 当前两条启用绑定仍有用途；已存在行完全保留。需先建schema。圣女环形及馆长密铺的实际布局已由代码控制。 |
| [音爆避让清理](<ai_playerbot_avoid_spell_cleanup_555.sql>) | 当前代码规则接管对应音爆跑位；删除两条castavoid重复来源仍有效，精确删除可复跑。 |
| [boss_point](<ai_playerbot_boss_point.sql>) | 当前加载器与 `SimScenario.cpp` 的pullhere命令读写；INSERT IGNORE保留已有坐标。 |
| [encounter_group](<ai_playerbot_encounter_group.sql>) | 角色库基础表与25人种子，INSERT IGNORE保留人工配置。战中编组、目标顺序与治疗病人接入；安全预站位、地图时钟起手、误导与双远程承伤已在源码接入，实战同步指标尚待下一轮验收。 |
| [encounter_group_maulgar25](<ai_playerbot_encounter_group_maulgar25.sql>) | 角色库，前置为上述表；仅旧草案四条职业/治疗配额定向迁移为3/3/3/16人、7治疗，保留坐标及其他人工修改；可复跑。 |
| [encounter_group_maulgar_dual_ranged](<ai_playerbot_encounter_group_maulgar_dual_ranged.sql>) | 角色库，前置为25人标准配额；将奇克勒组猎人与输出组一名术士对换，双术士接怪、3猎人误导，总数仍25人7治疗。两行配额在同一条UPDATE原子迁移，可复跑，不改集合坐标与人工配额。 |
| [fixed_gear 新建库种子](<ai_playerbot_fixed_gear_20261211_seed.sql>) | 112套普通专精×19槽，加保留的法师坦19槽，共2147行。四档单件上限115/128/141/154；新建或补缺用 `INSERT IGNORE`，绝不覆盖已有主键行。现有库只应用下面经当前线上基线生成的旧值守卫迁移。服务端每60秒按需刷新，脱战时换装。 |
| [fixed_gear 本地守卫验收](<20261211_fixed_gear_guarded.sql>) | 仅本地角色库验证首次/复跑/漂移保护和事务锁。使用临时表与关联统计，禁止在云端执行；云端使用下列静态写入版。 |
| [fixed_gear 云端静态迁移](<20261211_fixed_gear_static.sql>) | 角色库；1206条字面量旧entry及名称守卫写入。发布客户端先在同一事务锁定目标行，在本地逐项比较旧值/新值，任一漂移须整批回滚；无冲突才批量执行并回读后提交。复跑零变更，保留法师坦、所有prio/ignore及权重表；不得脱离锁定检查单独执行。 |
| [fixed_gear 历史入口](<ai_playerbot_fixed_gear.sql>) | 保留原2128行种子和历史定向补丁以供追溯。2026-12-11起新建库使用新种子；禁止以历史入口或旧upsert产物重放覆盖当前云端配装。 |
| [fixed_gear_mage_tank](<ai_playerbot_fixed_gear_mage_tank.sql>) | 角色库，前置为fixed_gear基础表；新增phase0/class8/tab3高耐、法术命中法师坦19槽，INSERT IGNORE保留已有配置。582耐、150本体命中、含常驻套装553通用法伤；当前火法模板加头附魔14为164装备命中，再加元素精准3%达上限。全套无插槽。仅克罗斯存活且完整25人编组中被指定的法师在脱战时选择，不修改天赋；自定义或奥法模板需另算命中。 |

2026-12-11 重写：固定配装按整套做 MILP，重新选择头至远程武器的全部19槽，空衬衣/战袍及双手武器空副手也明确记录。生成工具是 [fixed_gear_optimizer.py](<tools/fixed_gear_optimizer.py>)；[固定规则与EP配置](<tools/fixed_gear_rules.py>) 和 [独立结果校验器](<tools/fixed_gear_validate.py>) 与产物一同审核。候选满足正常来源、单件装等上限、职业/种族/武器/栏位要求，以及主副手、唯一装备、任务戒指互斥族、套装件数约束。保留全部合法候选，不按分数取前N导致强制套装件丢失。无解、输入缺失或求解超时直接报错，不降级硬约束、不输出可发布SQL。

本次目标是专精适用的方向性 EP，替代旧“GS优先”的文档口径；不是经游戏实测证明的BiS。物理DPS以AP=1、法系以当前主学派法伤=1，治疗以治疗量/续航单独计分，坦克先满足混合防御/韧性免爆与耐力硬门槛，再按血甲/避免伤害/仇恨专用权重取舍。低档坦克增加血甲、减少命中/精准权重。治疗和坦克不套用DPS AP体系。EP是离线选装配置，**不改runtime weightscale/caps表，也不改运行时评分代码**。所有属性权重、阈值、模板来源和求解误差随JSON输出，不能跨专精比较目标分数。

评分只计装备本体、常驻装备/套装法术；没有把宝石、附魔、外部Buff、种族命中、饰品触发或使用特效按猜测覆盖率计入。机制型套装与圣物按明确清单固定；无法无损折算的循环、触发和技能增伤不伪造分数。单件装等是上限，允许狼头与跨阶段保留套装等低装等必需件。普通/英雄副本沿用同一地图档位。

命中/精准按本服导出的PremadeSpecName/Link及本地Talent.dbc解析，外部团队Buff不作保证。70级对73级以9%物理技能命中、16%有效法术命中、26点精准为基线，减去指定模板实际加成；对应142物理评级、202法术评级、103精准评级。当前模板使狂暴为95技能命中（超出仍保留白字收益）、盗贼64技能命中（战斗精准64，其他103）、惩戒95、暗牧76法术命中、奥法76、火冰164、鸟德152、元素51（含自身天怒图腾3%）。术士暗影箭不享受痛苦系镇压，基线202；增强同时区分95物理技能命中与164法术命中。治疗不追命中。以上为分段边际收益阈值而非所有专精必须牺牲其余属性凑满的硬下限；模板缺失时不凭职业名虚构天赋减免，并输出警告。精准只计模板真实值，不预扣武器种族奖励。

法伤根据 `spell_template.EffectMiscValue1..3` 区分学派。全系法伤只计算一次；专属法伤按当前专精主输出法术的学派计分，纯属其他学派的法伤装备不进入该专精候选。防骑检查神圣，暗牧与当前暗影箭循环的术士检查暗影，三系法师分别检查奥术、火焰、冰霜，元素萨检查自然，当前星火术循环的鸟德检查奥术。填充技能不把其他学派法伤折算为全系法伤。数据缺少学派掩码时中止生成，禁止默认全系；套装常驻法伤同样处理。解析及专精对应关系见 [fixed_gear_spell_stats.py](<tools/fixed_gear_spell_stats.py>)，回归测试运行 `python -m unittest discover -s sql/characters/tools -p test_fixed_gear_spell_stats.py`（在模块目录执行）。2026-11-23 的学派修正段从前一版定向替换 49 个装备位，可重复执行。

机制固定件和专精套装优先于 EP。猫德四档固定狼头8345，圣物保留已指定的对应技能用途。熊坦115/128档主手大地守卫者29171；128档固定头29098、肩29100、手29097、腿29099四玛洛恩，胸33579冬眠外衣；115档保留指定两枚护甲戒指29276/34706与赞誉34473/坚韧徽章32658。奥法141档固定T5头30206/肩30210并凑4T5，154档保留该头肩2T5，禁止为T6拆掉；115/128档T5超装等，不强套不可行规则。

套装硬规则：鸟德141档4T5、154档4T5+4T6；盗贼三专精128档2T4、141/154档4T5；兽王115/128档4D3、141档2T5、154档4T6，跳过T4；暗毁128/141档保留2T4，154档4T6，未以无证据的腐蚀覆盖率强行选择条件4T5；元素154档4T6并跳过T5；神牧141/154档4T5；防骑154档4T6。惩戒/奶德/暗牧不追指定T6，输出战士不凑4T6。所有有套装ID的候选严格取0/2/4件，必须存在对应2/4奖励，常驻属性按真实法术计分；规定在装等或栏位上不可同时满足时直接报告不可行。

掉落、商人、声望、任务和 PvP 都是固定配装的有效来源。选装排除无正常来源的测试或废弃物品。随机 BOT 穿戴装备免查自身声望。一阶段熊坦主手固定使用大地守卫者（29171），来源为塞纳里奥远征队军需官。

来源审计复用 [fixed_gear_sources.py](<tools/fixed_gear_sources.py>)，包含实际刷点和英雄映射、id=0随机刷怪条目、递归掉落引用、实际商人及ExtendedCost、任务奖励/升级戒指互斥、可学配方与容器来源闭包；可交易制造装备允许，专业绑定且加载器不接受的物品剔除。随机后缀/属性装备剔除，保证固定entry重新创建不重摇。阶段以当前单件装等上限定义，已存在正常商人/PvP来源可用，不额外推断历史开放日期。

复生成流程：先用 [fixed_gear_inputs.py](<tools/fixed_gear_inputs.py>) 在本地只读事务导出装备/法术/来源/DBC快照与各数据集SHA-256；生成器只读该快照，并绑定当前线上配装TSV和不含凭据的天赋配置。生成完整JSON、来源证据和只补缺种子后，运行校验器核验113套/2147槽并输出逐槽 `slot_checks.tsv`，再用 [fixed_gear_migration.py](<tools/fixed_gear_migration.py>) 相对当前线上备份生成本地守卫验收版和云端静态写入版。云端仅执行静态写入，比较及分析在本地完成。迁移核对计划与基线哈希，不会改权重配置表或prio/ignore；回滚使用发布前持久保存的原始云端备份，不能用历史git种子替代。

工具命令在仓库本地环境运行，Python需要numpy/scipy，只有输入导出器需要pymysql；模板示例：

```text
python fixed_gear_optimizer.py --input local_inputs.json.gz --talent-config cloud-premade-specs.conf --baseline fixed-gear.tsv --output-dir generated
python fixed_gear_validate.py --input local_inputs.json.gz --talent-config cloud-premade-specs.conf --baseline fixed-gear.tsv --plan generated/plan.json --output generated/validation.json
python fixed_gear_migration.py --baseline fixed-gear.tsv --plan generated/plan.json --source-proofs generated/source_proofs.json --output 20261211_fixed_gear_guarded.sql --static-output 20261211_fixed_gear_static.sql
python -m unittest discover -s tools -p test_fixed_gear*.py
```

指定环境变量 `FIXED_GEAR_INPUT/PLAN/BASELINE/TALENTS` 后，回归还会对实际完整产物做狼头/熊4件/奥法跨档T5、职业武器/法伤学派、缺矩阵行的破坏测试。离线通过只证明数据/规则一致；实际穿装、附魔/宝石和战斗效果由游戏实测另行验收，不以求解成功代替。

### 手动建库及禁用归档

馆长目标配置使用 [20261121_curator_target_rules.sql](<manual/20261121_curator_target_rules.sql>)。在角色库中运行，须已有 `ignore_mode`、四种星界光芒目标行和怪物仇恨规则表。将四种光芒的档位 0 改为 1，并关闭仍为第 2 坦的馆长仇恨门槛。脚本可重复执行，保留已有的 `prio` 和档位 2。

[manual/ai_playerbot_ahbot.sql](<manual/ai_playerbot_ahbot.sql>) 对应模块内AhBot实现，但开头先DROP三张ahbot表；本地审计确认会改变当前三张表的内容/结构。仅在明确创建全新AhBot库时手工使用，不用于当前角色库升级。核心市场AHBot的 SQL 继续在dev，不混用这份脚本。

下列四份虽能执行，已不再控制其声明的当前行为，原字节保留并禁用：

| 禁用文件 | 原因/现行来源 |
|---|---|
| [243 治疗停手](<deprecated/code-owned/243_20261115_ikiss_heal_threat_pause.sql.disabled>) | `HealingThreatPause.h → Rules()` 已从 `EncounterSpreadPolicy.h → AbilityRules()` 取规则，不读取boss_ability。 |
| [246 坦克背墙](<deprecated/code-owned/246_20261115_blackheart_tank_wall.sql.disabled>) | `PartyPositionCoordinator.h → EnsureModeEntries()` 改用代码 AbilityRules，boss_ability更新不生效。 |
| [250 稳定旅者焦点](<deprecated/code-owned/250_20261116_vorpil_stable_focus_no_pullback.sql.disabled>) | 当前 `EncounterAddRange.h` /站位策略使用代码 AbilityRules；该SQL只改已无消费者的boss_ability。 |
| [旧200000预算补丁](<deprecated/code-owned/spread_rule_budget_200000.sql.disabled>) | 仅改532/16457与15691；`EncounterSpreadPolicy.h → EncounterBudget()` 已把这两只的实际预算限制为20000，写DB为200000不能再提高实际预算。 |

旧22份bot归档仍在 `deprecated/`，已由独立数据包、后续补丁或当前代码替代；不得因搬家而去掉.disabled。反向“策略表迁到世界库”与当前角色库读取契约冲突；旧BIS种子不能替代fixed_gear；旧路线/清怪/台词整库种子不能覆盖现状。完整文件清单由目录保留。

四份旧回滚件在 `deprecated/rollback/` 并统一追加.disabled：179会DROP当前仍使用的priority_target整表；235恢复已退役的固定清怪阶段；236恢复TBC不存在的种族动作；237恢复当前已删除的三条skip规则。它们是历史逆操作，不是现行升级补丁。

## 执行顺序与验证边界

本轮另外从独立数据包的六张相关基础表开始，在空临时库应用迁移后的24份根目录补丁并完整复跑：逐表内容哈希一致，profile最终为82°/20°/2/1，普通/英雄tactics距离与间距均为20。数据包本身65表离线哈希校验通过。这里只证明本目录涉及的扩展表与补丁链，不是全部65表或整个角色库恢复认证；业务表哈希未变，临时库已清理。

只在明确需要恢复这批静态配置时使用经过核对的顺序：基础数据包 → 数字补丁升序（跳过全部禁用文件）→ spread_rule_schema → spread_rule_bindings → boss_point及其他所需独立脚本。241必须在260/261之前，256必须在257之前；encounter_group 保留已存在种子行。fixed_gear 只覆盖脚本列出的旧物品。

本目录归属整理不修改线上数据库或线上进程。语法回放不等于战斗验收；当前数据包也不是当前整库的逐行快照，独立导入可能恢复旧公共策略，必须复核差异。长期记录统一见主仓库 `dev/KNOWN_ISSUES.md` 的PlayerBots阶段C“(27) SQL整合”。
