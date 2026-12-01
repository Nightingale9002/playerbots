-- Character DB; requires ai_playerbot_fixed_gear.
-- A shaman-only relic in the phase-1 Protection warrior ranged slot makes
-- the whole gear transaction fail. Restore the previous legal bow.
-- Preserve custom choices and missing rows. Safe to re-run.
UPDATE ai_playerbot_fixed_gear
SET item_entry = 28772, item_name = 'Sunfury Bow of the Phoenix'
WHERE phase = 1 AND class = 1 AND tab = 2 AND slot = 17
  AND item_entry = 30023;
