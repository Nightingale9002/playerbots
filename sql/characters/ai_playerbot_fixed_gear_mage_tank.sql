-- Mage tank for Maulgar / Krosh (map 565): phase 0, class 8, role tab 3.
-- Target: character database (tbccharacters).
-- Prerequisite: ai_playerbot_fixed_gear.sql has created ai_playerbot_fixed_gear.
-- Requires the mage-tank role override; the original talent spec is retained.
-- INSERT IGNORE fills missing slots and preserves existing operator values.
-- All items are mage-legal at level 70, have normal sources and ItemLevel <= 115.
-- Stamina first, with exact equipment spell-hit 150 and generic spell-power >= 550.
-- Hit budget is for the fire talent template; arcane presets have different needs.
-- Head enchant 3002 adds 14 spell hit: 150 base + 14 = 164 equipment spell hit.
-- All selected items have no sockets; gems/socket bonuses add no spell hit.
-- Fireball receives 3% from talents; Spellsteal receives the current arcane 6%.
-- Items + passive equip spells: stamina=582, spell-hit=150, spell-power=530, intellect=227.
-- Passive set contribution: stamina=0, spell-hit=0, spell-power=23, intellect=0.
-- No gems, socket bonuses, enchants, talents, buffs, item uses or procs counted.
-- A two-handed staff requires an empty offhand; shirt and tabard are also empty.

INSERT IGNORE INTO `ai_playerbot_fixed_gear` (`phase`,`class`,`tab`,`slot`,`item_entry`,`item_name`) VALUES
(0,8,3,0,27781,'Demonfang Ritual Helm'),
(0,8,3,1,34680,'Shattered Sun Pendant of Resolve'),
(0,8,3,2,28726,'Mantle of the Mind Flayer'),
(0,8,3,3,0,''),
(0,8,3,4,21855,'Netherweave Tunic'),
(0,8,3,5,27795,'Sash of Serpentra'),
(0,8,3,6,27948,'Trousers of Oblivion'),
(0,8,3,7,27821,'Extravagant Boots of Malice'),
(0,8,3,8,21849,'Netherweave Bracers'),
(0,8,3,9,27537,'Gloves of Oblivion'),
(0,8,3,10,28555,'Seal of the Exorcist'),
(0,8,3,11,29172,'Ashyen''s Gift'),
(0,8,3,12,34473,'Commendation of Kael''thas'),
(0,8,3,13,31859,'Darkmoon Card: Madness'),
(0,8,3,14,27981,'Sethekk Oracle Cloak'),
(0,8,3,15,28633,'Staff of Infinite Mysteries'),
(0,8,3,16,0,''),
(0,8,3,17,27890,'Wand of the Netherwing'),
(0,8,3,18,0,'');
