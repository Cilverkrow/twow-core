-- twow-repo#379 phase B1 / #813 V1, main train only (Ae15: new world rows). OB-20, 06.12.2026.
-- New bot race/class pairs: 6/2 tauren paladin, 4/7 night elf shaman, 10/7 high elf shaman.
-- Design: twow-repo docs/design/race-class-expansion-379.md section 2 (owner decisions 04.10.2026: D8 A, D9, D10 as recommended).
-- Template rule (core#165): copy a pair of the same class, swap the race parts, stats = template + constant race offset.
--   6/2  = human paladin (1,2)  + tauren-human priest offset (+5 str, -5 agi, +2 sta, -5 int, +2 spi); start of (6,1).
--   4/7  = orc shaman (2,7)     + NE-orc offset (-6, +8, -3, +3, -3); start of (4,1).
--   10/7 = orc shaman (2,7)     + human-orc offset (-3, +3, -2, +3, -3) (D8 A); start of (10,2).
-- Start outfits (D10): tauren food 4540, NE food 4536, high elf 80250/80251; no totem at start.
-- Each pair is only written while it has no rows in that table (replay-safe). playercreateinfo comes last and only
-- when the pair has all 60 level rows, so a broken stats step never creates a playable pair.
-- End-state CHECK: the updater ignores statement results, so a wrong end state must fail (error 4025).
-- Rollback (exact; the three pairs did not exist before):
--   DELETE FROM `playercreateinfo`        WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7));
--   DELETE FROM `playercreateinfo_item`   WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7));
--   DELETE FROM `playercreateinfo_action` WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7));
--   DELETE FROM `playercreateinfo_spell`  WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7));
--   DELETE FROM `player_levelstats`       WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7));

-- ---------------------------------------------------------------- player_levelstats (60 per pair)
INSERT INTO `player_levelstats` (`race`, `class`, `level`, `str`, `agi`, `sta`, `inte`, `spi`)
SELECT 6, 2, `level`, CAST(`str` AS SIGNED) + 5, CAST(`agi` AS SIGNED) - 5, CAST(`sta` AS SIGNED) + 2,
       CAST(`inte` AS SIGNED) - 5, CAST(`spi` AS SIGNED) + 2
  FROM `player_levelstats` WHERE `race` = 1 AND `class` = 2
   AND NOT EXISTS (SELECT 1 FROM `player_levelstats` WHERE `race` = 6 AND `class` = 2);

INSERT INTO `player_levelstats` (`race`, `class`, `level`, `str`, `agi`, `sta`, `inte`, `spi`)
SELECT 4, 7, `level`, CAST(`str` AS SIGNED) - 6, CAST(`agi` AS SIGNED) + 8, CAST(`sta` AS SIGNED) - 3,
       CAST(`inte` AS SIGNED) + 3, CAST(`spi` AS SIGNED) - 3
  FROM `player_levelstats` WHERE `race` = 2 AND `class` = 7
   AND NOT EXISTS (SELECT 1 FROM `player_levelstats` WHERE `race` = 4 AND `class` = 7);

INSERT INTO `player_levelstats` (`race`, `class`, `level`, `str`, `agi`, `sta`, `inte`, `spi`)
SELECT 10, 7, `level`, CAST(`str` AS SIGNED) - 3, CAST(`agi` AS SIGNED) + 3, CAST(`sta` AS SIGNED) - 2,
       CAST(`inte` AS SIGNED) + 3, CAST(`spi` AS SIGNED) - 3
  FROM `player_levelstats` WHERE `race` = 2 AND `class` = 7
   AND NOT EXISTS (SELECT 1 FROM `player_levelstats` WHERE `race` = 10 AND `class` = 7);

-- ---------------------------------------------------------------- playercreateinfo_spell (39 / 41 / 40)
-- 6/2: (1,2) minus the human race spells, plus Orcish, Taurahe and the four tauren racials.
INSERT INTO `playercreateinfo_spell` (`race`, `class`, `spell`, `note`)
SELECT 6, 2, s.`spell`, s.`note` FROM `playercreateinfo_spell` s
 WHERE s.`race` = 1 AND s.`class` = 2 AND s.`spell` NOT IN (668, 20597, 20598, 20599, 20600, 20864)
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo_spell` WHERE `race` = 6 AND `class` = 2);
INSERT INTO `playercreateinfo_spell` (`race`, `class`, `spell`, `note`)
SELECT 6, 2, t.`entry`, t.`name` FROM `spell_template` t
 WHERE t.`entry` IN (669, 670, 20549, 20550, 20551, 20552)
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo_spell` p WHERE p.`race` = 6 AND p.`class` = 2 AND p.`spell` = t.`entry`);

