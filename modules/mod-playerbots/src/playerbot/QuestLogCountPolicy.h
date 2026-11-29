#pragma once

#include <cstdint>

namespace ai::quest_log_count
{
// twow-repo#784: the counter of CleanQuestLogAction::DropQuestType. The counting pass counts the quests that are not
// failed (and not class quests); a failed quest is dropped in the same pass or a later one without ever having been
// counted. Lowering the counter for it wrapped the uint8 from 0 to 255, and the following passes then dropped quests as if
// the log held more than 200. Only a quest that was counted lowers the counter.
inline void AfterDrop(std::uint8_t& counted, bool wasFailed)
{
    if (!wasFailed && counted > 0)
        --counted;
}
}
