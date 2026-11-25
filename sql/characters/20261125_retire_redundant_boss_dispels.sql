-- Character database (tbccharacters); requires ai_playerbot_custom_strategy.
-- Retire reviewed public Boss dispel duplicates; native healer/cure/hunter paths remain.
-- Exact name + idx + owner + old action guards preserve private and edited rules.
-- 2026-11-25 local baseline: delete 18 dispel-only rows; update 1 mixed row.
-- Keep Skarloc's use trinket!95; never delete all rules for a Boss or compact idx.
-- Repeating this patch makes no changes. No DDL, broad LIKE delete, or reload.
-- After importing an older PlayerBots data baseline, apply this patch as well.
-- Cached strategies read the change on normal strategy rebuild/server maintenance.

START TRANSACTION;

DELETE FROM `ai_playerbot_custom_strategy` WHERE
(CAST(`name` AS BINARY)=CAST('boss_17377' AS BINARY) AND `idx`=1 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::30937>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_17377' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::30938>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_17862' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::15654>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_17879' AS BINARY) AND `idx`=1 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::31467>dispel magic!60,cleanse magic!59' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_17881' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('dispel enrage>tranquilizing shot!40' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18170' AS BINARY) AND `idx`=3 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::21068>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18171' AS BINARY) AND `idx`=1 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::21068>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18171' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::31977>remove curse!55' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18172' AS BINARY) AND `idx`=1 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::21068>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18344' AS BINARY) AND `idx`=3 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::32365>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18472' AS BINARY) AND `idx`=1 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('val::or::{trigger::has aura::spellid::15039,trigger::has aura::spellid::12548,trigger::has aura::spellid::33534,trigger::has aura::spellid::33620}>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18472' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('val::or::{trigger::has aura::spellid::15616,trigger::has aura::spellid::21401,trigger::has aura::spellid::38135,trigger::has aura::spellid::38136}>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18472' AS BINARY) AND `idx`=3 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('val::or::{trigger::has aura::spellid::33526::greater or equal::3,trigger::has aura::spellid::33527::greater or equal::3,trigger::has aura::spellid::33528::greater or equal::3,trigger::has aura::spellid::33529::greater or equal::3}>dispel magic!60,cleanse magic!55' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18472' AS BINARY) AND `idx`=4 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('val::or::{trigger::has aura::spellid::38141::greater or equal::3,trigger::has aura::spellid::38138::greater or equal::3,trigger::has aura::spellid::38142::greater or equal::3,trigger::has aura::spellid::38143::greater or equal::3}>dispel magic!60,cleanse magic!55' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18473' AS BINARY) AND `idx`=1 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::35032>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_18473' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('val::or::{trigger::has aura::spellid::38245,trigger::has aura::spellid::43309}>dispel magic!55,cleanse magic!50' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_19218' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::35311>cure poison!85,anti-venom!80' AS BINARY))
 OR (CAST(`name` AS BINARY)=CAST('boss_19710' AS BINARY) AND `idx`=2 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::35311>cure poison!85,anti-venom!80' AS BINARY));

UPDATE `ai_playerbot_custom_strategy` SET `action_line`='has aura::spellid::13005>use trinket!95'
WHERE CAST(`name` AS BINARY)=CAST('boss_17862' AS BINARY) AND `idx`=1 AND `owner`=0 AND CAST(`action_line` AS BINARY)=CAST('has aura::spellid::13005>use trinket!95,cleanse magic!50,dispel magic!50' AS BINARY);

COMMIT;
