if(NOT DEFINED PB_MODULE_DIR)
  message(FATAL_ERROR "PB_MODULE_DIR is required")
endif()
if(NOT DEFINED TW_CORE_ROOT)
  message(FATAL_ERROR "TW_CORE_ROOT is required")
endif()

function(require_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "Missing ${description}")
  endif()
endfunction()

function(forbid_text text needle description)
  string(FIND "${text}" "${needle}" offset)
  if(NOT offset EQUAL -1)
    message(FATAL_ERROR "Forbidden ${description}")
  endif()
endfunction()

function(slice_between text start_marker end_marker output description)
  string(FIND "${text}" "${start_marker}" start)
  string(FIND "${text}" "${end_marker}" end)
  if(start EQUAL -1 OR end EQUAL -1 OR end LESS start)
    message(FATAL_ERROR "Could not isolate ${description}")
  endif()
  math(EXPR length "${end} - ${start}")
  string(SUBSTRING "${text}" ${start} ${length} result)
  set(${output} "${result}" PARENT_SCOPE)
endfunction()

function(slice_from text start_marker output description)
  string(FIND "${text}" "${start_marker}" start)
  if(start EQUAL -1)
    message(FATAL_ERROR "Could not isolate ${description}")
  endif()
  string(SUBSTRING "${text}" ${start} -1 result)
  set(${output} "${result}" PARENT_SCOPE)
endfunction()

function(compact_text text output)
  string(REGEX REPLACE "[ \t\r\n]+" "" result "${text}")
  set(${output} "${result}" PARENT_SCOPE)
endfunction()

function(require_before text first second description)
  string(FIND "${text}" "${first}" first_offset)
  string(FIND "${text}" "${second}" second_offset)
  if(first_offset EQUAL -1 OR second_offset EQUAL -1 OR first_offset GREATER second_offset)
    message(FATAL_ERROR "Broken ordering for ${description}")
  endif()
endfunction()

file(READ "${PB_MODULE_DIR}/src/playerbot/CompanionQuestShareMgr.cpp" manager)
file(READ "${PB_MODULE_DIR}/src/playerbot/CompanionQuestSharePolicy.h" policy)
file(READ "${PB_MODULE_DIR}/src/playerbot/strategy/actions/AcceptQuestAction.cpp" accept_action)
file(READ "${PB_MODULE_DIR}/src/playerbot/strategy/actions/TalkToQuestGiverAction.cpp" talk_action)
file(READ "${PB_MODULE_DIR}/src/playerbot/strategy/actions/RewardAction.cpp" reward_action)
file(READ "${PB_MODULE_DIR}/src/playerbot/PlayerbotAI.cpp" playerbot_ai)
file(READ "${PB_MODULE_DIR}/src/playerbot/PlayerbotMgr.cpp" playerbot_mgr)
file(READ "${PB_MODULE_DIR}/src/playerbot/PlayerbotScripts.cpp" scripts)
file(READ "${PB_MODULE_DIR}/src/playerbot/HostHooks.cpp" host_hooks)
file(READ "${PB_MODULE_DIR}/src/playerbot/CompanionQuestShareMgr.h" manager_h)
file(READ "${TW_CORE_ROOT}/src/game/Objects/Player.cpp" player)
file(READ "${TW_CORE_ROOT}/src/game/Objects/Player.h" player_h)
file(READ "${TW_CORE_ROOT}/src/game/Handlers/QuestHandler.cpp" quest_handler)
file(READ "${TW_CORE_ROOT}/src/game/ScriptObjects.h" script_objects)
file(READ "${TW_CORE_ROOT}/src/shared/Database/Database.cpp" database)
file(READ "${TW_CORE_ROOT}/src/shared/Database/SqlOperations.cpp" sql_operations)

slice_between("${playerbot_ai}"
  "void PacketHandlingHelper::Handle("
  "void PacketHandlingHelper::AddPacket"
  packet_handler "PacketHandlingHelper::Handle")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::LoadPending"
  "bool CompanionQuestShareMgr::StorePrepared"
  manager_load_pending "CompanionQuestShareMgr::LoadPending")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::IsPending"
  "bool CompanionQuestShareMgr::HasLifecycle"
  manager_is_pending "CompanionQuestShareMgr::IsPending")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::HasLifecycle"
  "void CompanionQuestShareMgr::ScheduleRetry"
  manager_has_lifecycle "CompanionQuestShareMgr::HasLifecycle")
slice_between("${manager}"
  "CompanionQuestShareLookup CompanionQuestShareMgr::LookupAnyOwner"
  "CompanionQuestShareLookup CompanionQuestShareMgr::LookupTurnIn"
  manager_lookup_any_owner "CompanionQuestShareMgr::LookupAnyOwner")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::CanAcceptInternal"
  "bool CompanionQuestShareMgr::RestoreAcceptedQuest"
  can_accept "CompanionQuestShareMgr::CanAcceptInternal")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::RestoreAcceptedQuest"
  "bool CompanionQuestShareMgr::Accept("
  restore_accept "CompanionQuestShareMgr::RestoreAcceptedQuest")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::AcceptInternal"
  "bool CompanionQuestShareMgr::PersistPlayerRewardObservation"
  manager_accept "CompanionQuestShareMgr::AcceptInternal")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::PersistPlayerRewardObservation"
  "bool CompanionQuestShareMgr::WakeRewardRetries"
  manager_observe "persistent player reward observation")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::WakeRewardRetries"
  "bool CompanionQuestShareMgr::ObservePlayerReward"
  manager_wake_rewards "CompanionQuestShareMgr::WakeRewardRetries")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::ObservePlayerReward"
  "void CompanionQuestShareMgr::UpdateOwner"
  manager_observe_public "CompanionQuestShareMgr::ObservePlayerReward")
slice_between("${manager}"
  "void CompanionQuestShareMgr::UpdateOwner"
  "bool CompanionQuestShareMgr::Reward("
  manager_update_owner "CompanionQuestShareMgr::UpdateOwner")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::Reward("
  "bool CompanionQuestShareMgr::Reconcile"
  manager_reward "CompanionQuestShareMgr::Reward")
