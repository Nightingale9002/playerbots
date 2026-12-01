-- Character DB; requires ai_playerbot_fixed_gear.
-- Replace only the known phase-2 Fury two-handed/empty-offhand pair.
-- Both replacements are level-70, item-level-141 one-handed weapons.
-- Preserve custom weapon pairs and missing rows. Safe to re-run.
UPDATE ai_playerbot_fixed_gear AS mainhand
JOIN ai_playerbot_fixed_gear AS offhand
  ON offhand.phase = mainhand.phase AND offhand.class = mainhand.class
 AND offhand.tab = mainhand.tab AND offhand.slot = 16
SET mainhand.item_entry = 32236, mainhand.item_name = 'Rising Tide',
    offhand.item_entry = 30881, offhand.item_name = 'Blade of Infamy'
WHERE mainhand.phase = 2 AND mainhand.class = 1 AND mainhand.tab = 1
  AND mainhand.slot = 15 AND mainhand.item_entry = 32248
  AND offhand.item_entry = 0;
