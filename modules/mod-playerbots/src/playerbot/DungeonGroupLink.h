#pragma once

#include "playerbot/playerbot.h"              // sObjectMgr (the areatrigger tables), sLog
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/DungeonRunBridge.h"       // part B's seam: the boxes, the hooks, the run info
#include "playerbot/GroupManagerPolicy.h"
#include "playerbot/GroupDirectivePolicy.h"   // RunEndIn, RunStartedIn, DungeonMapInfo, DungeonBotCounts
#include "playerbot/DungeonGroupPolicy.h"
#include "playerbot/GroupManagerView.h"       // InRunHold (the manager's view, any thread)
#include "playerbot/RosterSnapshotPolicy.h"

#include <atomic>
#include <cstdint>
#include <vector>

// twow-repo#751 part A (T34; plan T34-IMPL-PLAN-v0 2.4, design notes v0.2/v0.3, OB-10 + CLI-Projekt 06.12.2026; Types bit 4,
// default 0): the one place where the group manager's DUNGEON groups touch part B (DungeonRunBridge.h) and the game's
// areatrigger tables. Header-only, so GroupManager.cpp stays free of part B's names and of the object manager (scaffold rule),
// and the bot side (PlayerbotAI.cpp, the T02-GROUP handler) reads the same gate. World thread unless a function says otherwise.
// No group write, no teleport, no instance bind: the manager acts through its op queue and its directives only.
namespace ai::dungeon_link
{
// ---- the gate (plan 1.1, OB-10 Q1 (a) / Q4 (a)) -----------------------------------------------------------------------------
// Live = the Dungeon type is on in the live types (LiveTypesNow: arbiter, supervisor, StatusSeconds), part B runs
// (DungeonRun.Enable, its start hook registered by dungeon clear) and the QUEST join path takes 5 (QuestGroups.MaxSize >= 5).
inline bool Live(std::uint32_t liveTypes)
{
    return (liveTypes & ai::group_mgr::kTypeDungeon) != 0
        && sPlayerbotAIConfig.dungeonRunEnable
        && ai::dungeon_run::Registered().start != nullptr
        && sPlayerbotAIConfig.questGroupsMaxSize >= ai::group_mgr::kDungeonSize;
}

// The same from the config alone (any thread: the join permit in GroupOps, the bot's own role fact): Types after the mask.
inline bool LiveFromConfig()
{
    return Live(ai::group_mgr::SanitizeTypes(sPlayerbotAIConfig.botGroupsManagerTypes));
}

// twow-repo#751 part A (T34, OB-10 1a 06.12.2026): a bot of a held DUNGEON group posts its GatherPlace also while Gather is 0,
// only while the gate is live (the manager's dungeon_inside instance and entry split). heldDungeon = the bot's own held group
// type is Dungeon (its own state, no Group read). Gate off = false: the key-0 post count and bytes stay as today.
inline bool PostPlaceForDungeon(bool heldDungeon)
{
    return LiveFromConfig() && heldDungeon;
}

// ---- the bot's own role (plan 2.7, bot thread) ------------------------------------------------------------------------------
// The roster snapshot the bot publishes from its own thread (IsTankFor / IsHealFor of itself) as a group_mgr::Role; a never
// written snapshot (no valid bit) is unknown (0), not dps. The plan role and the kit rule (E2) stay out of v0.
inline std::uint8_t RoleFact(std::uint32_t rosterPacked)
{
    ai::roster_snapshot::Unpacked const u = ai::roster_snapshot::Unpack(rosterPacked);
    if (!u.valid)
        return 0;
    switch (u.role)
    {
        case ai::roster_snapshot::RoleTank: return std::uint8_t(ai::group_mgr::Role::Tank);
        case ai::roster_snapshot::RoleHeal: return std::uint8_t(ai::group_mgr::Role::Healer);
        case ai::roster_snapshot::RoleDps: return std::uint8_t(ai::group_mgr::Role::Dps);
        default: break;
    }
    return 0;
}

// ---- part B's handshake (DungeonRunBridge.h v1.1) ---------------------------------------------------------------------------
// The inRunHold hook part B's thread asks (design note v0.3 section 5): the manager's view, no engine access.
inline bool HoldHook(std::uint32_t groupId, std::uint32_t serial)
{
    return ai::group_mgr::InRunHold(groupId, serial);
}

// The Ready post. The hook is registered first: without it B refuses the run (no_hold_hook). False = the box is full (the
// engine posts again next pass).
inline bool PostRunReady(std::uint32_t core, std::uint32_t serial, std::uint32_t leaderLow, std::uint32_t map, std::uint32_t minLevel,
    std::uint32_t maxLevel)
{
    ai::dungeon_run::GroupRegistered().inRunHold = &HoldHook;
    ai::dungeon_run::Ready ready;
    ready.groupId = core;
    ready.serial = serial;
    ready.leaderLow = leaderLow;
    ready.dungeonMap = map;
    ready.minLevel = minLevel;
    ready.maxLevel = maxLevel;
    return ai::dungeon_run::ReadyMailbox().Post(ready);
}

// The group is gone (Sweep: every member out of the core group): B may reset the instance. B ignores repeats; a full box is
// B's disband_timeout (plan Q8).
inline void PostRunGone(std::uint32_t core, std::uint32_t serial)
{
    ai::dungeon_run::Disbanded gone;
    gone.groupId = core;
    gone.serial = serial;
    ai::dungeon_run::DisbandedMailbox().Post(gone);
}

// Part B's run ends since the last pass, bucketed (RunEndBucketOf); appended to out.
inline void TakeRunEnds(std::vector<ai::group_mgr::RunEndIn>& out)
{
    for (ai::dungeon_run::RunEnd const& e : ai::dungeon_run::RunEndMailbox().Drain())
    {
        ai::group_mgr::RunEndIn in;
        in.core = e.groupId;
        in.serial = e.serial;
        in.bucket = ai::group_mgr::RunEndBucketOf(e.reason.c_str());
        out.push_back(in);
    }
}

// Part B's Started posts since the last pass (the group stands complete in one instance; A arms the hold); appended to out.
inline void TakeStarted(std::vector<ai::group_mgr::RunStartedIn>& out)
{
    for (ai::dungeon_run::Started const& s : ai::dungeon_run::StartedMailbox().Drain())
    {
        ai::group_mgr::RunStartedIn in;
        in.core = s.groupId;
        in.serial = s.serial;
        out.push_back(in);
    }
}

// ---- the bots' entry counts (v0.2 section 5, v0.3 section 7; any thread) -----------------------------------------------------
// The bot side notes each entrance trigger it fires on its own thread (an attempt: one the core refuses counts too); the
// manager takes the increments once per pass (minute2 dungeon_entry_enter, Dungeon type on only). The entry split is the
// manager's own count from the posted snapshots (dungeon_inside, OB-10 Q-B): the bot side noted none (a cross-Map fact).
inline std::atomic<std::uint64_t>& EntryEnterTotal()
{
    static std::atomic<std::uint64_t> n{ 0 };
    return n;
}

inline void NoteEntryEnter()
{
    EntryEnterTotal().fetch_add(1, std::memory_order_relaxed);
}

inline ai::group_mgr::DungeonBotCounts TakeBotCounts()
{
    ai::group_mgr::DungeonBotCounts c;
    c.entryEnter = EntryEnterTotal().exchange(0, std::memory_order_relaxed);
    return c;
}

// ---- the per-map cache (design note v0.2 sections 2 and 4 + its v0.2 entry note; built once, world thread) -----------------
// The areatrigger id of a teleport row, found by the row's address (GetGoBackTrigger / GetMapEntranceTrigger return the row,
// not its id); 0 = none.
inline std::uint32_t TriggerIdOf(AreaTriggerTeleport const* row)
{
    if (!row)
        return 0;
    for (auto const& entry : sObjectMgr.GetAreaTriggersMap())
        if (sObjectMgr.GetAreaTriggerTeleport(entry.first) == row)
            return entry.first;
    return 0;
}

// Per allowlisted map: the run info (part B's hook: bossTop; missing or 0 = the map forms nothing), the meeting point (the
// go-back trigger's destination, the point in front of the portal), the exit trigger (the go-back trigger itself, inside) and
// the entrance trigger (GetMapEntranceTrigger; it must stand on the meeting point's map, else fail closed). One line per map
// ("[GroupMgr] event=dungeon_info ..."); only usable maps go into out. False = part B's run-info hook is not registered yet:
// nothing built, the caller asks again (no latch before the hook exists).
inline bool BuildDungeonInfos(std::vector<ai::group_mgr::DungeonMapInfo>& out)
{
    out.clear();
    if (!ai::dungeon_run::Registered().runInfo)
        return false;
    for (std::size_t i = 0; i < ai::group_mgr::kDungeonAllowCount; ++i)
    {
        ai::group_mgr::DungeonAllow const& allow = ai::group_mgr::kDungeonAllow[i];
        ai::group_mgr::DungeonMapInfo d;
        d.info.map = allow.map;
        d.info.teamMask = allow.teamMask;
        ai::dungeon_run::RunInfo run;
        if (ai::dungeon_run::GetRunInfo(allow.map, run))
            d.info.bossTop = run.bossTop;
        AreaTriggerTeleport const* const back = sObjectMgr.GetGoBackTrigger(allow.map);
        AreaTriggerTeleport const* const entrance = sObjectMgr.GetMapEntranceTrigger(allow.map);
        d.exitTrigger = TriggerIdOf(back);
        d.entranceTrigger = TriggerIdOf(entrance);
        AreaTriggerEntry const* const exitBox = d.exitTrigger ? sObjectMgr.GetAreaTrigger(d.exitTrigger) : nullptr;
        AreaTriggerEntry const* const entranceBox = d.entranceTrigger ? sObjectMgr.GetAreaTrigger(d.entranceTrigger) : nullptr;
        if (back)
        {
            d.info.meetingMap = back->destination.mapId;
            d.info.hasMeeting = true;
            d.info.mx = back->destination.x;
            d.info.my = back->destination.y;
        }
        if (exitBox)
        {
            d.exitX = exitBox->x;
            d.exitY = exitBox->y;
        }
        char const* why = "ok";
        bool missing = true;
        if (!d.info.bossTop)
            why = "no_run_info";
        else if (!back || !exitBox || exitBox->mapid != allow.map)
            why = "no_exit_trigger";
        else if (!entranceBox || entranceBox->mapid != d.info.meetingMap)
            why = "no_entrance_trigger";
        else
            missing = false;
        bool const usable = !missing && ai::group_mgr::InfoUsable(d.info);
        sLog.outBasic("[GroupMgr] event=dungeon_info map=%u usable=%u why=%s boss_top=%u meeting_map=%u entrance=%u exit=%u",
            allow.map, usable ? 1u : 0u, why, d.info.bossTop, d.info.meetingMap, d.entranceTrigger, d.exitTrigger);
        if (usable)
            out.push_back(d);
    }
    return true;
}
}