slice_between("${manager}"
  "bool CompanionQuestShareMgr::Reconcile"
  "void CompanionQuestShareMgr::Update("
  manager_reconcile "CompanionQuestShareMgr::Reconcile")
slice_between("${manager}"
  "void CompanionQuestShareMgr::Update("
  "void CompanionQuestShareMgr::OnBotLoaded"
  manager_update "CompanionQuestShareMgr::Update")
slice_between("${manager_update}"
  "if (liveAccept == dueAcceptOwners.end())"
  "if (liveAccept->second != ownerGuid"
  non_live_retry "non-live bot retry dispatch")
slice_between("${manager}"
  "void CompanionQuestShareMgr::OnBotLoaded"
  "void CompanionQuestShareMgr::OnBotRelease"
  manager_loaded "companion bot load cleanup")
slice_between("${manager}"
  "void CompanionQuestShareMgr::OnBotRelease"
  "void CompanionQuestShareMgr::OnBotLogout"
  manager_release "companion bot release cleanup")
slice_from("${manager}"
  "void CompanionQuestShareMgr::OnBotLogout"
  manager_logout "companion bot logout cleanup")
slice_between("${scripts}"
  "bool CanPacketReceive"
  "bool CanPacketSend"
  packet_receive "reward packet pre-handler snapshot")
slice_between("${scripts}"
  "void OnPacketHandled"
  "class PlayerbotPlayerScript"
  packet_handled "reward packet post-handler observation")
slice_between("${scripts}"
  "void OnBeforeLogout"
  "void OnReleaseToClient"
  script_logout "bot logout hook")
slice_between("${scripts}"
  "void OnReleaseToClient"
  "bool IsMachineDriven"
  script_release "bot release-to-client hook")
slice_between("${accept_action}"
  "bool ConfirmQuestAction::Execute"
  "bool QuestDetailsAction::Execute"
  confirm_action "legacy PARTY_ACCEPT confirmation")
slice_from("${accept_action}"
  "bool QuestDetailsAction::Execute"
  quest_details_action "player quest-details handling")
slice_between("${database}"
  "bool Database::DirectTransaction"
  "bool Database::RollbackTransaction"
  direct_transaction "Database::DirectTransaction")
slice_between("${player}"
  "bool Player::SaveToDB"
  "void Player::SaveInventoryAndGoldToDB"
  player_save "Player::SaveToDB")
slice_between("${sql_operations}"
  "bool SqlTransaction::Execute"
  "SqlPreparedRequest::SqlPreparedRequest"
  sql_transaction_execute "SqlTransaction::Execute")

compact_text("${manager_accept}" manager_accept_compact)
compact_text("${manager_h}" manager_h_compact)
compact_text("${manager_observe}" manager_observe_compact)
compact_text("${manager_wake_rewards}" manager_wake_rewards_compact)
compact_text("${manager_observe_public}" manager_observe_public_compact)
compact_text("${manager_update_owner}" manager_update_owner_compact)
compact_text("${manager_is_pending}" manager_is_pending_compact)
compact_text("${manager_has_lifecycle}" manager_has_lifecycle_compact)
compact_text("${manager_lookup_any_owner}" manager_lookup_any_owner_compact)
compact_text("${manager_load_pending}" manager_load_pending_compact)
compact_text("${manager_reward}" manager_reward_compact)
compact_text("${manager_reconcile}" manager_reconcile_compact)
compact_text("${manager_update}" manager_update_compact)
compact_text("${non_live_retry}" non_live_retry_compact)
compact_text("${manager_loaded}" manager_loaded_compact)
compact_text("${manager_release}" manager_release_compact)
compact_text("${manager_logout}" manager_logout_compact)
compact_text("${packet_receive}" packet_receive_compact)
compact_text("${packet_handled}" packet_handled_compact)
compact_text("${script_logout}" script_logout_compact)
compact_text("${script_release}" script_release_compact)
compact_text("${confirm_action}" confirm_action_compact)
compact_text("${quest_details_action}" quest_details_action_compact)
compact_text("${direct_transaction}" direct_transaction_compact)
compact_text("${player_save}" player_save_compact)
compact_text("${sql_transaction_execute}" sql_transaction_execute_compact)
compact_text("${player_h}" player_h_compact)
compact_text("${quest_handler}" quest_handler_compact)

# Admission is a direct, nearby share from this bot's current real-player
# master. Both objects must be on the same map and in the same party, and the
# owner must still hold a shareable copy of exactly this quest.
foreach(required
    "ai->GetMaster() != owner"
    "!IsRealPlayer(owner)"
    "!bot->IsInMap(owner)"
    "!owner->IsWithinDistInMap(bot, 10.0f)"
    "owner->GetGroup() && owner->GetGroup() == bot->GetGroup()"
    "owner->IsCurrentQuest(questId)"
    "owner->CanShareQuest(questId)")
  require_text("${can_accept}" "${required}" "direct player-party share boundary: ${required}")
endforeach()

# Only level range and positive previous-quest history are bypassed. All other
# normal take/add gates are sampled live and handed to the pure policy.
foreach(required
    "SatisfyQuestStatus"
    "SatisfyQuestExclusiveGroup"
    "SatisfyQuestClass"
    "SatisfyQuestRace"
    "SatisfyQuestLevel"
    "SatisfyQuestSkill"
    "SatisfyQuestCondition"
    "SatisfyQuestReputation"
    "SatisfyQuestPreviousQuest"
    "SatisfiesNonBypassedPreviousQuest"
    "SatisfyQuestTimed"
    "SatisfyQuestNextChain"
    "SatisfyQuestPrevChain"
    "SatisfyQuestChallenges"
    "SatisfyQuestLog"
    "CanAddQuest"
    "companion_quest_share::EvaluateAcceptance(facts).Allowed()")
  require_text("${can_accept}" "${required}" "structural admission gate ${required}")
