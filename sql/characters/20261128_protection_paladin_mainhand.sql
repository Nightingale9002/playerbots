-- Character database; requires ai_playerbot_fixed_gear.
-- Only replace the known phase-0 healing mace. Preserve custom mainhands,
-- other phases/specs/slots and missing rows. Re-running changes nothing.
-- Runtime cache refreshes on demand every 60 seconds; gear changes out of combat.
UPDATE ai_playerbot_fixed_gear
SET item_entry = 32660, item_name = 'Crystalforged Sword'
WHERE phase = 0 AND class = 2 AND tab = 1 AND slot = 15 AND item_entry = 28522;
