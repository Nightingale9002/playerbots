-- Target: characters. Requires ai_playerbot_priority_target with ignore_mode
-- from 20261120_target_ignore.sql. No world/NPC, spell or encounter changes.
-- ignore_mode owns these flags; do not require the retired attack_unengaged or
-- no_threat_wait columns either.
--
-- Mennu the Betrayer (17941, map 547) summons five kinds of totem. Three of
-- them are destructible and have to be killed:
--   18176 Tainted Earthgrab Totem, 18177 Tainted Stoneskin Totem,
--   20208 Mennu's Healing Ward (5 HP, heals Mennu 1% every 2 s if ignored).
-- None of them ever attacks, so they never enter combat. The DPS focus chain
-- grants eligibility through AllowsIdleTarget(), which reads the ignore_mode
-- combat bit (8); priority 5 then turns the totem into an ordered focus and
-- gives it ThreatTier 5, so DPS switches off the boss and back.
-- ignore29 = tank(1) + threat(4) + unengaged-combat gate(8) + flee(16):
-- DPS only, no threat wait, no auto-flee, kill on sight.
-- 2026-12-06: owner explicitly authorized this Mennu target-priority change.
-- Only the four entries below may change priority/ignore. Existing source,
-- reason and all other columns/entries remain unchanged.
START TRANSACTION;

INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (18176,5,'manual','Mennu Earthgrab Totem: destroy on spawn, DPS only',29)
ON DUPLICATE KEY UPDATE priority=5,ignore_mode=29;

INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (18177,5,'manual','Mennu Stoneskin Totem: destroy on spawn, DPS only',29)
ON DUPLICATE KEY UPDATE priority=5,ignore_mode=29;

INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (20208,5,'manual','Mennu Healing Ward: destroy on spawn, DPS only',29)
ON DUPLICATE KEY UPDATE priority=5,ignore_mode=29;

-- 18179 Corrupted Nova Totem carries native death prevention
-- (creature_ai_scripts 1817901 ACTION_T_SET_DEATH_PREVENTION), so it cannot be
-- killed. Exclude it from every role and handle it by walking out of the blast.
INSERT INTO ai_playerbot_priority_target (entry,priority,source,reason,ignore_mode)
VALUES (18179,0,'manual','Mennu Corrupted Nova Totem: unkillable, excluded; dodge blast',3)
ON DUPLICATE KEY UPDATE priority=0,ignore_mode=3;

COMMIT;

-- Acceptance: killable entries use 5/29 and nova uses 0/3. Existing source,
-- reason and other columns, plus every other target row, match the snapshot.
SELECT entry,priority,ignore_mode,source,reason FROM ai_playerbot_priority_target
 WHERE entry IN (18176,18177,18179,20208) ORDER BY entry;