endforeach()
foreach(forbidden "CanTakeQuest(" "randomBotPreQuests" "PlayerbotFactory")
  forbid_text("${can_accept}" "${forbidden}" "broad or prequest admission path ${forbidden}")
endforeach()
foreach(required
    "!quest->IsRepeatable()"
    "!quest->IsAutoComplete()"
    "!quest->HasQuestFlag(QUEST_FLAGS_AUTO_REWARDED)")
  require_text("${manager}" "${required}" "unsupported quest-category exclusion ${required}")
endforeach()
require_text("${policy}" "decision.bypassedLevelRange = !facts.levelRangeSatisfied"
  "explicit level-only bypass")
require_text("${policy}" "decision.bypassedPreviousQuest = !facts.previousQuestSatisfied"
  "explicit positive-previous bypass")
require_text("${policy}" "!facts.nonBypassedPreviousQuestSatisfied"
  "negative active-previous gate")
require_text("${policy}" "bool WritesPrerequisiteHistory() const { return false; }"
  "no prerequisite-history synthesis")

# The core offer token is bound to both owner and quest. Stale player packets
# cannot consume or clear another outstanding offer.
foreach(required
    "m_dividerGuid = guid"
    "m_dividerQuestId = guid ? questId : 0"
    "m_dividerGuid.Clear()"
    "m_dividerQuestId = 0")
  require_text("${player_h}" "${required}" "divider owner/quest storage: ${required}")
endforeach()
foreach(required
    "GetDividerGuid() != guid || _player->GetDividerQuestId() != quest"
    "pPlayer->SetDividerGuid(_player->GetObjectGuid(), quest)"
    "pPlayer->SetDividerGuid(_player->GetObjectGuid(), questId)"
    "_player->GetDividerQuestId() != quest")
  require_text("${quest_handler}" "${required}" "quest-bound core divider: ${required}")
endforeach()
require_before("${quest_handler}" "if (pPlayer->GetDividerGuid())"
  "pPlayer->SetDividerGuid(_player->GetObjectGuid(), quest)"
  "PARTY_ACCEPT producer preserves an existing share token")
foreach(required
    "ObjectGuid const originalPlayerGuid = _player->GetDividerGuid()"
    "auto clearExactConfirmation"
    "_player->GetDividerGuid() == originalPlayerGuid"
    "clearExactConfirmation();")
  require_text("${quest_handler}" "${required}"
    "exact PARTY_ACCEPT terminal cleanup: ${required}")
endforeach()
require_before("${quest_handler}" "if (_player->GetDividerQuestId() != quest)"
  "ObjectGuid const originalPlayerGuid = _player->GetDividerGuid()"
  "stale PARTY_ACCEPT confirmation is rejected before exact cleanup is armed")
require_text("${quest_handler_compact}" "boolconstplayerShareOffer=guid.IsPlayer()"
  "explicit player-share classification after exact divider check")
require_text("${quest_handler_compact}"
  "if(playerShareOffer&&_player->GetDividerGuid()==guid&&_player->GetDividerQuestId()==quest)_player->ClearDividerGuid()"
  "only the exact player share clears its divider")
require_text("${quest_handler}" "clearPlayerShareOffer();"
  "all player-share handler exits use exact-token cleanup")
foreach(required
    "bot->GetDividerGuid() != requester->GetObjectGuid()"
    "bot->GetDividerQuestId() != qInfo->GetQuestId()"
    "bot->GetDividerQuestId() != quest")
  require_text("${accept_action}" "${required}" "quest-bound bot acceptance: ${required}")
endforeach()
require_text("${quest_details_action}" "sCompanionQuestShareMgr.IsPending(ai, quest)"
  "pending player-details turn-in suppression")
require_text("${manager_accept_compact}"
  "bot->GetDividerGuid()!=owner->GetObjectGuid()||bot->GetDividerQuestId()!=questId"
  "fresh admission requires the exact direct-owner offer")
require_text("${manager_accept_compact}"
  "bot->GetDividerGuid()==owner->GetObjectGuid()&&bot->GetDividerQuestId()==questId"
  "manager clears only the offer it consumed")
foreach(required
    "bot->GetDividerGuid() == ObjectGuid(HIGHGUID_PLAYER, ownerGuid)"
    "bot->GetDividerQuestId() == questId"
    "if (HasExactShareDivider(bot, ownerGuid, questId))"
    "ClearExactShareDivider(bot, ownerGuid, questId)")
  require_text("${manager}" "${required}" "exact divider helper contract: ${required}")
endforeach()

# Native PARTY_ACCEPT confirmations are still allowed from the exact group
# member recorded in the divider, even when that sharer is not the bot's
# current master. The optional server packet identity must agree with the same
# token. Like the core confirmation handler, AddQuest receives nullptr so the
# PARTY_ACCEPT acknowledgement does not replay quest-start DB scripts.
foreach(required
    "SMSG_QUEST_CONFIRM_ACCEPT"
    "packetSharer"
    "sharerGuid"
    "sCompanionQuestShareMgr.HasLifecycle(ai, quest)"
    "ObjectAccessor::FindPlayer(sharerGuid)"
    "qInfo->IsAllowedInRaid()"
    "bot->AddQuest(qInfo, nullptr)")
  require_text("${confirm_action}" "${required}"
    "quest-bound PARTY_ACCEPT confirmation: ${required}")
endforeach()
require_text("${confirm_action_compact}" "packetSharer!=sharerGuid"
  "server confirmation sharer matches divider")
require_text("${confirm_action_compact}" "bot->GetDividerQuestId()!=quest"
  "PARTY_ACCEPT confirmation quest matches divider")
forbid_text("${confirm_action}" "ai->GetMaster() != requester"
  "master-only PARTY_ACCEPT regression")
forbid_text("${confirm_action}" "!requester"
  "live requester requirement in PARTY_ACCEPT confirmation")
