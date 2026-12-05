-- twow-repo#441 / #579: two Balor quests (Alliance) whose kill credits nobody gives. Main train only (Ae15: quest data).
-- OB-20, 05.12.2026. Evidence: Y:/tw/evidence/ws-30/ob20-backlog-bots-20261205 (README, test-41694.txt, test-41698.txt);
-- object lead for 41698 by OB-50 (tkalpa-41698-20261205, dc500506).
--
-- 41694 "To The Darkest Places" (QL 30): objectives are kill credits on the helpers 60072/60073/60074. The three bodies
--   are spawned (62557 Agent Flynn, 62558 Agent Cherys, 62559 Green Puddle = Elroy), each with a gossip option
--   "<Inspect the body.>" whose action_script_id is 0. Fix: that option gives the credit (gossip script, command 8),
--   shown only while 41694 is taken and incomplete (condition type 9, value2 1). Pattern: 41643 (condition 41643, script 62154).
-- 41698 "Explosives Make My Heart Go BOOM!" (QL 31): objectives are kill credits on 60075 (forge), 60076 (watchtower),
--   60077 (outer wall). The three click objects are spawned (type 2 QUESTGIVER, flags 32 = NODESPAWN): 2020178 barrel,
--   2020179 crate, 2020180 box; their gossip menus (data3 41954/41875/41876) have no rows. Fix: one option per menu with
--   a credit script and condition 41698. Pattern: GO feathers 2011045-47 (menu 20026). No gossip_menu row: ObjectMgr
--   drops a menu whose text_id is not in npc_text; options load without it and the object shows the default text.
--   Option text "<Place the explosives.>" is a placeholder (original unknown).
--
-- Players only: bots do not choose options on type-2 objects and reach the bodies only by chance (CLI-Deep 6371f6e5),
-- so both quests stay on the bot blocklist.
-- Idempotent: conditions and gossip_menu_option via INSERT IGNORE (primary keys); gossip_scripts has no unique key on id,
-- so its rows go in only while the id is free (NOT EXISTS); option updates are guarded by action_script_id = 0.
-- End-state CHECKs: the updater ignores statement results, so a wrong end state must fail (error 4025).
--
-- Rollback (exact):
--   UPDATE `gossip_menu_option` SET `action_script_id` = 0, `condition_id` = 0
--     WHERE `menu_id` IN (62557, 62558, 62559) AND `id` = 0 AND `action_script_id` BETWEEN 4169401 AND 4169403;
--   DELETE FROM `gossip_menu_option` WHERE `menu_id` IN (41954, 41875, 41876) AND `id` = 0 AND `action_script_id` BETWEEN 4169801 AND 4169803;
--   DELETE FROM `gossip_scripts` WHERE `id` BETWEEN 4169401 AND 4169403 OR `id` BETWEEN 4169801 AND 4169803;
--   DELETE FROM `conditions` WHERE `condition_entry` IN (41694, 41698) AND `type` = 9 AND `value1` = `condition_entry`;

-- ---------------------------------------------------------------- 41694
INSERT IGNORE INTO `conditions` (`condition_entry`, `type`, `value1`, `value2`, `value3`, `value4`, `flags`) VALUES
(41694, 9, 41694, 1, 0, 0, 0);   -- quest 41694 taken and not complete

-- gossip_scripts has no unique key on id (several rows per script), so insert only while the id is free.
INSERT INTO `gossip_scripts` (`id`, `delay`, `priority`, `command`, `datalong`, `datalong2`, `datalong3`, `datalong4`,
  `target_param1`, `target_param2`, `target_type`, `data_flags`, `dataint`, `dataint2`, `dataint3`, `dataint4`,
  `x`, `y`, `z`, `o`, `condition_id`, `comments`)
SELECT 4169401, 0, 0, 8, 60072, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'Agent Flynn - inspect body - credit 41694 (twow-repo#441)' FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `gossip_scripts` WHERE `id` = 4169401);
INSERT INTO `gossip_scripts` (`id`, `delay`, `priority`, `command`, `datalong`, `datalong2`, `datalong3`, `datalong4`,
  `target_param1`, `target_param2`, `target_type`, `data_flags`, `dataint`, `dataint2`, `dataint3`, `dataint4`,
  `x`, `y`, `z`, `o`, `condition_id`, `comments`)
SELECT 4169402, 0, 0, 8, 60073, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'Agent Cherys - inspect body - credit 41694 (twow-repo#441)' FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `gossip_scripts` WHERE `id` = 4169402);
INSERT INTO `gossip_scripts` (`id`, `delay`, `priority`, `command`, `datalong`, `datalong2`, `datalong3`, `datalong4`,
  `target_param1`, `target_param2`, `target_type`, `data_flags`, `dataint`, `dataint2`, `dataint3`, `dataint4`,
  `x`, `y`, `z`, `o`, `condition_id`, `comments`)
SELECT 4169403, 0, 0, 8, 60074, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'Green Puddle (Agent Elroy) - inspect body - credit 41694 (twow-repo#441)' FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `gossip_scripts` WHERE `id` = 4169403);

UPDATE `gossip_menu_option` SET `action_script_id` = 4169401, `condition_id` = 41694
WHERE `menu_id` = 62557 AND `id` = 0 AND `action_script_id` = 0;
UPDATE `gossip_menu_option` SET `action_script_id` = 4169402, `condition_id` = 41694
WHERE `menu_id` = 62558 AND `id` = 0 AND `action_script_id` = 0;
UPDATE `gossip_menu_option` SET `action_script_id` = 4169403, `condition_id` = 41694
WHERE `menu_id` = 62559 AND `id` = 0 AND `action_script_id` = 0;

