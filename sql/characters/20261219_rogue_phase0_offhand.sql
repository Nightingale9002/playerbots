-- Character DB; requires ai_playerbot_fixed_gear. Apply after the 2026-12-12 gear migration.
-- Replace the feral-AP hammer only where it is still the 115-tier rogue offhand.
-- Assassination uses a dagger. Combat and Subtlety use a fast sword for their sword talents.
UPDATE ai_playerbot_fixed_gear
SET item_entry = CASE WHEN tab = 0 THEN 37597 ELSE 28189 END,
    item_name = CASE WHEN tab = 0 THEN 'Direbrew''s Shanker' ELSE 'Latro''s Shifting Sword' END
WHERE phase = 0 AND class = 4 AND tab IN (0, 1, 2) AND slot = 16
  AND item_entry = 21268;
