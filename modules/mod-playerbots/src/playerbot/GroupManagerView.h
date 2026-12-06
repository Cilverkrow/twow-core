#pragma once

#include <cstdint>

// A3 step 6 T30-1 (design T30 v1.1 2.1, 3.6, 4; AiPlayerbot.BotGroups.Manager.Types, default 0): what the bots' map threads
// may ask the group manager. Light on purpose (no game type): the gates G1-G12, the S7 mirror hooks and the status post include
// this alone. Definitions in GroupManager.cpp. With Types 0 every answer is false / 0 without a lock: OwnsBot reads the two
// switches, the registry answers from an atomic that stays false while it holds nobody.
namespace ai::group_mgr
{
// F1 (a): the bot is in the manager's cohort (BotGroups.Manager) and a type is on (Types != 0, effective after F9).
bool OwnsBot(std::uint32_t guidLow);
// The registry holds the bot: a member, an Exit still open, an exit block, or a group it could not confirm leaving.
bool IsManaged(std::uint32_t guidLow);
// The supervisor's GROUP handler (T02-GROUP ManagedNow; at most once per 10 s per bot, in GROUP or in RESCUE with a held
// group): the registry holds the bot as a live member of the group whose serial has these low 16 bits (the directive's b16-31).
// False for kOrphanGraceMs (GroupManagerPolicy.h) = the bot leaves GROUP. Same fast path as above; no log, no allocation, the
// lock only for the lookup.
bool IsManaged(std::uint32_t guidLow, std::uint16_t serial);
// The one gate of the legacy group writers (G1-G12): owned or held. False for every bot while Types is 0 and nothing is held.
bool Blocks(std::uint32_t guidLow);
// The S7 role mirror (3.6) for a member of a manager QUEST group: 0 none, 1 follower, 2 leader.
std::uint8_t QuestRoleOf(std::uint32_t guidLow);
bool IsQuestMember(std::uint32_t guidLow);
bool IsQuestFollower(std::uint32_t guidLow);
// twow-repo#627 GRP2030 lever 2 (QuestGroups.Manager.DeadQuestEnds, default 0): the manager holds the quest dead (its QUEST groups
// ended without any progress DeadQuestEnds times in a row); the wish of a bot of its cohort skips it. False without a lock while
// no quest is dead.
bool QuestDeadForWish(std::uint32_t questId);
// twow-repo#627 GRP2030 wish skip (OB-00 28.11. R1; QuestGroups.Manager.WishSkipBlocked, default 0): the manager blocks the quest
// for this bot (the retry cooldown after a failed group, attempts used up, its own end reasons); the bot's wish skips it. False
// without a lock while no pair is blocked.
bool QuestBlockedForWish(std::uint32_t low, std::uint32_t questId);
// The S7 queue age mirror (3.6): seconds the bot waits on the quest in the manager's queue (0 = not queued).
std::uint32_t QueuedAge(std::uint32_t guidLow, std::uint32_t questId);
// The key of a manager group by its core group id (ManagerFacts::ReadKey): false = not a manager group.
bool ManagedKeyOf(std::uint32_t coreGroupId, std::uint32_t& questId, std::int8_t& objective);
// twow-repo#751 part A (T34, design note v0.3 section 5; OB-10 + CLI-Projekt 06.12.2026): the manager holds this DUNGEON group for
// part B's run - Started for exactly this core group id and full serial drained and the leg-4 Update posted to all its
// members; false again at the RunEnd of that pair (part B's inRunHold hook, DungeonGroupLink.h). False without a lock while no
// group is held; no log, no allocation.
bool InRunHold(std::uint32_t coreGroupId, std::uint32_t serial);
}
