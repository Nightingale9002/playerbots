-- Characters DB. The level-128 bear loadout uses four Malorne pieces:
-- head 29098, shoulders 29100, hands 29097, legs 29099.
-- Hands and legs already match the shipped template. Keep the armor chest.
-- Accept the original caster helm and the preceding defensive-gear repair.
START TRANSACTION;
UPDATE ai_playerbot_fixed_gear
SET item_entry = 29098, item_name = 'Stag-Helm of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry IN (33972, 32088);
UPDATE ai_playerbot_fixed_gear
SET item_entry = 29100, item_name = 'Mantle of Malorne'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 2 AND item_entry = 33300;
COMMIT;
