-- PlayerBots character database. No prior bot table required.
-- Add named-target mechanics by aura ID; the shared healer has no map filter.
-- Reapplying preserves operator edits to existing rows.
CREATE TABLE IF NOT EXISTS ai_playerbot_priority_heal_aura (
    spell_id MEDIUMINT UNSIGNED NOT NULL,
    enabled TINYINT UNSIGNED NOT NULL DEFAULT 1,
    comment VARCHAR(160) NOT NULL DEFAULT '',
    PRIMARY KEY (spell_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

INSERT IGNORE INTO ai_playerbot_priority_heal_aura
    (spell_id,enabled,comment) VALUES
    (43093,1,'Zuljin: Grievous Throw; heal to full'),
    (42583,1,'Zuljin: Claw Rage; heal to full, protection handled separately'),
    (43153,1,'Zuljin: Lynx Rush bleeding; heal to full');

INSERT IGNORE INTO ai_playerbot_priority_heal_aura
    (spell_id,enabled,comment) VALUES
    (37850,1,'Morogrim: Watery Grave 1'),
    (38023,1,'Morogrim: Watery Grave 2'),
    (38024,1,'Morogrim: Watery Grave 3'),
    (38025,1,'Morogrim: Watery Grave 4');
