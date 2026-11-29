#pragma once

// twow-repo#640 TELE-01 Stage B (AiPlayerbot.Telemetry.Enable, default 0; owner order via OB-00 28.11.2026; plan TELE-640 v0.2):
// one [BotHour] line per roster bot and clock hour with the ADR-0031 values that no line had per hour - quest turn-ins, XP,
// profession skill, equipment - plus deaths and the bot's online seconds. ops/telemetry/tele-hourly.sh reads it.
//
// State snapshots, not event hooks (adversarial review 28.11.2026): XP is the change of (level, PLAYER_XP); gear is the 19 slot
// entries plus the bot's gear score at the hour roll (the equip paths unequip weapons first, the factory equips without an action,
// a fishing pole is not gear); skills are the pure values (no lure bonus). Only turn-ins are counted as events, at the bot's
// existing reward notes (both reward sources, repeatables included). Everything runs on the bot's own update thread and reads
// only the bot's own Player. Pure header: no game types; unit tests in t/tele_hour_policy_tests.cpp.

#include <cstdint>
#include <cstdio>
#include <string>

namespace ai::tele_hour
{
// AiPlayerbot.Telemetry.Enable: 1 = on; 0 and every other value = off.
inline bool Enabled(std::int32_t value)
{
    return value == 1;
}

constexpr std::uint32_t HourSeconds = 3600;
// a step between two ticks longer than this is not online time (the bot was not updated), as BotActivityPolicy.h MaxCreditSeconds
constexpr std::uint32_t MaxCreditSeconds = 120;

// The bot's own clock hour. Tick() on every pass: credits the seconds since the last pass to the hour, and returns true once a
// pass falls into a later hour; the caller then writes the line of `hour` and calls StartHour(now). Hours without a single pass
// get no line (as [BotActivity]). The first hour after the start is partial (the clock began inside it).
struct Clock
{
    std::uint32_t hour = 0;
    std::uint32_t last = 0;
    std::uint32_t online = 0;
    std::uint32_t step = 0;   // the last step between two passes
    bool started = false;
    bool partial = true;

    // -> true: a new hour began (`hour` is still the finished one)
    bool Tick(std::uint32_t now)
    {
        if (!started)
        {
            started = true;
            hour = now / HourSeconds;
            last = now;
            partial = true;
            return false;
        }
        std::uint32_t const elapsed = now >= last ? now - last : 0;
        step = elapsed;
        std::uint32_t const nowHour = now / HourSeconds;
        if (nowHour != hour)
        {
            // the part of the step up to the hour's end belongs to the finished hour
            std::uint32_t const end = (hour + 1) * HourSeconds;
            if (elapsed <= MaxCreditSeconds && end > last)
                online += end - last < elapsed ? end - last : elapsed;
            last = now;
            return true;
        }
        if (elapsed <= MaxCreditSeconds)
            online += elapsed;
        last = now;
        return false;
    }

