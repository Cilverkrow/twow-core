-- twow-repo#813 V1 / #379 B8 (D11): off-faction player class trainers, main train (Ä15).
-- Paladin trainers for Horde paladins (tauren 6/2, undead 5/2): Thunder Bluff, Camp Narache, Undercity, Deathknell.
-- Shaman trainers for Alliance shamans (dwarf 3/7, night elf 4/7, high elf 10/7): Ironforge, Coldridge, Darnassus,
-- Shadowglen, Alah'Thalas. Class spells only (D4: Redemption / Sense Undead / mounts / racials come as grants, not here).
-- Each template is copied from a neighbouring trainer of the same city (base entry), then given an own name, the
-- off-faction class, a display of the city's race and a shared trainer list (npc_trainer_template):
--   2990100 = copy of npc_trainer 928 (paladin, 159 rows), 2990104 = copy of npc_trainer 3344 (shaman, 176 rows).
-- Coordinates are offsets from the neighbouring trainer spawn; the owner confirms them in the client (GPS) before merge.
-- Ids: creature_template 2990100-2990108, creature guid 2990100-2990108 (range 2990100-2990149 reserved by OB-40).
--
-- Rollback (exact):
--   DELETE FROM `creature`             WHERE `guid`  BETWEEN 2990100 AND 2990108;
--   DELETE FROM `creature_template`    WHERE `entry` BETWEEN 2990100 AND 2990108;
--   DELETE FROM `npc_trainer_template` WHERE `entry` IN (2990100, 2990104);

-- 1. shared trainer lists
INSERT INTO `npc_trainer_template` (`entry`, `spell`, `spellcost`, `reqskill`, `reqskillvalue`, `reqlevel`)
SELECT 2990100, n.`spell`, n.`spellcost`, n.`reqskill`, n.`reqskillvalue`, n.`reqlevel` FROM `npc_trainer` n
 WHERE n.`entry` = 928 AND NOT EXISTS (SELECT 1 FROM `npc_trainer_template` t WHERE t.`entry` = 2990100 AND t.`spell` = n.`spell`);
INSERT INTO `npc_trainer_template` (`entry`, `spell`, `spellcost`, `reqskill`, `reqskillvalue`, `reqlevel`)
SELECT 2990104, n.`spell`, n.`spellcost`, n.`reqskill`, n.`reqskillvalue`, n.`reqlevel` FROM `npc_trainer` n
 WHERE n.`entry` = 3344 AND NOT EXISTS (SELECT 1 FROM `npc_trainer_template` t WHERE t.`entry` = 2990104 AND t.`spell` = n.`spell`);

-- 2. templates: staged in a temporary copy, then inserted once
DROP TEMPORARY TABLE IF EXISTS `tmp_b8_ct`;
CREATE TEMPORARY TABLE `tmp_b8_ct` AS SELECT * FROM `creature_template` WHERE 1 = 0;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 63098;
UPDATE `tmp_b8_ct` SET `entry` = 2990100, `name` = 'Sunwalker Ahiga', `subname` = 'Paladin Trainer', `faction` = 104,
  `display_id1` = 2096, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4471, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 2, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990100, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 63098;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 3059;
UPDATE `tmp_b8_ct` SET `entry` = 2990101, `name` = 'Sunwalker Neshoba', `subname` = 'Paladin Trainer', `faction` = 104,
  `display_id1` = 2103, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4471, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 2, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990100, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 3059;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 4595;
UPDATE `tmp_b8_ct` SET `entry` = 2990102, `name` = 'Brother Aldric Vane', `subname` = 'Paladin Trainer', `faction` = 68,
  `display_id1` = 1578, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4471, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 2, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990100, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 4595;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 2123;
UPDATE `tmp_b8_ct` SET `entry` = 2990103, `name` = 'Brother Mirell Ashgrave', `subname` = 'Paladin Trainer', `faction` = 68,
  `display_id1` = 2620, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4471, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 2, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990100, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 2123;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 5143;
UPDATE `tmp_b8_ct` SET `entry` = 2990104, `name` = 'Gorrik Earthsong', `subname` = 'Shaman Trainer', `faction` = 55,
  `display_id1` = 3399, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4652, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 7, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990104, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 5143;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 926;
UPDATE `tmp_b8_ct` SET `entry` = 2990105, `name` = 'Durgan Stoneward', `subname` = 'Shaman Trainer', `faction` = 55,
  `display_id1` = 3053, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4652, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 7, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990104, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 926;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 4219;
