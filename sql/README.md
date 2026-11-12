# TBC 数据入口变更

TBC PlayerBots 扩展数据统一从主仓库 `contrib/playerbot-data/` 的版本包导入**角色数据库**。不要递归执行此目录的 SQL。

旧 TBC、共用世界库 bot 数据与角色库 bot 种子已移至 `deprecated/` 并改用 `.sql.disabled` 后缀，仅保留来源，不再是安装或升级入口。Classic/WotLK 历史脚本未迁移为当前 TBC 包，不得用于本服。AHBot 自有表和原生世界表索引属于各自设施，不是本次 bot 策略/路线数据包；不能凭 `ai_playerbot_` 文件名前缀批量移动它们的数据库归属。

部署、验证和迁移说明见主仓库 `contrib/playerbot-data/README.md`。实际状态见 `dev/KNOWN_ISSUES.md` 的 PlayerBots 章节。