    void StartHour(std::uint32_t now)
    {
        std::uint32_t const begin = (now / HourSeconds) * HourSeconds;
        hour = now / HourSeconds;
        // the part of the rolling step inside the new hour (none after a gap)
        std::uint32_t const inside = now - begin;
        online = step <= MaxCreditSeconds ? (inside < step ? inside : step) : 0;
        last = now;
        partial = false;
    }
};

// Gear: the 19 equipment slots (EQUIPMENT_SLOT_START .. END). The shirt (3) and the tabard (18) carry no stats and are not
// counted; the off hand of a two-hand weapon is not "empty".
constexpr std::uint8_t GearSlots = 19;
constexpr std::uint8_t SlotShirt = 3;
constexpr std::uint8_t SlotTabard = 18;

inline bool CountsSlot(std::uint8_t slot)
{
    return slot < GearSlots && slot != SlotShirt && slot != SlotTabard;
}

struct Slot
{
    std::uint32_t entry = 0;   // item template, 0 = empty
    std::uint32_t weight = 0;  // the bot's own stat weight of the item (RandomItemMgr ItemStatWeight), the rule it equips by
};

struct GearDiff
{
    std::uint32_t changed = 0;   // slots whose item differs from the last hour
    std::uint32_t upgrades = 0;  // of those: a filled empty slot, or a higher stat weight
    std::uint32_t loops = 0;     // of those: back to the item of two hours ago (A -> B -> A)
};

// prev = last hour, prev2 = the hour before (havePrev2 false in the first two hours), cur = now
inline GearDiff DiffGear(Slot const* prev, Slot const* prev2, bool havePrev2, Slot const* cur)
{
    GearDiff d;
    for (std::uint8_t s = 0; s < GearSlots; ++s)
    {
        if (!CountsSlot(s) || cur[s].entry == prev[s].entry)
            continue;
        ++d.changed;
        if (cur[s].entry && (!prev[s].entry || cur[s].weight > prev[s].weight))
            ++d.upgrades;
        if (havePrev2 && cur[s].entry && cur[s].entry == prev2[s].entry)
            ++d.loops;
    }
    return d;
}

// Profession skills: primary (Jewelcrafting 755 is learnable on this realm, OB-40 28.11.2026), then secondary (142 = Survival).
constexpr std::uint8_t SkillCount = 14;
constexpr std::uint16_t Skills[SkillCount] = {164, 165, 171, 182, 186, 197, 202, 333, 393, 755, 129, 142, 185, 356};
constexpr std::uint8_t PrimaryCount = 10;

// Skill points gained against the last snapshot. A skill the bot did not have (0) is a learn, not a rise: it does not count.
inline std::uint32_t SkillUps(std::uint16_t const* prev, std::uint16_t const* cur)
{
    std::uint32_t ups = 0;
    for (std::uint8_t i = 0; i < SkillCount; ++i)
        if (prev[i] > 0 && cur[i] > prev[i])
            ups += std::uint32_t(cur[i] - prev[i]);
    return ups;
}

// "171:120,182:95" for the skills the bot has, "-" for none
inline std::string FormatSkills(std::uint16_t const* values)
{
    std::string out;
    for (std::uint8_t i = 0; i < SkillCount; ++i)
    {
        if (!values[i])
            continue;
        if (!out.empty())
            out += ',';
        out += std::to_string(Skills[i]) + ":" + std::to_string(values[i]);
    }
    return out.empty() ? std::string("-") : out;
}

// XP gained between two (cumulative) totals; a lower total (a level reset) counts 0
inline std::uint64_t XpGained(std::uint64_t before, std::uint64_t after)
{
    return after > before ? after - before : 0;
}

struct Line
{
    std::uint32_t bot = 0;
    std::uint32_t level = 0;
    std::uint32_t hour = 0;
    std::uint32_t online = 0;
    std::uint64_t xp = 0;
    std::uint32_t turnins = 0;
    std::uint32_t turninsRep = 0;   // of those: repeatable quests (OB-40 28.11.2026)
    std::uint32_t deaths = 0;
    GearDiff gear;
    std::uint32_t skillUps = 0;
    std::int64_t gsDelta = 0;
    float ilvlAvg = 0.0f;
    std::uint32_t emptySlots = 0;
    std::uint32_t gs = 0;
    std::string skills = "-";
    bool partial = false;
};

// "[BotHour] bot= level= hour= online_s= xp= turnins_ok= turnins_rep= deaths= slots_changed= upgrades= equip_loops= skill_ups= gs_delta=
// ilvl_avg= empty_slots= gs= prof= partial=" - the field names ops/telemetry/tele-hourly.awk reads (hour = unix time / 3600).
inline std::string FormatLine(Line const& l)
{
    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "[BotHour] bot=%u level=%u hour=%u online_s=%u xp=%llu turnins_ok=%u turnins_rep=%u deaths=%u slots_changed=%u upgrades=%u "
        "equip_loops=%u skill_ups=%u gs_delta=%lld ilvl_avg=%.1f empty_slots=%u gs=%u prof=",
        l.bot, l.level, l.hour, l.online, static_cast<unsigned long long>(l.xp), l.turnins, l.turninsRep, l.deaths, l.gear.changed,
        l.gear.upgrades, l.gear.loops, l.skillUps, static_cast<long long>(l.gsDelta), double(l.ilvlAvg), l.emptySlots, l.gs);
    return std::string(buf) + l.skills + " partial=" + (l.partial ? "1" : "0");
}
}
