#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "playerbot/DungeonRunBridge.h"
#include "playerbot/DungeonRunDriverPolicy.h"

// twow-repo#751 part B (AiPlayerbot.DungeonRun.Enable, default 0): the run driver for pure bot DUNGEON groups. World thread
// only (RandomPlayerbotMgr::UpdateAIInternal). Takes ReadyMailbox posts from the group manager (part A, T34), reads the
// members' own reports (ReportStore, v1.1 A3), starts the dungeon clear run through DungeonRunBridge and ends it; the group
// goes back to A through RunEndMailbox and A's DisbandedMailbox ack gates the instance reset (v1.1 A1). #751 follow-up: at
// Gather -> Starting B posts StartedMailbox; StartRun (B's first movement write) waits for A's hold (InRunHold).
namespace ai::dungeon_driver
{
struct Run
{
    dungeon_run::Ready ready;
    std::vector<uint32_t> members;   // low guids at ready time (the reset needs them after the disband)
    Phase phase = Phase::Gather;
    uint32_t phaseSince = 0;
    uint32_t deadSince = 0;
    bool holdSeen = false;   // #751 follow-up: A's hold for this group id + serial was visible in Starting
    std::string reason;
    ExitState exit;
};

class Driver
{
public:
    void Update();   // one world pass; a no-op with the switch off (the boxes are drained and dropped)
private:
    std::map<uint32_t, Run> runs;   // by group id
    void Begin(dungeon_run::Ready const& ready, uint32_t now);
    GroupFacts Facts(Run const& run, uint32_t now) const;
    void StartExit(Run& run, char const* reason, uint32_t now);
    void StepExit(Run& run, GroupFacts const& facts, uint32_t now);
    bool TakeEnd(Run const& run, std::string& reason) const;
};

Driver& Instance();
}
