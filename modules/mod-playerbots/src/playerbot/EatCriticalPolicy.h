#pragma once
#include <cstdint>

// U1 (AiPlayerbot.Food.EatAtCritical): the counting episode behind the [EatCritical] lines, the same in both cohorts. It
// starts when a living bot's out-of-combat engine sees it below the critical health threshold and ends on death or after
// kWindowMs; one episode per bot and window. Pure, so it is unit tested.
namespace ai
{
namespace eat_critical
{
    constexpr std::uint32_t kWindowMs = 30000;

    struct Episode
    {
        bool started = false;       // an episode has started once (startMs is valid)
        bool open = false;
        std::uint32_t startMs = 0;
        std::int32_t ateMs = -1;    // ms from the start to the first update that saw the bot eating, -1 never
    };

    enum class Step { None, Start, End };

    inline Step Advance(Episode& e, std::uint32_t nowMs, bool alive, bool candidate, bool eating)
    {
        std::uint32_t const age = nowMs - e.startMs;   // unsigned: safe across the ms timer wrap
        if (e.open)
        {
            if (alive && eating && e.ateMs < 0)
                e.ateMs = static_cast<std::int32_t>(age);
            if (alive && age < kWindowMs)
                return Step::None;
            e.open = false;
            return Step::End;
        }

        if (!alive || !candidate || (e.started && age < kWindowMs))
            return Step::None;

        e.started = true;
        e.open = true;
        e.startMs = nowMs;
        e.ateMs = -1;
        return Step::Start;
    }
}
}
