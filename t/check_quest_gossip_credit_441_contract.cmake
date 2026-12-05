cmake_minimum_required(VERSION 3.16)
cmake_policy(SET CMP0057 NEW)

if (NOT DEFINED TW_CORE_ROOT)
  message(FATAL_ERROR "TW_CORE_ROOT is required")
endif()

# twow-repo#441 (main train): quests 41694 and 41698 get their kill credits from gossip options
# (bodies at Balor, three click objects). Pins the migration's safety shape: LF, idempotent inserts,
# guarded updates, end-state CHECKs, no destructive statement, rollback documented.
set(migration "${TW_CORE_ROOT}/sql/database_updates/20261205130000_world.sql")
if (NOT EXISTS "${migration}")
  message(FATAL_ERROR "#441 gossip credit: missing ${migration}")
endif()
# HEX read: a plain file(READ) on Windows hosts drops CR bytes. Byte-aligned search for 0d.
file(READ "${migration}" raw_hex HEX)
if (raw_hex MATCHES "^(..)*0d")
  message(FATAL_ERROR "#441 gossip credit: migration must use LF line endings")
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
foreach (required
    "-- Rollback (exact):"
    "DELETE FROM `gossip_scripts` WHERE `id` BETWEEN 4169401 AND 4169403 OR `id` BETWEEN 4169801 AND 4169803;"
    "DELETE FROM `gossip_menu_option` WHERE `menu_id` IN (41954, 41875, 41876)"
    "DELETE FROM `conditions` WHERE `condition_entry` IN (41694, 41698)")
  string(FIND "${raw}" "${required}" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#441 gossip credit: header lacks: ${required}")
  endif()
endforeach()

# No destructive statement in executable SQL.
if (sql MATCHES "(^|\n)[ \t]*(DELETE|DROP|TRUNCATE|REPLACE)[ \t]")
  message(FATAL_ERROR "#441 gossip credit: executable SQL must not DELETE/DROP/TRUNCATE/REPLACE")
endif()

# gossip_scripts has no unique key on id: every insert must be guarded by NOT EXISTS on its id.
string(REGEX MATCHALL "INSERT INTO `gossip_scripts`" gs_inserts "${sql}")
list(LENGTH gs_inserts gs_count)
if (NOT gs_count EQUAL 6)
  message(FATAL_ERROR "#441 gossip credit: expected 6 gossip_scripts inserts, found ${gs_count}")
endif()
foreach (id 4169401 4169402 4169403 4169801 4169802 4169803)
  string(FIND "${sql}" "WHERE NOT EXISTS (SELECT 1 FROM `gossip_scripts` WHERE `id` = ${id});" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#441 gossip credit: insert of gossip script ${id} is not guarded by NOT EXISTS")
  endif()
endforeach()

# Keyed tables via INSERT IGNORE; option updates only on unset options.
foreach (required
    "INSERT IGNORE INTO `conditions`"
    "(41694, 9, 41694, 1, 0, 0, 0)"
    "(41698, 9, 41698, 1, 0, 0, 0)"
    "INSERT IGNORE INTO `gossip_menu_option`"
    "WHERE `menu_id` = 62557 AND `id` = 0 AND `action_script_id` = 0;"
    "WHERE `menu_id` = 62558 AND `id` = 0 AND `action_script_id` = 0;"
    "WHERE `menu_id` = 62559 AND `id` = 0 AND `action_script_id` = 0;"
    "CREATE TEMPORARY TABLE IF NOT EXISTS `tmp_check_41694` (`ok` TINYINT(1) NOT NULL CHECK (`ok` = 1));"
    "CREATE TEMPORARY TABLE IF NOT EXISTS `tmp_check_41698` (`ok` TINYINT(1) NOT NULL CHECK (`ok` = 1));"
    "INSERT INTO `tmp_check_41694` (`ok`)"
    "INSERT INTO `tmp_check_41698` (`ok`)")
  string(FIND "${sql}" "${required}" at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#441 gossip credit: executable SQL lacks: ${required}")
  endif()
endforeach()

# Credit targets stay the quest helpers (command 8 KILL_CREDIT).
foreach (pair "4169401, 0, 0, 8, 60072" "4169402, 0, 0, 8, 60073" "4169403, 0, 0, 8, 60074"
              "4169801, 0, 0, 8, 60075" "4169802, 0, 0, 8, 60076" "4169803, 0, 0, 8, 60077")
  string(FIND "${sql}" "SELECT ${pair}," at)
  if (at EQUAL -1)
    message(FATAL_ERROR "#441 gossip credit: missing kill-credit script ${pair}")
  endif()
endforeach()

message(STATUS "#441 gossip credit contract: OK")
