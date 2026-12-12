-- Character database. Omor the Unscarred's named-player aura separation.
-- Normal: 30695 periodically triggers 30697; heroic: 37566 triggers 39298.
-- Effect1 of each triggered spell is SCHOOL_DAMAGE with SpellRadius 18 (15 yd).
-- Only the marked player moves, using the existing shared aura-hazard movement.
-- Radius, receiving allies' combat reach and the 0.75 yd margin are handled by
-- AuraHazardRules / the shared hazard model; do not store a guessed radius here.
-- Ring seats use the shared inner/outer planner: melee stay in attack range;
-- ranged and healers take separate points on the 18 yd outer ring at engagement.
-- Requires the matching Omor EncounterLayout binding and existing spread tables.
-- Only add missing primary-key rows; preserve existing operator settings.
START TRANSACTION;
INSERT IGNORE INTO `ai_playerbot_aura_hazard`
(`map`,`boss_entry`,`aura_spell`,`damage_spell`,`effect_index`,`margin`,`enabled`)
VALUES (543,17308,30695,30697,0,0.75,1),
       (543,17308,37566,39298,0,0.75,1);
INSERT IGNORE INTO `ai_playerbot_boss_point` (`map`,`boss_entry`,`x`,`y`,`z`)
VALUES (543,17308,-1122.34,1718.41,89.4315);
INSERT IGNORE INTO `ai_playerbot_spread_rule`
(`map`,`boss_entry`,`enabled`,`layout`,`radius_min`,`radius_max`,`preferred_radius`,
 `min_separation`,`move_role_mask`,`count_role_mask`,`center_set`,`center_x`,`center_y`,`center_z`)
VALUES (543,17308,1,'ring',0,30,18,15,31,31,1,-1122.34,1718.41,89.4315);
-- Retire only the two exact public legacy rules replaced by these bindings.
-- Generic flee moves relative to the enemy, not away from the marked player's
-- allies; leaving both mechanisms active gives them competing movement goals.
DELETE FROM `ai_playerbot_custom_strategy`
WHERE `owner`=0 AND `name`='boss_17308'
  AND ((`idx`=1 AND `action_line`='has aura::spellid::30695>flee!90')
    OR (`idx`=2 AND `action_line`='has aura::spellid::37566>flee!90'));
COMMIT;
