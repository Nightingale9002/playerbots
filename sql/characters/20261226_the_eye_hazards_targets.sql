-- Characters. Requires ground_hazard with source_type, aura_hazard and
-- priority_target with ignore_mode. Preserve existing keys.
-- Ember death (ACID 1955101): 34133 hits 15 yd. Let the assigned tank hold it.
-- Al'ar: 35380 pulses 35383. Kael: 36730 expires into 36731 (6 yd hit,
-- 10 yd persistent area). Clear the full footprint before the marker expires.
INSERT IGNORE INTO ai_playerbot_ground_hazard
    (map, entry, source_type, spell, radius, required_aura, scan_range, warning, avoid, dodge_roles, enabled, note)
VALUES
    (550, 19551, 0, 34133, 15, 0, 40, 0, 1, 14, 1, 'Alar Ember Blast on death - non-tanks'),
    (550, 20602, 0, 35383, 0, 35380, 40, 0, 1, 0, 1, 'Alar Flame Patch'),
    (550, 21369, 0, 36731, 10, 36730, 40, 1, 1, 0, 1, 'Kael Flame Strike before detonation');

-- Post-2.0.3 Solarian. Expiry triggers 42787 via effect 2 of 42783.
-- The periodic 42784 is a dummy and has no school damage effect.
INSERT IGNORE INTO ai_playerbot_aura_hazard
    (map, boss_entry, aura_spell, damage_spell, effect_index, margin, enabled)
VALUES
    (550, 18805, 42783, 42787, 0, 0.75, 1);

-- Solarian summons start on a random player. Bit 4 skips threat only, not initial engagement.
-- The priest heals with 33387. Phoenix eggs are passive and hatch after 15 s.
-- The egg rule excludes tanks and allows DPS to hit the unengaged egg.
INSERT IGNORE INTO ai_playerbot_priority_target
    (entry, priority, ignore_mode, source, reason)
VALUES
    (18925, 0, 4, 'the_eye', 'Solarium Agent: random initial threat'),
    (18806, 5, 4, 'the_eye', 'Solarium Priest: Great Heal'),
    (20064, 0, 4, 'the_eye', 'Thaladred: gaze resets threat'),
    (21268, 0, 4, 'the_eye', 'Netherstrand Longbow: threat resets at close range'),
    (21364, 5, 13, 'the_eye', 'Kael Phoenix Egg: stop rebirth');
