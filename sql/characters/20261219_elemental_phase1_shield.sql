-- Character DB. Apply after the 2026-12-12 fixed gear and gem migrations.
-- In one transaction, lock the two target rows. Require gear 33332 or 29268
-- and either the listed 33332 gem plan or no gem row. Then execute and verify.
UPDATE ai_playerbot_fixed_gear
SET item_entry = 29268, item_name = 'Mazthoril Honor Shield'
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 33332;

-- The new shield has no sockets. A stale row invalidates the whole fixed gem plan.
DELETE FROM ai_playerbot_fixed_gems
WHERE phase = 1 AND class = 7 AND tab = 0 AND slot = 16 AND item_entry = 33332
  AND enchant_1 = 3118 AND enchant_2 = 0 AND enchant_3 = 0;
