// twow-repo#640 TELE-01 Stage B (AiPlayerbot.Telemetry.Enable): the [BotHour] clock, gear diff, skill rises, XP and line format.
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include "TeleHourPolicy.h"

namespace
{
void Require(bool condition, char const* message)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(1);
    }
}

bool Has(std::string const& text, char const* part)
{
    return text.find(part) != std::string::npos;
}
}

int main()
{
    using namespace ai::tele_hour;

    // 1) Switch: 1 = on, everything else off.
    Require(Enabled(1) && !Enabled(0) && !Enabled(2) && !Enabled(-1), "only 1 is on");

    // 2) Clock: credits steps <= 120 s, a gap is not online time, the roll returns true once and keeps the finished hour.
    {
        Clock c;
        std::uint32_t const h0 = 493512u * HourSeconds;   // a clock hour boundary
        Require(!c.Tick(h0 + 600), "first pass starts the clock");
        Require(c.hour == 493512u && c.online == 0 && c.partial, "first hour partial, nothing credited yet");
        Require(!c.Tick(h0 + 660) && c.online == 60, "a 60 s step is credited");
        Require(!c.Tick(h0 + 1260) && c.online == 60, "a 600 s gap is not credited");
        Require(!c.Tick(h0 + 3590) && c.online == 60, "a 2330 s gap is not credited either");
        Require(c.Tick(h0 + 3600 + 20), "the first pass of the next hour rolls");
        Require(c.hour == 493512u && c.online == 70, "the finished hour gets the 10 s up to its end");
        c.StartHour(h0 + 3600 + 20);
        Require(c.hour == 493513u && c.online == 20 && !c.partial, "the new hour starts with the 20 s inside it, not partial");
        Require(!c.Tick(h0 + 3600 + 80) && c.online == 80, "the new hour keeps counting");
    }
    {
        Clock c;
        std::uint32_t const h0 = 493512u * HourSeconds;
        c.Tick(h0 + 3500);
        Require(c.Tick(h0 + 2 * 3600 + 100), "a roll after a long gap");
        Require(c.online == 0, "a gap step credits nothing to the old hour");
        c.StartHour(h0 + 2 * 3600 + 100);
        Require(c.online == 0 && c.hour == 493514u, "nor to the new hour (hours without a pass get no line)");
    }

    // 3) Gear: changed / upgrade / loop; shirt and tabard are not counted.
    {
        Slot prev[GearSlots], prev2[GearSlots], cur[GearSlots];
        prev[0] = {100, 50};  cur[0] = {101, 60};                     // head: better item = upgrade
        prev[4] = {200, 80};  cur[4] = {201, 70};                     // chest: worse item = change, no upgrade
        prev[5] = {0, 0};     cur[5] = {300, 10};                     // waist: filled empty slot = upgrade
        prev2[15] = {400, 90}; prev[15] = {401, 95}; cur[15] = {400, 90};   // main hand back to the item of two hours ago = loop
        prev[3] = {500, 0};   cur[3] = {501, 0};                      // shirt: not counted
        prev[18] = {600, 0};  cur[18] = {0, 0};                       // tabard: not counted
        prev[6] = {700, 30};  cur[6] = {700, 30};                     // legs: unchanged
        GearDiff d = DiffGear(prev, prev2, true, cur);
        Require(d.changed == 4, "4 counted slots changed");
        Require(d.upgrades == 2, "2 upgrades: higher weight, filled slot");
        Require(d.loops == 1, "1 loop: back to the item of two hours ago");
        GearDiff first = DiffGear(prev, prev2, false, cur);
        Require(first.loops == 0 && first.changed == 4, "no loop judgement without the hour before");
        Require(!CountsSlot(SlotShirt) && !CountsSlot(SlotTabard) && CountsSlot(0) && CountsSlot(17) && !CountsSlot(GearSlots),
            "slot set");
    }

    // 4) Skills: a rise counts, a learn (0 -> n) does not, a drop does not.
    {
        std::uint16_t prev[SkillCount] = {};
        std::uint16_t cur[SkillCount] = {};
        prev[0] = 40;  cur[0] = 47;   // 164 Blacksmithing +7
        prev[1] = 0;   cur[1] = 1;    // 165 learned: not a rise
        prev[13] = 80; cur[13] = 75;  // 356 Fishing lower (should not happen with pure values): not counted
        Require(SkillUps(prev, cur) == 7, "skill ups = rises of skills the bot had");
        Require(FormatSkills(cur) == "164:47,165:1,356:75", "skill list in table order");
        std::uint16_t none[SkillCount] = {};
        Require(FormatSkills(none) == "-", "no skill = -");
        Require(Skills[9] == 755 && Skills[11] == 142 && PrimaryCount == 10, "Jewelcrafting primary, Survival secondary");
    }

    // 5) XP: the change of the cumulative total, never negative.
    Require(XpGained(1000, 1500) == 500 && XpGained(1500, 1000) == 0 && XpGained(7, 7) == 0, "xp gained");

    // 6) Line: the field names the evaluator reads, bounded.
    {
        Line l;
        l.bot = 12; l.level = 14; l.hour = 493512; l.online = 3540; l.xp = 4200; l.turnins = 3; l.turninsRep = 1; l.deaths = 1;
        l.gear.changed = 2; l.gear.upgrades = 1; l.gear.loops = 0; l.skillUps = 5; l.gsDelta = -12; l.ilvlAvg = 15.5f;
        l.emptySlots = 4; l.gs = 410; l.skills = "182:40,129:20"; l.partial = true;
        std::string const s = FormatLine(l);
        Require(s.rfind("[BotHour] bot=12 level=14 hour=493512 online_s=3540 xp=4200 turnins_ok=3 turnins_rep=1 deaths=1 ", 0) == 0, "line head");
        Require(Has(s, " slots_changed=2 upgrades=1 equip_loops=0 skill_ups=5 gs_delta=-12 ilvl_avg=15.5 empty_slots=4 gs=410 "),
            "gear and skill fields");
        Require(Has(s, " prof=182:40,129:20 partial=1") && s.substr(s.size() - 9) == "partial=1", "prof and partial last");
        std::uint16_t zero[SkillCount] = {};
        l.skills = FormatSkills(zero);
        Require(Has(FormatLine(l), " prof=- partial=1"), "no skill");
        Line big;
        big.xp = 18446744073709551615ull; big.gsDelta = -9223372036854775807ll; big.bot = 4294967295u;
        Require(FormatLine(big).size() < 400, "line bounded");
    }

    std::cout << "tele_hour_policy_tests passed\n";
    return 0;
}
