#pragma once

#include <cstdint>

namespace ai::instance_stay
{
// twow-repo#752 fix A (AiPlayerbot.Rescue.StayInInstance, OB-00 08.12.2026): an ALIVE bot inside a dungeon or raid map stays
// there when "unstuck" fires for "move long stuck" / "combat long stuck". Pure rules, no game types, no config reads, no logging.
//
// Why: the long-stuck branches of UnstuckAction start the hearthstone or repop (RepopAction: resurrect, group leave, teleport to
// the race start or homebind) - with Rescue.RepopDeadOnly the QuestRescue hub teleport instead. Inside an instance each of them
// takes a living member out of its run. Evidence (t9c, 07.12./08.12.): Dragonmaw run disabled with the tank on map 0 at its race
// start; with RepopDeadOnly=1 139 alive combat_long fallbacks in 60 min, none of them a reason to leave. With the switch such a
// bot only gets the reset of the short stuck. A dead bot (ghost) and a bot led by a real player keep the old answer.

// Cohort mode (CohortPolicy.h): 0 off, 1 all, 2 cohort B, 3 cohort A; anything else is off.
inline std::uint32_t ClampMode(int value)
{
    return value >= 0 && value <= 3 ? std::uint32_t(value) : 0u;
}

// The gate (after the cohort check): alive, on a dungeon/raid map, not led by a real player.
inline bool Holds(bool alive, bool inInstance, bool realPlayerMaster)
{
    return alive && inInstance && !realPlayerMaster;
}
}
