-- Character database. Data-only binding for the Arcane Watchman's Overload.
-- The watchman (16485) marks an enemy player with 29768; the aura's periodic
-- trigger deals 29766, whose area damage is centred on the marked player, so
-- only that carrier moves away from the party while everyone else stays as a
-- separation constraint. This replaces the hardcoded `bot->HasAura(29768)`
-- gates that used to live in DpsFsm.cpp.
--
-- effect_index 0 = Effect1 of 29766 (SPELL_EFFECT_SCHOOL_DAMAGE, radius from
-- its EffectRadiusIndex). AuraHazardRules.h derives the radius from the DBC,
-- so no radius is stored here.
-- Existing bindings are authoritative: only add the missing primary-key row.
START TRANSACTION;
INSERT IGNORE INTO `ai_playerbot_aura_hazard`
(`map`,`boss_entry`,`aura_spell`,`damage_spell`,`effect_index`,`margin`,`enabled`)
VALUES (532,16485,29768,29766,0,0.75,1);
COMMIT;
