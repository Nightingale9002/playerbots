-- Target: characters. Requires ai_playerbot_priority_target with ignore_mode
-- from 20261120_target_ignore.sql. No world/NPC or encounter-timer changes.
-- ignore_mode owns these flags; do not require the retired no_threat_wait column.
START TRANSACTION;
-- 24320 has 42 native HP and a six-second arming timer. Kill instead of flee.
-- ignore29: tank(1) + threat(4) + unengaged-combat gate(8) + automatic flee(16).
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (24320,5,'manual','Fire Nova Totem: destroy before detonation; DPS only',29)
-- Storage low modes are 0=none,1=tank,2=all,3=DPS; merge tank without
-- accidentally turning an existing all-role exclusion into DPS-only.
ON DUPLICATE KEY UPDATE priority=5,
  ignore_mode=(ignore_mode&252)|IF(ignore_mode&2,2,1)|28;

-- Keep Gazakroth controlled while an owner is available. If orphaned, the
-- encounter kill queue releases him to DPS. His random spells need no tank.
-- ignore5: tank(1) + threat(4). Preserve any existing priority/other ignore bits.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (24244,4,'manual','Gazakroth: control when assigned; orphan DPS kill without tank',5)
ON DUPLICATE KEY UPDATE ignore_mode=(ignore_mode&252)|IF(ignore_mode&2,2,1)|4;
COMMIT;