require_text("${confirm_action}" "requester ? requester : sharer"
  "optional notification target falls back to authoritative divider sharer")
forbid_text("${confirm_action}" "bot->AddQuest( qInfo, requester )"
  "requester substituted for the actual PARTY_ACCEPT sharer")

# Supported player-giver details never enter the legacy add path. A stale or
# non-owner foundation share reports denial and releases only its exact token;
# the current owner's matching offer remains for the durable CMSG path.
foreach(required
    "guid.IsPlayer()"
    "sCompanionQuestShareMgr.SupportsQuest(qInfo)"
    "guid != master->GetObjectGuid()"
    "bot->GetDividerGuid() == guid"
    "bot->GetDividerQuestId() == quest"
    "QUEST_PARTY_MSG_CANT_TAKE_QUEST"
    "bot->ClearDividerGuid()")
  require_text("${quest_details_action}" "${required}"
    "direct-owner quest-details safeguard: ${required}")
endforeach()
require_text("${quest_details_action_compact}"
  "boolconstexactDivider=bot->GetDividerGuid()==guid&&bot->GetDividerQuestId()==quest"
  "player-details cleanup is bound to owner and quest")
require_text("${quest_details_action_compact}"
  "if(!master||guid!=master->GetObjectGuid()){if(exactDivider)bot->ClearDividerGuid()"
  "current owner's supported offer survives the details packet")

# The only core bypass is the narrowly targeted script hook; supported bot
# shares enter the durable manager while unsupported categories retain native
# behavior.
require_text("${quest_handler}" "!Script_CanAcceptSharedQuest(_player, pPlayer, pQuest)"
  "targeted party-share admission hook")
require_text("${script_objects}" "CanAcceptSharedQuest(Player*"
  "module-neutral party-share hook")
require_text("${scripts}" "sCompanionQuestShareMgr.CanAccept(ai, sharer, quest)"
  "playerbot implementation of party-share hook")
require_text("${playerbot_ai}"
  "masterIncomingPacketHandlers.AddHandler(CMSG_PUSHQUESTTOPARTY, \"quest share\", true)"
  "lossless delayed player quest-share packet fanout")
foreach(required
    "if (delay[queue.top()->GetOpcode()])"
    "delayed.push(std::move(queue.top()))"
    "queue = std::move(delayed)")
  require_text("${packet_handler}" "${required}"
    "delayed quest-share preservation primitive: ${required}")
endforeach()
require_text("${accept_action}"
  "sCompanionQuestShareMgr.Accept(ai, requester, qInfo, &newlyParticipating)"
  "supported share routed through durable manager")
require_text("${accept_action}" "!sCompanionQuestShareMgr.SupportsQuest(qInfo)"
  "legacy fallback limited to unsupported quest categories")

# PREPARED is inserted without downgrade, the accepted quest is saved, and an
# expected-state update advances it only while no durable turn-in marker won
# the race. An uncertain write always also schedules a ledger scan.
foreach(required
    "NONE = 0"
    "PREPARED = 1"
    "PARTICIPATING = 2"
    "PLAYER_REWARDED = 3"
    "BOT_REWARDED = 4"
    "CLOSED_UNPARTICIPATED = 5")
  require_text("${policy}" "${required}" "persistent lifecycle state ${required}")
endforeach()

# Native turn-in interception is owner-independent and fails closed on either
# database uncertainty or malformed lifecycle values. CLOSED remains blocked,
# while a sole BOT_REWARDED row does not.
require_text("${manager_is_pending}" "WHERE `bot`='%u' AND `event`='%s'"
  "bot/event-only pending lookup")
forbid_text("${manager_is_pending}" "`owner`="
  "owner filter in native turn-in interception")
require_text("${manager_is_pending_compact}" "if(!result)returntrue"
  "database-error fail-closed pending result")
require_text("${manager_is_pending}" "CompanionQuestShareState::CLOSED_UNPARTICIPATED"
  "terminal-unparticipated native turn-in interception")
require_text("${manager_is_pending}" "`value` IS NULL OR `value` NOT IN"
  "unknown-state fail-closed interception")
require_text("${manager_is_pending}" "CompanionQuestShareState::BOT_REWARDED"
  "BOT_REWARDED recognized as a valid nonpending state")
require_text("${manager_is_pending_compact}" "if(!count)returnfalse"
  "no ledger row is not pending")
require_text("${manager_is_pending_compact}"
  "returnfields[1].GetUInt32()!=0||fields[2].GetUInt32()!=0"
  "pending or invalid rows fail closed while valid terminal reward does not")

# Restart recovery enumerates every owner's pending rows for this bot. Owner
# identity comes from each durable record rather than the currently attached
# master, so a master change cannot strand a qualified delivery.
require_text("${manager_h_compact}"
  "boolLoadPending(uint32botGuid,std::vector<CompanionQuestShareRecord>&records)const;"
  "bot-scoped LoadPending declaration")
require_text("${manager_load_pending_compact}"
  "CompanionQuestShareMgr::LoadPending(uint32botGuid,std::vector<CompanionQuestShareRecord>&records)const"
  "bot-scoped LoadPending definition")
require_text("${manager_load_pending}" "SELECT `owner`,`event`,`value`,`data` FROM"
  "all-owner pending row projection")
require_text("${manager_load_pending}" "WHERE `bot`='%u'"
  "bot-scoped pending row predicate")
forbid_text("${manager_load_pending}" "WHERE `owner`="
  "current-owner filter in pending recovery")
require_text("${manager_load_pending}" "std::set<std::pair<uint32, uint32>> seenKeys"
  "per-owner/quest duplicate detection")
require_text("${manager_load_pending}" "record.ownerGuid = ownerGuid"
  "durable owner reconstruction")
require_text("${manager_load_pending}" "records.size() != expectedCount"
  "concurrent/invalid pending-load fail-closed check")