-- End state. The updater ignores statement results, so a wrong end state must fail here.
CREATE TEMPORARY TABLE IF NOT EXISTS `tmp_check_41694` (`ok` TINYINT(1) NOT NULL CHECK (`ok` = 1));
INSERT INTO `tmp_check_41694` (`ok`)
SELECT (SELECT COUNT(*) FROM `gossip_menu_option` o JOIN `gossip_scripts` s ON s.`id` = o.`action_script_id`
        WHERE o.`menu_id` IN (62557, 62558, 62559) AND o.`id` = 0 AND o.`condition_id` = 41694
          AND s.`command` = 8 AND s.`datalong` = o.`menu_id` - 62557 + 60072) = 3
   AND (SELECT COUNT(*) FROM `conditions` WHERE `condition_entry` = 41694 AND `type` = 9 AND `value1` = 41694) = 1;

-- ---------------------------------------------------------------- 41698
INSERT IGNORE INTO `conditions` (`condition_entry`, `type`, `value1`, `value2`, `value3`, `value4`, `flags`) VALUES
(41698, 9, 41698, 1, 0, 0, 0);   -- quest 41698 taken and not complete

-- gossip_scripts has no unique key on id, so insert only while the id is free.
INSERT INTO `gossip_scripts` (`id`, `delay`, `priority`, `command`, `datalong`, `datalong2`, `datalong3`, `datalong4`,
  `target_param1`, `target_param2`, `target_type`, `data_flags`, `dataint`, `dataint2`, `dataint3`, `dataint4`,
  `x`, `y`, `z`, `o`, `condition_id`, `comments`)
SELECT 4169801, 0, 0, 8, 60075, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'Unremarkable Barrel - place explosives - credit 41698 forge (twow-repo#441)' FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `gossip_scripts` WHERE `id` = 4169801);
INSERT INTO `gossip_scripts` (`id`, `delay`, `priority`, `command`, `datalong`, `datalong2`, `datalong3`, `datalong4`,
  `target_param1`, `target_param2`, `target_type`, `data_flags`, `dataint`, `dataint2`, `dataint3`, `dataint4`,
  `x`, `y`, `z`, `o`, `condition_id`, `comments`)
SELECT 4169802, 0, 0, 8, 60076, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'Unremarkable Crate - place explosives - credit 41698 watchtower (twow-repo#441)' FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `gossip_scripts` WHERE `id` = 4169802);
INSERT INTO `gossip_scripts` (`id`, `delay`, `priority`, `command`, `datalong`, `datalong2`, `datalong3`, `datalong4`,
  `target_param1`, `target_param2`, `target_type`, `data_flags`, `dataint`, `dataint2`, `dataint3`, `dataint4`,
  `x`, `y`, `z`, `o`, `condition_id`, `comments`)
SELECT 4169803, 0, 0, 8, 60077, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'Unremarkable Box - place explosives - credit 41698 outer wall (twow-repo#441)' FROM DUAL WHERE NOT EXISTS (SELECT 1 FROM `gossip_scripts` WHERE `id` = 4169803);

-- Columns as in the feather option (menu 20026): option_id 1 GOSSIP, npcflag 0, action_menu_id -1 (close).
INSERT IGNORE INTO `gossip_menu_option` (`menu_id`, `id`, `option_icon`, `option_text`, `option_broadcast_text`, `option_id`,
  `npc_option_npcflag`, `action_menu_id`, `action_poi_id`, `action_script_id`, `box_coded`, `box_money`, `box_text`,
  `box_broadcast_text`, `condition_id`) VALUES
(41954, 0, 0, '<Place the explosives.>', 0, 1, 0, -1, 0, 4169801, 0, 0, NULL, 0, 41698),
(41875, 0, 0, '<Place the explosives.>', 0, 1, 0, -1, 0, 4169802, 0, 0, NULL, 0, 41698),
(41876, 0, 0, '<Place the explosives.>', 0, 1, 0, -1, 0, 4169803, 0, 0, NULL, 0, 41698);

-- End state. The updater ignores statement results, so a wrong end state must fail here.
CREATE TEMPORARY TABLE IF NOT EXISTS `tmp_check_41698` (`ok` TINYINT(1) NOT NULL CHECK (`ok` = 1));
INSERT INTO `tmp_check_41698` (`ok`)
SELECT (SELECT COUNT(*) FROM `gameobject_template` g
          JOIN `gossip_menu_option` o ON o.`menu_id` = g.`data3` AND o.`id` = 0 AND o.`condition_id` = 41698
          JOIN `gossip_scripts` s ON s.`id` = o.`action_script_id`
        WHERE s.`command` = 8
          AND ((g.`entry` = 2020178 AND s.`datalong` = 60075) OR (g.`entry` = 2020179 AND s.`datalong` = 60076)
            OR (g.`entry` = 2020180 AND s.`datalong` = 60077))) = 3
   AND (SELECT COUNT(*) FROM `gossip_scripts` WHERE `id` BETWEEN 4169801 AND 4169803) = 3
   AND (SELECT COUNT(*) FROM `conditions` WHERE `condition_entry` = 41698 AND `type` = 9 AND `value1` = 41698) = 1;

