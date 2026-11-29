-- Characters DB. Repair the level-128 bear loadout's caster helm and weapon.
-- Reuse established bear items within the same ceiling; keep the two Malorne
-- pieces. Match the shipped old entries so custom loadouts remain untouched.
START TRANSACTION;
UPDATE ai_playerbot_fixed_gear
SET item_entry = 32088, item_name = 'Cowl of Beastly Rage'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 0 AND item_entry = 33972;
UPDATE ai_playerbot_fixed_gear
SET item_entry = 29171, item_name = 'Earthwarden'
WHERE phase = 1 AND class = 11 AND tab = 3 AND slot = 15 AND item_entry = 27757;
COMMIT;