# A bot/quest has one reward lineage across master changes. Before a fresh
# PREPARED write, any existing row under any owner (including terminal rows)
# blocks admission; lookup uncertainty also fails closed.
require_text("${manager_lookup_any_owner}" "WHERE `bot`='%u' AND `event`='%s'"
  "cross-owner bot/quest uniqueness lookup")
forbid_text("${manager_lookup_any_owner}" "`owner`="
  "owner filter in cross-owner uniqueness lookup")
require_text("${manager_lookup_any_owner_compact}"
  "if(!result){"
  "cross-owner lookup database-error branch")
require_text("${manager_lookup_any_owner}"
  "CompanionQuestShareLookup::Error"
  "cross-owner lookup fails closed on database error")
require_text("${manager_has_lifecycle_compact}"
  "returnLookupAnyOwner(bot->GetGUIDLow(),questId)!=CompanionQuestShareLookup::NotFound"
  "any owner, terminal state, or lookup error blocks legacy admission")
require_before("${manager_accept}" "LookupAnyOwner(botGuid, questId)"
  "StorePrepared(record)" "cross-owner duplicate check before PREPARED insert")
require_text("${manager_accept_compact}"
  "if(anyOwnerLookup==CompanionQuestShareLookup::Found)"
  "existing owner lineage blocks fresh admission")
require_text("${manager}" "ON DUPLICATE KEY UPDATE `id`=`id`"
  "non-regressing idempotent insert")
require_text("${manager}" "AND participant.`value`='%u'"
  "expected-state transition predicate")
require_text("${manager}" "AND turnin.`id` IS NULL"
  "turn-in barrier on PREPARED participation")
require_text("${manager_accept}" "ScheduleRetry(bot, 0);"
  "ledger reconciliation after uncertain preparation")
require_text("${manager_accept}" "ScheduleAcceptRetry(owner, bot, questId)"
  "live offer retry before durable proof")
require_text("${manager_accept}" "preparedDurable = true;"
  "live offer retirement after verified PREPARED")

string(FIND "${manager_accept}" "StorePrepared(record)" prepared_store)
string(FIND "${manager_accept}" "RestoreAcceptedQuest(ai, owner, quest)" quest_restore)
string(FIND "${manager_accept}" "!bot->SaveToDB(true, true, true)" participation_save)
string(FIND "${manager_accept}"
  "TransitionRecord(record, CompanionQuestShareState::PREPARED" participation_transition)
if(prepared_store EQUAL -1 OR quest_restore EQUAL -1 OR participation_save EQUAL -1 OR
   participation_transition EQUAL -1 OR prepared_store GREATER quest_restore OR
   quest_restore GREATER participation_save OR participation_save GREATER participation_transition)
  message(FATAL_ERROR "PREPARED/add/save/PARTICIPATING durability order is broken")
endif()
require_text("${restore_accept}" "bot->AddQuest(quest, owner)"
  "native accepted quest insertion")
require_text("${restore_accept}" "CanCompleteQuest" "native accepted-quest completion step")
require_text("${restore_accept}" "GetSrcSpell" "native accepted-quest source spell step")
forbid_text("${accept_action}" "if (newlyAdded && qInfo->GetSrcSpell()"
  "post-participation source spell outside manager")

# SaveToDB queues the character row, quest state and inventory in one physical
# transaction. It still consumes quest/item dirty flags before the commit
# result is known, so a failed save quarantines this in-memory Player instance
# until an authoritative DB reload.
require_before("${player_save}" "CharacterDatabase.BeginTransaction(GetGUIDLow())"
  "uberInsert.Execute()" "player transaction begins before character-row enqueue")
require_text("${player_save_compact}"
  "if(!uberInsert.Execute()){CharacterDatabase.RollbackTransaction();returnfalse;}"
  "queued character-row write failure rolls back transaction state")
forbid_text("${player_save}" "uberInsert.DirectExecute()"
  "character-row write outside the quest/inventory transaction")
require_before("${player_save}" "uberInsert.Execute()" "_SaveInventory()"
  "character row precedes inventory in one transaction queue")
require_before("${player_save}" "_SaveInventory()" "_SaveQuestStatus()"
  "inventory and quest state share the transaction queue")
require_before("${player_save}" "_SaveQuestStatus()" "CommitTransactionDirect()"
  "all reward state is queued before synchronous direct commit")
foreach(required
    "uncertainAcceptSaves"
    "uncertainRewardSaves"
    "HasUncertainAcceptSave"
    "HasUncertainRewardSave"
    "MarkUncertainAcceptSave"
    "MarkUncertainRewardSave")
  require_text("${manager_h}" "${required}" "save-failure quarantine ${required}")
endforeach()
require_before("${manager_accept}" "HasUncertainAcceptSave(botGuid, questId)"
  "Lookup(ownerGuid, botGuid, questId, record)"
  "accept quarantine check before ledger/admission work")
require_before("${manager_accept}" "SaveToDB(true, true, true)"
  "MarkUncertainAcceptSave(bot, questId)" "failed acceptance save quarantine")
require_before("${manager_accept}" "MarkUncertainAcceptSave(bot, questId)"
  "OnParticipationPersisted(record.state)"
  "accept quarantine before any PARTICIPATING transition")
require_text("${manager_accept_compact}"
  "MarkUncertainAcceptSave(bot,questId);returnfalse"
  "accept save failure stops the same Player incarnation")

# A fresh successful human turn-in creates a canonical ender marker only when
# at least one foundation row exists, and promotes all actual participants in
# the same direct DB transaction. Failed writes are retried on the owner's own
# Player update; a sentinel makes wake-query failure distinguishable from no
# online participants.
foreach(required
    "unrewardedBeforeHandler"
    "!player->GetQuestRewardStatus(questId)"
    "sCompanionQuestShareMgr.ObservePlayerReward(player, questId, questEnder)")
  require_text("${scripts}" "${required}" "fresh human reward observation ${required}")
endforeach()
foreach(required
    "player->IsInWorld()"
    "unrewardedBeforeHandler.erase(key)"
    "unrewardedBeforeHandler.insert(key)")
  require_text("${packet_receive}" "${required}"
    "bounded pre-handler reward snapshot: ${required}")