-- 4/7: (2,7) minus the orc race spells, plus Common, Darnassian and the night elf racials.
INSERT INTO `playercreateinfo_spell` (`race`, `class`, `spell`, `note`)
SELECT 4, 7, s.`spell`, s.`note` FROM `playercreateinfo_spell` s
 WHERE s.`race` = 2 AND s.`class` = 7 AND s.`spell` NOT IN (669, 20572, 20573, 20574, 21563)
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo_spell` WHERE `race` = 4 AND `class` = 7);
INSERT INTO `playercreateinfo_spell` (`race`, `class`, `spell`, `note`)
SELECT 4, 7, t.`entry`, t.`name` FROM `spell_template` t
 WHERE t.`entry` IN (668, 671, 20580, 20582, 20583, 20585, 21009)
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo_spell` p WHERE p.`race` = 4 AND p.`class` = 7 AND p.`spell` = t.`entry`);

-- 10/7: (2,7) minus the orc race spells, plus Common, Thalassian and the high elf racials (mana variant 46021;
-- 52524 exists only on 10/1 and is left out on purpose).
INSERT INTO `playercreateinfo_spell` (`race`, `class`, `spell`, `note`)
SELECT 10, 7, s.`spell`, s.`note` FROM `playercreateinfo_spell` s
 WHERE s.`race` = 2 AND s.`class` = 7 AND s.`spell` NOT IN (669, 20572, 20573, 20574, 21563)
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo_spell` WHERE `race` = 10 AND `class` = 7);
INSERT INTO `playercreateinfo_spell` (`race`, `class`, `spell`, `note`)
SELECT 10, 7, t.`entry`, t.`name` FROM `spell_template` t
 WHERE t.`entry` IN (668, 813, 26290, 46021, 46022, 52523)
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo_spell` p WHERE p.`race` = 10 AND p.`class` = 7 AND p.`spell` = t.`entry`);

-- ---------------------------------------------------------------- playercreateinfo_action (6 per pair)
INSERT INTO `playercreateinfo_action` (`race`, `class`, `button`, `action`, `type`)
SELECT v.* FROM (
  SELECT 6 r, 2 c, 0 b, 6603 a, 0 t UNION ALL SELECT 6, 2, 1, 21084, 0 UNION ALL SELECT 6, 2, 2, 635, 0
  UNION ALL SELECT 6, 2, 3, 20549, 0 UNION ALL SELECT 6, 2, 10, 159, 128 UNION ALL SELECT 6, 2, 11, 4540, 128) v
 WHERE NOT EXISTS (SELECT 1 FROM `playercreateinfo_action` WHERE `race` = 6 AND `class` = 2);

INSERT INTO `playercreateinfo_action` (`race`, `class`, `button`, `action`, `type`)
SELECT v.* FROM (
  SELECT 4 r, 7 c, 0 b, 6603 a, 0 t UNION ALL SELECT 4, 7, 1, 403, 0 UNION ALL SELECT 4, 7, 2, 331, 0
  UNION ALL SELECT 4, 7, 3, 20580, 0 UNION ALL SELECT 4, 7, 10, 159, 128 UNION ALL SELECT 4, 7, 11, 4536, 128) v
 WHERE NOT EXISTS (SELECT 1 FROM `playercreateinfo_action` WHERE `race` = 4 AND `class` = 7);

INSERT INTO `playercreateinfo_action` (`race`, `class`, `button`, `action`, `type`)
SELECT v.* FROM (
  SELECT 10 r, 7 c, 0 b, 6603 a, 0 t UNION ALL SELECT 10, 7, 1, 403, 0 UNION ALL SELECT 10, 7, 2, 331, 0
  UNION ALL SELECT 10, 7, 3, 46021, 0 UNION ALL SELECT 10, 7, 10, 80250, 128 UNION ALL SELECT 10, 7, 11, 80251, 128) v
 WHERE NOT EXISTS (SELECT 1 FROM `playercreateinfo_action` WHERE `race` = 10 AND `class` = 7);

-- ---------------------------------------------------------------- playercreateinfo_item (7 per pair, D10)
INSERT INTO `playercreateinfo_item` (`race`, `class`, `itemid`, `amount`)
SELECT v.* FROM (
  SELECT 6 r, 2 c, 43 i, 1 n UNION ALL SELECT 6, 2, 44, 1 UNION ALL SELECT 6, 2, 45, 1 UNION ALL SELECT 6, 2, 2361, 1
  UNION ALL SELECT 6, 2, 159, 2 UNION ALL SELECT 6, 2, 4540, 4 UNION ALL SELECT 6, 2, 6948, 1) v
 WHERE NOT EXISTS (SELECT 1 FROM `playercreateinfo_item` WHERE `race` = 6 AND `class` = 2);

