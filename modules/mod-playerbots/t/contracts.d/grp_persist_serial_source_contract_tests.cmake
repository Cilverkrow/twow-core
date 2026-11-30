cmake_policy(VERSION 3.16)
# twow-repo#798 (CORE-GRP-PERSIST-01, OB-15 30.11.2026): runtime groups were saved leader-only.
# The async DB workers drain the shared delay queue in parallel; Group::Create's transaction (serial id 0) ran after the
# invitee's INSERT (serial id 0) and its DELETE group_member WHERE groupId removed it (#301 DAUER-B group 29, 3/3 groups).
# Pinned here (src/game/Group/Group.cpp):
#   (a) GroupDbSerial joins an open transaction, else opens one keyed by the group id and commits it;
#   (b) Group::Create, Group::Disband and Group::_setLeader open their transaction with the group id; no plain
#       BeginTransaction() is left in Group.cpp; Create rolls back when the founder cannot be added;
#   (c) _addMember's INSERT and _removeMember's DELETE run under GroupDbSerial; every group_member write by memberGuid is
#       limited to this group (AND groupId=), so it can never hit the row of the player's next group;
#   (d) the queue facts the fix rests on: CommitTransaction sends a serial id > 0 to AddToSerialDelayQueue, which picks the
#       worker by serial id.
if(NOT DEFINED CORE_SOURCE_DIR)
  message(FATAL_ERROR "grp_persist_serial: CORE_SOURCE_DIR is required")
endif()

set(TAG "grp_persist_serial")

function(read_file path out_var)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "${TAG}: missing source ${path}")
  endif()
  file(READ "${path}" text)
  string(REPLACE "\r" "" text "${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(require text needle what)
  string(FIND "${text}" "${needle}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${TAG}: missing ${what}: ${needle}")
  endif()
endfunction()

function(forbid text needle what)
  string(FIND "${text}" "${needle}" at)
  if(NOT at EQUAL -1)
    message(FATAL_ERROR "${TAG}: forbidden ${what}: ${needle}")
  endif()
endfunction()

# text between begin and the next end marker
function(region text begin end out_var)
  string(FIND "${text}" "${begin}" b)
  if(b EQUAL -1)
    message(FATAL_ERROR "${TAG}: missing region start ${begin}")
  endif()
  string(SUBSTRING "${text}" ${b} -1 tail)
  string(FIND "${tail}" "${end}" e)
  if(e EQUAL -1)
    set(${out_var} "${tail}" PARENT_SCOPE)
  else()
    string(SUBSTRING "${tail}" 0 ${e} r)
    set(${out_var} "${r}" PARENT_SCOPE)
  endif()
endfunction()

# needle a must come before needle b inside text
function(require_order text a b what)
  string(FIND "${text}" "${a}" pa)
  string(FIND "${text}" "${b}" pb)
  if(pa EQUAL -1 OR pb EQUAL -1 OR NOT pa LESS pb)
    message(FATAL_ERROR "${TAG}: order ${what}: '${a}' must precede '${b}'")
  endif()
endfunction()

read_file("${CORE_SOURCE_DIR}/src/game/Group/Group.cpp" group)
read_file("${CORE_SOURCE_DIR}/src/shared/Database/Database.cpp" database)

# (a)
region("${group}" "class GroupDbSerial" "};" serial)
require("${serial}" "m_own(!CharacterDatabase.InTransaction())" "join an open transaction")
require("${serial}" "CharacterDatabase.BeginTransaction(groupId);" "transaction keyed by the group id")
require("${serial}" "CharacterDatabase.CommitTransaction();" "commit of the own transaction")

# (b)
forbid("${group}" "CharacterDatabase.BeginTransaction();" "unkeyed group transaction")
region("${group}" "bool Group::Create(" "bool Group::LoadGroupFromDB" create)
require_order("${create}" "CharacterDatabase.BeginTransaction(m_Id);" "DELETE FROM group_member WHERE groupId ='%u'" "Create transaction key")
require_order("${create}" "if (!AddMember(guid, name))" "CharacterDatabase.RollbackTransaction();" "Create rollback on a failed founder")
region("${group}" "void Group::Disband(" "void Group::SetTargetIcon" disband)
require_order("${disband}" "CharacterDatabase.BeginTransaction(m_Id);" "DELETE FROM group_member WHERE groupId='%u'" "Disband transaction key")
region("${group}" "void Group::_setLeader(ObjectGuid guid)" "void Group::_updateLeaderFlag" leader)
require_order("${leader}" "CharacterDatabase.BeginTransaction(m_Id);" "UPDATE `groups` SET leaderGuid='%u' WHERE groupId='%u'" "_setLeader transaction key")

# (c)
region("${group}" "bool Group::_addMember(ObjectGuid guid, const char* name, bool isAssistant, uint8 group)" "bool Group::_removeMember" add_member)
require_order("${add_member}" "GroupDbSerial serial(m_Id);" "INSERT INTO group_member" "_addMember serial write")
region("${group}" "bool Group::_removeMember" "void Group::_chooseLeader" remove_member)
require_order("${remove_member}" "GroupDbSerial serial(m_Id);" "DELETE FROM group_member WHERE memberGuid='%u' AND groupId='%u'" "_removeMember serial write")
forbid("${group}" "WHERE memberGuid='%u'\"" "group_member write by memberGuid without groupId")

# (d)
region("${database}" "bool Database::CommitTransaction(" "bool Database::CommitTransactionDirect" commit)
require("${commit}" "if (trans->GetSerialId() > 0)" "serial id branch")
require("${commit}" "AddToSerialDelayQueue(trans);" "serial queue")
region("${database}" "void Database::AddToSerialDelayQueue(SqlOperation *op)" "bool Database::HasAsyncQuery" serialq)
require("${serialq}" "int worker = op->GetSerialId() % m_numAsyncWorkers;" "worker by serial id")

message(STATUS "GRP_PERSIST_SERIAL_SOURCE_CONTRACT=PASS")