UPDATE `tmp_b8_ct` SET `entry` = 2990106, `name` = 'Ilyara Tidewhisper', `subname` = 'Shaman Trainer', `faction` = 80,
  `display_id1` = 1733, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4652, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 7, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990104, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 4219;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 3595;
UPDATE `tmp_b8_ct` SET `entry` = 2990107, `name` = 'Taeranis Windcaller', `subname` = 'Shaman Trainer', `faction` = 80,
  `display_id1` = 2200, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4652, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 7, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990104, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 3595;
INSERT INTO `tmp_b8_ct` SELECT * FROM `creature_template` WHERE `entry` = 80220;
UPDATE `tmp_b8_ct` SET `entry` = 2990108, `name` = 'Seer Elandor Brightwind', `subname` = 'Shaman Trainer', `faction` = 371,
  `display_id1` = 17329, `display_id2` = 0, `display_id3` = 0, `display_id4` = 0, `gossip_menu_id` = 4652, `npc_flags` = 19,
  `trainer_type` = 0, `trainer_class` = 7, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990104, `vendor_id` = 0,
  `equipment_id` = 0, `loot_id` = 0, `pickpocket_loot_id` = 0, `skinning_loot_id` = 0, `spell_list_id` = 0, `phase_quest_id` = 0,
  `racial_leader` = 0, `ai_name` = '', `script_name` = '' WHERE `entry` = 80220;
INSERT INTO `creature_template` SELECT s.* FROM `tmp_b8_ct` s
 WHERE s.`entry` BETWEEN 2990100 AND 2990108 AND NOT EXISTS (SELECT 1 FROM `creature_template` c WHERE c.`entry` = s.`entry`);
DROP TEMPORARY TABLE IF EXISTS `tmp_b8_ct`;

-- 3. spawns (after the templates)
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990100, 2990100, 1, -1033.5, 214.5, 135.7, 0.77, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990100) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990100);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990101, 2990101, 1, -2877.0, -210.5, 54.9, 4.64, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990101) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990101);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990102, 2990102, 0, 1771.0, 423.5, -57.1, 3.94, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990102) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990102);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990103, 2990103, 0, 1844.5, 1631.0, 97.0, 3.33, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990103) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990103);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990104, 2990104, 0, -4622.5, -914.5, 501.2, 6.18, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990104) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990104);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990105, 2990105, 0, -6118.0, 386.0, 395.6, 6.16, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990105) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990105);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990106, 2990106, 1, 10182.5, 2580.0, 1326.0, 4.36, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990106) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990106);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990107, 2990107, 1, 10456.0, 798.5, 1346.8, 3.75, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990107) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990107);
INSERT INTO `creature` (`guid`, `id`, `map`, `position_x`, `position_y`, `position_z`, `orientation`, `spawntimesecsmin`, `spawntimesecsmax`, `wander_distance`, `movement_type`)
SELECT 2990108, 2990108, 0, 3180.0, -2519.0, 102.0, 4.88, 300, 300, 0, 0 FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `creature` WHERE `guid` = 2990108) AND EXISTS (SELECT 1 FROM `creature_template` WHERE `entry` = 2990108);

-- 4. end-state CHECK (fails with error 4025 if any count is off)
DROP TEMPORARY TABLE IF EXISTS `tmp_check_b8`;
CREATE TEMPORARY TABLE IF NOT EXISTS `tmp_check_b8` (`ok` TINYINT NOT NULL, CHECK (`ok` = 1));
INSERT INTO `tmp_check_b8` (`ok`) SELECT
      (SELECT COUNT(*) FROM `npc_trainer_template` WHERE `entry` = 2990100) = 159
  AND (SELECT COUNT(*) FROM `npc_trainer_template` WHERE `entry` = 2990104) = 176
  AND (SELECT COUNT(*) FROM `creature_template` WHERE `entry` BETWEEN 2990100 AND 2990108 AND `trainer_type` = 0 AND `npc_flags` = 19) = 9
  AND (SELECT COUNT(*) FROM `creature_template` WHERE `entry` BETWEEN 2990100 AND 2990103 AND `trainer_class` = 2 AND `trainer_id` = 2990100) = 4
  AND (SELECT COUNT(*) FROM `creature_template` WHERE `entry` BETWEEN 2990104 AND 2990108 AND `trainer_class` = 7 AND `trainer_id` = 2990104) = 5
  AND (SELECT COUNT(*) FROM `creature` WHERE `guid` BETWEEN 2990100 AND 2990108 AND `id` = `guid`) = 9;
DROP TEMPORARY TABLE IF EXISTS `tmp_check_b8`;