INSERT INTO `playercreateinfo_item` (`race`, `class`, `itemid`, `amount`)
SELECT v.* FROM (
  SELECT 4 r, 7 c, 36 i, 1 n UNION ALL SELECT 4, 7, 153, 1 UNION ALL SELECT 4, 7, 154, 1 UNION ALL SELECT 4, 7, 159, 2
  UNION ALL SELECT 4, 7, 4536, 4 UNION ALL SELECT 4, 7, 6948, 1) v
 WHERE NOT EXISTS (SELECT 1 FROM `playercreateinfo_item` WHERE `race` = 4 AND `class` = 7);

INSERT INTO `playercreateinfo_item` (`race`, `class`, `itemid`, `amount`)
SELECT v.* FROM (
  SELECT 10 r, 7 c, 36 i, 1 n UNION ALL SELECT 10, 7, 153, 1 UNION ALL SELECT 10, 7, 154, 1
  UNION ALL SELECT 10, 7, 80250, 2 UNION ALL SELECT 10, 7, 80251, 4 UNION ALL SELECT 10, 7, 6948, 1) v
 WHERE NOT EXISTS (SELECT 1 FROM `playercreateinfo_item` WHERE `race` = 10 AND `class` = 7);

-- ---------------------------------------------------------------- playercreateinfo (last; only with 60 level rows)
INSERT INTO `playercreateinfo` (`race`, `class`, `map`, `zone`, `position_x`, `position_y`, `position_z`, `orientation`)
SELECT 6, 2, `map`, `zone`, `position_x`, `position_y`, `position_z`, `orientation` FROM `playercreateinfo`
 WHERE `race` = 6 AND `class` = 1
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo` WHERE `race` = 6 AND `class` = 2)
   AND (SELECT COUNT(*) FROM `player_levelstats` WHERE `race` = 6 AND `class` = 2) = 60;

INSERT INTO `playercreateinfo` (`race`, `class`, `map`, `zone`, `position_x`, `position_y`, `position_z`, `orientation`)
SELECT 4, 7, `map`, `zone`, `position_x`, `position_y`, `position_z`, `orientation` FROM `playercreateinfo`
 WHERE `race` = 4 AND `class` = 1
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo` WHERE `race` = 4 AND `class` = 7)
   AND (SELECT COUNT(*) FROM `player_levelstats` WHERE `race` = 4 AND `class` = 7) = 60;

INSERT INTO `playercreateinfo` (`race`, `class`, `map`, `zone`, `position_x`, `position_y`, `position_z`, `orientation`)
SELECT 10, 7, `map`, `zone`, `position_x`, `position_y`, `position_z`, `orientation` FROM `playercreateinfo`
 WHERE `race` = 10 AND `class` = 2
   AND NOT EXISTS (SELECT 1 FROM `playercreateinfo` WHERE `race` = 10 AND `class` = 7)
   AND (SELECT COUNT(*) FROM `player_levelstats` WHERE `race` = 10 AND `class` = 7) = 60;

-- ---------------------------------------------------------------- end state
CREATE TEMPORARY TABLE IF NOT EXISTS `tmp_check_379b1` (`ok` TINYINT(1) NOT NULL CHECK (`ok` = 1));
INSERT INTO `tmp_check_379b1` (`ok`)
SELECT (SELECT COUNT(*) FROM `player_levelstats` WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7))) = 180
   AND (SELECT COUNT(*) FROM `player_levelstats` WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7))
         AND (`str` NOT BETWEEN 1 AND 255 OR `agi` NOT BETWEEN 1 AND 255 OR `sta` NOT BETWEEN 1 AND 255
              OR `inte` NOT BETWEEN 1 AND 255 OR `spi` NOT BETWEEN 1 AND 255)) = 0
   AND (SELECT COUNT(*) FROM `playercreateinfo_spell` WHERE `race` = 6 AND `class` = 2) = 39
   AND (SELECT COUNT(*) FROM `playercreateinfo_spell` WHERE `race` = 4 AND `class` = 7) = 41
   AND (SELECT COUNT(*) FROM `playercreateinfo_spell` WHERE `race` = 10 AND `class` = 7) = 40
   AND (SELECT COUNT(*) FROM `playercreateinfo_action` WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7))) = 18
   AND (SELECT COUNT(*) FROM `playercreateinfo_item` WHERE `race` = 6 AND `class` = 2) = 7
   AND (SELECT COUNT(*) FROM `playercreateinfo_item` WHERE (`race`, `class`) IN ((4, 7), (10, 7))) = 12
   AND (SELECT COUNT(*) FROM `playercreateinfo` WHERE (`race`, `class`) IN ((6, 2), (4, 7), (10, 7))) = 3;