endforeach()
foreach(required
    "unrewardedBeforeHandler.erase(key)"
    "!wasUnrewarded"
    "!player->GetQuestRewardStatus(questId)"
    "ObservePlayerReward(player, questId, questEnder)")
  require_text("${packet_handled}" "${required}"
    "consumed successful reward snapshot: ${required}")
endforeach()
require_before("${packet_handled}" "unrewardedBeforeHandler.erase(key)"
  "ObservePlayerReward(player, questId, questEnder)"
  "pre-handler snapshot consumed before durable observation")
require_before("${packet_handled}" "ObservePlayerReward(player, questId, questEnder)"
  "if (!player->IsInWorld())" "DB-only observation survives reward-triggered transfer")
require_before("${packet_handled}" "if (!player->IsInWorld())"
  "HandleMasterIncomingPacket(packet)" "packet fanout remains on a live player map")
require_text("${scripts}" "ClearRewardSnapshots(player)"
  "reward snapshot cleanup on player lifecycle exit")
require_text("${scripts}" "uint32(*itr >> 32) == ownerGuid"
  "cleanup removes every quest snapshot for the departing player")
require_text("${script_logout}" "ClearRewardSnapshots(player)"
  "reward snapshots cleared before logout destroys player context")
require_text("${script_release}" "ClearRewardSnapshots(player)"
  "reward snapshots cleared when a client takes control")
foreach(required
    "WHERE EXISTS (SELECT 1 FROM"
    "candidate.`value` IN ('"
    "turnin.`bot`=participant.`owner`"
    "participant.`data`=turnin.`data`"
    "CharacterDatabase.DirectTransaction"
    "connection.Execute(markerSql.str().c_str())"
    "connection.Execute(participantSql.str().c_str())")
  require_text("${manager_observe}" "${required}" "atomic scoped turn-in marker: ${required}")
endforeach()
require_text("${manager_observe}" "ON DUPLICATE KEY UPDATE `id`=`id`"
  "first observed quest ender remains canonical")
foreach(required
    "CompanionQuestShareState::PREPARED"
    "CompanionQuestShareState::PARTICIPATING"
    "CompanionQuestShareState::PLAYER_REWARDED"
    "CompanionQuestShareState::CLOSED_UNPARTICIPATED")
  require_text("${manager_observe}" "${required}"
    "atomic observed-turn-in lifecycle ${required}")
endforeach()
foreach(required
    "participant.`value`=CASE WHEN participant.`value`='"
    "participant.`value` IN ('")
  require_text("${manager_observe}" "${required}"
    "state-specific participant mapping: ${required}")
endforeach()
require_text("${manager_observe}" "participant.`data`=turnin.`data`"
  "all observed-turn-in outcomes use canonical marker ender")
require_before("${manager_observe}" "CharacterDatabase.DirectTransaction"
  "connection.Execute(markerSql.str().c_str())" "transaction begins before marker write")
require_before("${manager_observe}" "connection.Execute(markerSql.str().c_str())"
  "connection.Execute(participantSql.str().c_str())" "marker precedes participant mapping")
foreach(required
    "SqlConnection::Lock guard(m_pAsyncConn)"
    "guard->BeginTransaction()"
    "body(*guard.operator->())"
    "guard->CommitTransaction()"
    "guard->RollbackTransaction()")
  require_text("${direct_transaction}" "${required}"
    "same-connection direct transaction primitive: ${required}")
endforeach()
require_before("${direct_transaction}" "guard->BeginTransaction()"
  "body(*guard.operator->())" "BEGIN before observer statements")
require_before("${direct_transaction}" "body(*guard.operator->())"
  "guard->CommitTransaction()" "observer statements before COMMIT")
require_text("${sql_transaction_execute_compact}"
  "if(!conn->BeginTransaction())returnfalse;"
  "queued transaction aborts when BEGIN fails")
require_text("${sql_transaction_execute_compact}"
  "if(!conn->CommitTransaction()){conn->RollbackTransaction();returnfalse;}returntrue;"
  "queued transaction rolls back a failed COMMIT and reports only success")
require_text("${manager}" "companion_quest_turnin:" "dedicated turn-in marker namespace")
require_text("${manager}" "kObservationWriteAttempts" "immediate observation retry")
require_text("${manager}" "ScheduleObservationRetry" "observation retry scheduling")
require_text("${manager}" "void CompanionQuestShareMgr::UpdateOwner"
  "owner-thread observation retry driver")
require_text("${scripts}" "sCompanionQuestShareMgr.UpdateOwner(player, diff)"
  "owner Player-update retry hook")
require_text("${manager}" "UNION ALL SELECT 0" "wake-query failure sentinel")
foreach(required
    "CompanionQuestShareState::PREPARED"
    "CompanionQuestShareState::PLAYER_REWARDED")
  require_text("${manager_wake_rewards}" "${required}"
    "wake retry lifecycle ${required}")
endforeach()
require_text("${manager_observe_public_compact}"
  "if(WakeRewardRetries(ownerGuid,questId))CancelObservationRetry(ownerGuid,questId)"
  "observation retry retained when wake lookup is uncertain")
require_text("${manager_update_owner_compact}"
  "if(WakeRewardRetries(ownerGuid,questId))CancelObservationRetry(ownerGuid,questId)"
  "owner-update retry retained when wake lookup is uncertain")

# Reconciliation runs only from the bot's map-owned Player hook after the
# cached master pointer is revalidated. A master change triggers a fresh scan;
# old-owner PLAYER_REWARDED records still use their persisted owner key, while
# unqualified admission recovery is restricted to the current owner.
require_text("${manager_reconcile}" "LoadPending(botGuid, records)"
  "all-owner bot-scoped pending query")
require_text("${manager_reconcile}" "record.ownerGuid == currentOwnerGuid"
  "current-owner qualification for admission recovery")
