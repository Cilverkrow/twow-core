cmake_minimum_required(VERSION 3.16)
cmake_policy(SET CMP0057 NEW)

if (NOT DEFINED TW_CORE_ROOT)
  message(FATAL_ERROR "TW_CORE_ROOT is required")
endif()

# twow-repo#379 phase B1 (#813 V1, main train): start data for the bot pairs tauren paladin (6,2),
# night elf shaman (4,7) and high elf shaman (10,7). Pins the migration's shape: LF, only these three
# pairs, every insert guarded, playercreateinfo last and gated on 60 level rows, end-state CHECK,
# no destructive statement, exact rollback in the header, design values (offsets, start food).
set(migration "${TW_CORE_ROOT}/sql/database_updates/20261206150000_world.sql")
if (NOT EXISTS "${migration}")
  message(FATAL_ERROR "#379 B1: missing ${migration}")
endif()
# HEX read: a plain file(READ) on Windows hosts drops CR bytes. Byte-aligned search for 0d.
file(READ "${migration}" raw_hex HEX)
if (raw_hex MATCHES "^(..)*0d")
  message(FATAL_ERROR "#379 B1: migration must use LF line endings")
endif()
file(READ "${migration}" raw)

# Executable SQL only: header comments (rollback text) must not satisfy or break checks.
file(STRINGS "${migration}" lines)
set(sql "")
foreach (line IN LISTS lines)
  if (NOT line MATCHES "^[ \t]*--")
    string(APPEND sql "${line}\n")
  endif()
endforeach()

# Header keeps the exact rollback for every table touched.
foreach (table playercreateinfo playercreateinfo_item playercreateinfo_action playercreateinfo_spell player_levelstats)
  string(REGEX MATCH "--   DELETE FROM `${table}` +WHERE \\(`race`, `class`\\) IN \\(\\(6, 2\\), \\(4, 7\\), \\(10, 7\\)\\);" hit "${raw}")
  if (NOT hit)
    message(FATAL_ERROR "#379 B1: header lacks the exact rollback for ${table}")
  endif()
endforeach()

# No destructive statement in executable SQL.
if (sql MATCHES "(^|\n)[ \t]*(DELETE|DROP|TRUNCATE|REPLACE|UPDATE)[ \t]")
  message(FATAL_ERROR "#379 B1: executable SQL must not DELETE/DROP/TRUNCATE/REPLACE/UPDATE")
endif()

# Only the three new pairs are written.
string(REGEX MATCHALL "SELECT ([0-9]+), ([0-9]+), " written "${sql}")
foreach (w IN LISTS written)
  if (NOT w MATCHES "^SELECT (6, 2|4, 7|10, 7), $")
    message(FATAL_ERROR "#379 B1: writes a pair other than 6/2, 4/7, 10/7: ${w}")
  endif()
endforeach()

# Every INSERT is guarded (replay-safe): count INSERTs and NOT EXISTS guards.
string(REGEX MATCHALL "INSERT INTO `(player_levelstats|playercreateinfo|playercreateinfo_spell|playercreateinfo_action|playercreateinfo_item)`" inserts "${sql}")
list(LENGTH inserts insert_count)
if (NOT insert_count EQUAL 18)
  message(FATAL_ERROR "#379 B1: expected 18 data inserts, found ${insert_count}")
endif()
string(REGEX MATCHALL "NOT EXISTS \\(SELECT 1 FROM `(player_levelstats|playercreateinfo|playercreateinfo_spell|playercreateinfo_action|playercreateinfo_item)`" guards "${sql}")
list(LENGTH guards guard_count)
if (guard_count LESS 18)
  message(FATAL_ERROR "#379 B1: only ${guard_count} NOT EXISTS guards for 18 inserts")
endif()

# playercreateinfo comes after every other table and only with all 60 level rows.
string(FIND "${sql}" "INSERT INTO `playercreateinfo` (" first_pci)
foreach (other player_levelstats playercreateinfo_spell playercreateinfo_action playercreateinfo_item)
  string(FIND "${sql}" "INSERT INTO `${other}`" pos REVERSE)
  if (pos GREATER first_pci)
    message(FATAL_ERROR "#379 B1: ${other} is written after playercreateinfo")
  endif()
endforeach()
foreach (pair "`race` = 6 AND `class` = 2" "`race` = 4 AND `class` = 7" "`race` = 10 AND `class` = 7")
  string(FIND "${sql}" "(SELECT COUNT(*) FROM `player_levelstats` WHERE ${pair}) = 60;" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#379 B1: playercreateinfo for ${pair} is not gated on 60 level rows")
  endif()
endforeach()

# Design values: stat offsets (D8 A, D9) and start food (D10).
foreach (required
    "SELECT 6, 2, `level`, CAST(`str` AS SIGNED) + 5, CAST(`agi` AS SIGNED) - 5, CAST(`sta` AS SIGNED) + 2,"
    "SELECT 4, 7, `level`, CAST(`str` AS SIGNED) - 6, CAST(`agi` AS SIGNED) + 8, CAST(`sta` AS SIGNED) - 3,"
    "SELECT 10, 7, `level`, CAST(`str` AS SIGNED) - 3, CAST(`agi` AS SIGNED) + 3, CAST(`sta` AS SIGNED) - 2,"
    "SELECT 6, 2, 4540, 4"
    "SELECT 4, 7, 4536, 4"
    "SELECT 10, 7, 80251, 4"
    "SELECT 10, 7, 80250, 2")
  string(FIND "${sql}" "${required}" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#379 B1: missing design value: ${required}")
  endif()
endforeach()

# End-state CHECK with the expected counts.
foreach (required
    "CREATE TEMPORARY TABLE IF NOT EXISTS `tmp_check_379b1`"
    "CHECK (`ok` = 1)"
    "IN ((6, 2), (4, 7), (10, 7))) = 180"
    "WHERE `race` = 6 AND `class` = 2) = 39"
    "WHERE `race` = 4 AND `class` = 7) = 41"
    "WHERE `race` = 10 AND `class` = 7) = 40"
    "IN ((6, 2), (4, 7), (10, 7))) = 18"
    "IN ((6, 2), (4, 7), (10, 7))) = 3;")
  string(FIND "${sql}" "${required}" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#379 B1: end-state CHECK lacks: ${required}")
  endif()
endforeach()

message(STATUS "RACE_CLASS_379B1_CONTRACT=PASS")
