cmake_minimum_required(VERSION 3.16)

if (NOT DEFINED TW_CORE_ROOT)
  message(FATAL_ERROR "TW_CORE_ROOT is required")
endif()

# twow-repo#813 V1 / #379 B8 (D11): off-faction player class trainers. Pins the migration's shape: LF, exact
# rollback, no destructive statement outside the staging table, ids only in the reserved range, shared trainer
# lists copied from 928/3344, templates before spawns, every spawn guarded, end-state CHECK; and no teach spell
# (D4: Redemption / Sense Undead / mounts / racials are grants, not trainer rows).
set(migration "${TW_CORE_ROOT}/sql/database_updates/20261209080000_world.sql")
if (NOT EXISTS "${migration}")
  message(FATAL_ERROR "#813 B8: missing ${migration}")
endif()
file(READ "${migration}" raw_hex HEX)
if (raw_hex MATCHES "^(..)*0d")
  message(FATAL_ERROR "#813 B8: migration must use LF line endings")
endif()
file(READ "${migration}" raw)

file(STRINGS "${migration}" lines)
set(sql "")
foreach (line IN LISTS lines)
  if (NOT line MATCHES "^[ \t]*--")
    string(APPEND sql "${line}\n")
  endif()
endforeach()

foreach (required
    "--   DELETE FROM `creature`             WHERE `guid`  BETWEEN 2990100 AND 2990108;"
    "--   DELETE FROM `creature_template`    WHERE `entry` BETWEEN 2990100 AND 2990108;"
    "--   DELETE FROM `npc_trainer_template` WHERE `entry` IN (2990100, 2990104);")
  string(FIND "${raw}" "${required}" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#813 B8: header lacks the exact rollback: ${required}")
  endif()
endforeach()

# Destructive statements only on the staging table.
if (sql MATCHES "(^|\n)[ \t]*(DELETE|TRUNCATE|REPLACE)[ \t]")
  message(FATAL_ERROR "#813 B8: executable SQL must not DELETE/TRUNCATE/REPLACE")
endif()
string(REGEX MATCHALL "(^|\n)[ \t]*(UPDATE|DROP)[^\n;]*" changes "${sql}")
foreach (c IN LISTS changes)
  if (NOT c MATCHES "`tmp_b8_ct`|`tmp_check_b8`")
    message(FATAL_ERROR "#813 B8: UPDATE/DROP outside the staging tables: ${c}")
  endif()
endforeach()

# Ids only in the reserved range 2990100-2990108.
string(REGEX MATCHALL "`entry` = 29901[0-9][0-9]|SELECT 29901[0-9][0-9], 29901[0-9][0-9]," ids "${sql}")
foreach (i IN LISTS ids)
  if (NOT i MATCHES "299010[0-8]")
    message(FATAL_ERROR "#813 B8: id outside 2990100-2990108: ${i}")
  endif()
endforeach()

# Shared lists: copies of the paladin (928) and shaman (3344) trainer, guarded per spell.
foreach (required
    "SELECT 2990100, n.`spell`"
    "WHERE n.`entry` = 928 AND NOT EXISTS (SELECT 1 FROM `npc_trainer_template` t WHERE t.`entry` = 2990100"
    "SELECT 2990104, n.`spell`"
    "WHERE n.`entry` = 3344 AND NOT EXISTS (SELECT 1 FROM `npc_trainer_template` t WHERE t.`entry` = 2990104")
  string(FIND "${sql}" "${required}" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#813 B8: trainer list lacks: ${required}")
  endif()
endforeach()

# D4: no teach spell of the grant design on a trainer list.
foreach (teach 7329 5503 13820 23215 47263 47341 45519)
  if (sql MATCHES "npc_trainer[^;]*[^0-9]${teach}[^0-9]")
    message(FATAL_ERROR "#813 B8: teach spell ${teach} must come as a grant (D4), not from a trainer")
  endif()
endforeach()

# Nine templates (4 paladin, 5 shaman), each with trainer class and shared list.
string(REGEX MATCHALL "`trainer_class` = 2, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990100," pal "${sql}")
string(REGEX MATCHALL "`trainer_class` = 7, `trainer_race` = 0, `trainer_spell` = 0, `trainer_id` = 2990104," sha "${sql}")
list(LENGTH pal pal_n)
list(LENGTH sha sha_n)
if (NOT pal_n EQUAL 4 OR NOT sha_n EQUAL 5)
  message(FATAL_ERROR "#813 B8: expected 4 paladin and 5 shaman templates, found ${pal_n}/${sha_n}")
endif()
string(FIND "${sql}" "INSERT INTO `creature_template` SELECT s.* FROM `tmp_b8_ct` s" tpl_at)
string(FIND "${sql}" "INSERT INTO `creature` (" spawn_at)
if (tpl_at EQUAL -1 OR spawn_at EQUAL -1 OR spawn_at LESS tpl_at)
  message(FATAL_ERROR "#813 B8: templates must be inserted (guarded) before the spawns")
endif()

# Nine spawns, each guarded on its guid and its template.
string(REGEX MATCHALL "WHERE NOT EXISTS \\(SELECT 1 FROM `creature` WHERE `guid` = 299010[0-8]\\) AND EXISTS \\(SELECT 1 FROM `creature_template` WHERE `entry` = 299010[0-8]\\)" spawns "${sql}")
list(LENGTH spawns spawn_n)
if (NOT spawn_n EQUAL 9)
  message(FATAL_ERROR "#813 B8: expected 9 guarded spawns, found ${spawn_n}")
endif()

foreach (required
    "CHECK (`ok` = 1)"
    "WHERE `entry` = 2990100) = 159"
    "WHERE `entry` = 2990104) = 176"
    "AND `npc_flags` = 19) = 9"
    "`trainer_id` = 2990100) = 4"
    "`trainer_id` = 2990104) = 5"
    "AND `id` = `guid`) = 9;")
  string(FIND "${sql}" "${required}" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#813 B8: end-state CHECK lacks: ${required}")
  endif()
endforeach()

message(STATUS "OFFFACTION_TRAINERS_B8_CONTRACT=PASS")