require_text("${manager_reconcile}" "LookupTurnIn(record.ownerGuid, questId, markerEnder)"
  "durable marker lookup under each record owner")
require_text("${manager_reconcile}" "RewardInternal(ai, record.ownerGuid, questId)"
  "old-owner qualified delivery recovery")
require_text("${manager}" "initializedBotOwners" "owner-aware first-update reconciliation")
require_text("${manager_update_compact}"
  "initialized==initializedBotOwners.end()||initialized->second!=ownerGuid"
  "reconcile trigger after master change")
require_text("${manager}" "retryDelays.lower_bound(std::make_pair(botGuid, uint32(0)))"
  "bot-scoped retry iteration")
require_text("${manager}" "liveAcceptRetryOwners.lower_bound(std::make_pair(botGuid, uint32(0)))"
  "logout cleanup of bot-scoped live offers")
require_text("${manager_update}" "runReconcile = true"
  "non-live durable retry is routed through all-owner reconciliation")
require_text("${non_live_retry}" "runReconcile = true"
  "quest-specific durable wake invokes bot-wide reconciliation")
forbid_text("${non_live_retry}" "Reward(ai"
  "current-master reward dispatch for a possibly old-owner wake")
forbid_text("${non_live_retry}" "RewardInternal"
  "guessed-owner reward dispatch before ledger reconciliation")
require_text("${manager_update}" "liveAccept->second != ownerGuid"
  "stale live offer canceled after master change")
require_text("${scripts}" "ai->RevalidateMasterPointer();"
  "master pointer revalidation")
require_text("${scripts}" "sCompanionQuestShareMgr.Update(ai, diff)"
  "bot-owned map-thread recovery driver")
require_text("${scripts}" "sCompanionQuestShareMgr.OnBotLogout(player)"
  "logout cleanup before AI removal")
require_text("${host_hooks}" "sCompanionQuestShareMgr.OnBotRelease(player)"
  "central AI-removal transient cleanup")
string(FIND "${scripts}" "ai->RevalidateMasterPointer();" revalidate_offset)
string(FIND "${scripts}" "sCompanionQuestShareMgr.Update(ai, diff)" update_offset)
if(revalidate_offset EQUAL -1 OR update_offset EQUAL -1 OR revalidate_offset GREATER update_offset)
  message(FATAL_ERROR "Companion manager runs before master-pointer revalidation")
endif()
forbid_text("${playerbot_mgr}" "sCompanionQuestShareMgr.Update"
  "master-thread companion retry driver")
forbid_text("${playerbot_mgr}" "sCompanionQuestShareMgr.Reconcile"
  "master-thread companion reconciliation")
forbid_text("${manager_reconcile}" "GetQuestStatusMap"
  "quest-history scan during reconciliation")
require_text("${manager_reconcile}" "CompanionQuestShareState::CLOSED_UNPARTICIPATED"
  "terminal close for a nonparticipant after turn-in")
require_text("${manager_reconcile}" "HasUncertainAcceptSave(botGuid, questId)"
  "reconciliation respects acceptance-save quarantine")
require_before("${manager_reconcile}" "SaveToDB(true, true, true)"
  "MarkUncertainAcceptSave(bot, questId)"
  "failed reconciliation save quarantine")
require_before("${manager_reconcile}" "MarkUncertainAcceptSave(bot, questId)"
  "OnParticipationPersisted(record.state)"
  "reconciliation quarantine before PARTICIPATING transition")
require_text("${manager_reconcile_compact}"
  "MarkUncertainAcceptSave(bot,questId);continue"
  "reconciliation stops quarantined Player instance")
require_text("${manager_release}" "ClearBotTransientState(botGuid)"
  "central release invokes bot transient cleanup")
foreach(required
    "bot->GetDividerQuestId()"
    "bot->GetDividerGuid()"
    "liveAcceptRetryOwners.find("
    "retry->second == dividerGuid.GetCounter()"
    "bot->ClearDividerGuid()")
  require_text("${manager_release}" "${required}"
    "released live-accept divider cleanup: ${required}")
endforeach()
require_before("${manager_release}" "liveAcceptRetryOwners.find("
  "ClearBotTransientState(botGuid)"
  "live accept is matched before its retry record is discarded")
require_before("${manager_release}" "bot->ClearDividerGuid()"
  "ClearBotTransientState(botGuid)"
  "owned live-accept divider is cleared before retry cleanup")
require_text("${manager}" "initializedBotOwners.erase(botGuid)"
  "release clears initialized-owner cache")
require_text("${manager}"
  "retryDelays.lower_bound(std::make_pair(botGuid, uint32(0)))"
  "release clears every bot-scoped durable retry timer")
require_text("${manager}"
  "liveAcceptRetryOwners.lower_bound(std::make_pair(botGuid, uint32(0)))"
  "release clears every bot-scoped live offer")
forbid_text("${manager_release}" "uncertainAcceptSaves.erase"
  "accept quarantine erased merely by AI release")
forbid_text("${manager_release}" "uncertainRewardSaves.erase"
  "reward quarantine erased merely by AI release")
foreach(scope manager_loaded manager_logout)
  require_text("${${scope}}" "uncertainAcceptSaves.erase"
    "accept quarantine reset after authoritative reload/logout")
  require_text("${${scope}}" "uncertainRewardSaves.erase"
    "reward quarantine reset after authoritative reload/logout")
endforeach()
require_text("${scripts}" "sCompanionQuestShareMgr.OnBotLoaded(player)"
  "authoritative bot DB load clears prior Player-incarnation quarantine")
require_text("${script_logout}" "sCompanionQuestShareMgr.OnBotLogout(player)"
  "full quarantine cleanup on actual logout")
forbid_text("${script_release}" "OnBotLogout"
  "full quarantine cleanup on release-to-client")

# Pending rows intercept every bot turn-in path. Delivery requires the durable
# PLAYER_REWARDED row and the persisted real quest ender; no live owner reward
# read or owner-as-ender fallback is permitted in the delivery function.
require_text("${talk_action}" "sCompanionQuestShareMgr.IsPending(ai, questId)"
  "packet turn-in interception")
require_text("${talk_action}" "sCompanionQuestShareMgr.IsPending(ai, quest->GetQuestId())"
  "NPC quest-processing interception")
require_text("${reward_action}" "sCompanionQuestShareMgr.IsPending(ai, questID)"
  "manual reward-selection interception")
require_text("${manager_reward}"
  "record.state != CompanionQuestShareState::PLAYER_REWARDED"
  "durable player-transition qualification")
require_text("${manager_reward}"
  "bot->GetObjectByTypeMask(record.questEnder, TYPEMASK_CREATURE_OR_GAMEOBJECT)"
  "persisted real quest ender lookup")
require_text("${manager_reward}" "!rewardSource || !bot->IsInMap(rewardSource)"
  "fail-closed real quest-ender requirement")
forbid_text("${manager_reward}" "owner->GetQuestRewardStatus"
  "live owner reward qualification")
forbid_text("${manager_reward}" "rewardSource = owner"
  "owner fallback as synthetic quest ender")
forbid_text("${manager_reward}" "RestoreAcceptedQuest"
  "reward-time quest restoration or re-add")

# Delivery side effects become durable on the bot before the ledger is closed.
# The expected-state transition is then verified before retry interception is
# canceled. This checks the achievable ordering without claiming a database
# transaction spans native quest/item side effects.
slice_from("${manager_reward}" "RewardCompanionQuest(quest, rewardSource)"
  manager_reward_delivery "companion reward delivery tail")
compact_text("${manager_reward_delivery}" manager_reward_delivery_compact)
require_before("${manager_reward_delivery}" "RewardCompanionQuest(quest, rewardSource)"
  "SaveToDB(true, true, true)" "native reward before bot save")
require_before("${manager_reward_delivery}" "SaveToDB(true, true, true)"
  "TransitionRecord(record" "bot save before PLAYER_REWARDED to BOT_REWARDED transition")
require_text("${manager_reward_delivery_compact}"
  "TransitionRecord(record,CompanionQuestShareState::PLAYER_REWARDED,CompanionQuestShareState::BOT_REWARDED"
  "expected-state PLAYER_REWARDED to BOT_REWARDED transition")
require_before("${manager_reward_delivery}" "TransitionRecord(record"
  "CompanionQuestShareRecord persisted" "ledger transition before verification lookup")
require_before("${manager_reward_delivery}" "CompanionQuestShareRecord persisted"
  "CancelRetry(bot, questId)" "verification lookup before retry cancellation")
slice_from("${manager_reward_delivery}" "CompanionQuestShareRecord persisted"
  manager_reward_verify "post-transition reward verification")
require_before("${manager_reward_verify}" "Lookup(" "CancelRetry(bot, questId)"
  "verified BOT_REWARDED lookup before retry cancellation")
require_before("${manager_reward}" "HasUncertainRewardSave(botGuid, questId)"
  "Lookup(ownerGuid, botGuid, questId, record)"
  "reward quarantine check before delivery lookup")
require_before("${manager_reward_delivery}" "SaveToDB(true, true, true)"
  "MarkUncertainRewardSave(bot, questId)" "failed reward save quarantine")
require_before("${manager_reward_delivery}" "MarkUncertainRewardSave(bot, questId)"
  "OnRewardAttempted(" "reward quarantine before BOT_REWARDED transition")
require_text("${manager_reward_delivery_compact}"
  "MarkUncertainRewardSave(bot,questId);returnfalse"
  "reward save failure stops the same Player incarnation")

string(FIND "${talk_action}" "bool TalkToQuestGiverAction::RewardCompanionQuest" companion_reward_start)
if(companion_reward_start EQUAL -1)
  message(FATAL_ERROR "Could not isolate RewardCompanionQuest")
endif()
string(SUBSTRING "${talk_action}" ${companion_reward_start} -1 companion_reward)
foreach(required
    "QUEST_STATUS_INCOMPLETE"
    "QUEST_SPECIAL_FLAG_TIMED"
    "SatisfyQuestChallenges"
    "GetRewOrReqMoney"
    "CanStoreQuestReward"
    "BestRewards(quest)"
    "RewardQuest(quest"
    "SetQuestStatus(questId, QUEST_STATUS_NONE)")
  require_text("${companion_reward}" "${required}" "scoped reward step ${required}")
endforeach()
foreach(forbidden
    "CompleteQuest("
    "FullQuestComplete("
    "KilledMonster("
    "CastedCreatureOrGO("
    "StoreNewItem("
    "SetReputation("
    "AddQuest(")
  forbid_text("${companion_reward}" "${forbidden}" "objective or quest synthesis ${forbidden}")
endforeach()

# NONE+rewarded is the narrow out-of-order history shape: Q1 remains
# available, Q3 sees Q2's reward bit, and Q2 cannot be accepted twice.
require_text("${player}" "(itr->second.m_rewarded && !qInfo->IsRepeatable())"
  "non-repeatable NONE+rewarded duplicate guard")
require_text("${player}" "if (itr != mQuestStatus.end() && !qInfo->IsRepeatable())"
  "non-repeatable NONE+rewarded previous-quest history")
require_text("${player}" "return CanStoreQuestReward(pQuest, reward, msg);"
  "indexed native reward capacity path")
require_text("${player_h}" "bool CanStoreQuestReward(Quest const* pQuest"
  "public non-objective reward-capacity contract")
require_text("${manager}" "IsNativeRewarded(bot, questId)"
  "native reward reconciliation")

# Keep this foundation independent from the random-bot prerequisite mutator.
foreach(source "${manager}" "${accept_action}" "${talk_action}" "${reward_action}")
  forbid_text("${source}" "randomBotPreQuests"
    "random prequest mutation in companion foundation")
endforeach()

message(STATUS "COMPANION_QUEST_SHARE_SOURCE_CONTRACT=PASS")
