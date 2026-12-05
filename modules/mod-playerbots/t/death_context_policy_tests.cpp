// P2 planner review 282711fa section 3 (OB-10 e8ed76b9): AiPlayerbot.ActivityTrace.DeathContext - the killer rule, the elite rule,
// the quest delta, the tier text and the [DeathContext] line: every field at its widest stays below LineMax (no truncation), and a
// typical line keeps its field order. Hand-rolled Require(), std::exit(1) on failure, no gtest.
#ifdef _WIN32
#include <windows.h>
#endif
#include "DeathContextPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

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

ai::death_context::UnitFacts Unit(bool alive, std::uint32_t level)
{
    ai::death_context::UnitFacts u;
    u.present = true;
    u.alive = alive;
    u.level = level;
    return u;
}
}

int main()
{
    using namespace ai::death_context;

    // 1) Killer: a living target first; else the highest-level living add (first on a tie); else the dead target; else none.
    {
        UnitFacts const noTarget;
        UnitFacts const adds[] = { Unit(true, 12), Unit(false, 30), Unit(true, 15), Unit(true, 15) };
        Require(KillerOf(Unit(true, 10), adds, 4).src == KillerSrc::Target, "a living target is the killer");
        KillerPick const add = KillerOf(Unit(false, 10), adds, 4);
        Require(add.src == KillerSrc::Add && add.addIndex == 2, "dead target: the highest living add, the first of a tie");
        Require(KillerOf(noTarget, adds, 4).src == KillerSrc::Add, "no target: the highest living add");
        UnitFacts const deadAdds[] = { Unit(false, 40) };
        Require(KillerOf(Unit(false, 10), deadAdds, 1).src == KillerSrc::DeadTarget, "only dead units: the dead target");
        Require(KillerOf(noTarget, deadAdds, 1).src == KillerSrc::None, "no target, no living add: none");
        Require(KillerOf(noTarget, nullptr, 0).src == KillerSrc::None, "nothing at all: none");
        UnitFacts const absent[] = { UnitFacts() };
        Require(KillerOf(Unit(false, 3), absent, 1).src == KillerSrc::DeadTarget, "an absent add is skipped");
        Require(std::strcmp(SrcName(KillerSrc::DeadTarget), "dead_target") == 0 && std::strcmp(SrcName(KillerSrc::None), "none") == 0,
            "source names");
    }

    // 2) Elite as Creature::IsElite: not normal (0), not rare (4). The switch fails closed: only 1 is on.
    {
        Require(Enabled(1) && !Enabled(0) && !Enabled(2) && !Enabled(-1), "switch: 1 on, every other value off");
        Require(!EliteRank(0) && EliteRank(1) && EliteRank(2) && EliteRank(3) && !EliteRank(4), "elite ranks 1-3");
    }

    // 3) Quest delta and tier text.
    {
        Require(QuestDelta(25, 18) == 7 && QuestDelta(15, 18) == -3, "quest level minus bot level");
        Require(QuestDelta(0, 18) == 0 && QuestDelta(-1, 18) == 0, "no own quest level: 0");
        Require(std::strcmp(TierText(0), "-") == 0 && std::strcmp(TierText(1), "A") == 0 && std::strcmp(TierText(2), "B") == 0 &&
            std::strcmp(TierText(3), "C") == 0 && std::strcmp(TierText(9), "-") == 0, "tier text (lastTier = tier + 1, 0 = none)");
    }

    // 4) No truncation: every field at its widest (uint32 max, int32 min, the longest names) fits LineMax with room to spare.
    {
        Fields f;
        f.bot = 0xFFFFFFFFu;
        f.name = "Abcdefghijklmnop";   // 16 characters, above the 12 a character name may have
        f.epoch = 0xFFFFFFFFFFFFFFFFull;
        f.level = f.xpPct = f.map = f.zone = f.area = 0xFFFFFFFFu;
        f.x = f.y = f.z = -99999.9f;
        f.src = KillerSrc::DeadTarget;
        f.killerEntry = f.killerLow = f.killerLevel = f.killerRank = f.killerHpPct = 0xFFFFFFFFu;
        f.killerPlayer = f.killerElite = f.killerAlive = true;
        f.attackers = f.addsMaxLevel = f.addsElite = 0xFFFFFFFFu;
        f.travelPurpose = f.travelQuest = f.travelStatus = 0xFFFFFFFFu;
        f.travelEntry = -2147483647 - 1;
        f.planHas = f.planForced = true;
        f.planKind = "quest_objective";   // the longest KindName
        f.planQuest = f.planDest = f.planZone = f.planAgeS = 0xFFFFFFFFu;
        f.planTier = "-";
        f.mode = "PASSIVE";               // the longest ModeName ("UNKNOWN" has the same length)
        f.questId = f.questMin = 0xFFFFFFFFu;
        f.questLevel = f.questDelta = -2147483647 - 1;
        f.bandMin = f.bandMax = f.bandZone = f.bandMob = 0xFFFFFFFFu;
        char buf[LineMax];
        int const n = Format(f, buf, sizeof(buf));
        Require(n > 0, "the widest line is written");
        Require(std::size_t(n) + 64 < LineMax, "the widest line stays below LineMax with 64 bytes to spare");
        Require(std::strlen(buf) == std::size_t(n), "no truncation");
        Require(std::string(buf).rfind("band_mob=4294967295") == std::size_t(n) - std::strlen("band_mob=4294967295"), "the last field is whole");
    }

    // 5) A typical line: tag first, field order, values as given.
    {
        Fields f;
        f.bot = 4711;
        f.name = "Ambermead";
        f.epoch = 1733350000ull;
        f.level = 17;
        f.xpPct = 42;
        f.cohort = 'B';
        f.map = 0;
        f.zone = 44;
        f.area = 69;
        f.x = -9400.5f;
        f.y = -2000.4f;
        f.z = 60.0f;
        f.src = KillerSrc::Add;
        f.killerEntry = 547;
        f.killerLow = 90123;
        f.killerLevel = 19;
        f.killerRank = 1;
        f.killerElite = EliteRank(1);
        f.killerAlive = true;
        f.killerHpPct = 87;
        f.attackers = 2;
        f.addsMaxLevel = 19;
        f.addsElite = 1;
        f.travelPurpose = 2;
        f.travelQuest = 20;
        f.travelEntry = 547;
        f.travelStatus = 3;
        f.planHas = true;
        f.planKind = "quest_objective";
        f.planQuest = 20;
        f.planDest = 77;
        f.planZone = 44;
        f.planAgeS = 300;
        f.planTier = TierText(1);
        f.mode = "QUEST";
        f.questId = 20;
        f.questLevel = 21;
        f.questMin = 15;
        f.questDelta = QuestDelta(21, 17);
        f.bandMin = 15;
        f.bandMax = 19;
        f.bandZone = 44;
        f.bandMob = 18;
        char buf[LineMax];
        int const n = Format(f, buf, sizeof(buf));
        std::string const line(buf, n > 0 ? std::size_t(n) : 0);
        Require(line.rfind("[DeathContext] bot=4711 name=Ambermead epoch=1733350000 level=17 xp_pct=42 cohort=B map=0 zone=44 area=69 "
            "x=-9400.5 y=-2000.4 z=60.0 killer_src=add killer_entry=547 ", 0) == 0, "head of the line");
        Require(line.find(" killer_rank=1 killer_elite=1 killer_alive=1 killer_hp_pct=87 attackers=2 adds_max_level=19 adds_elite=1 ") !=
            std::string::npos, "killer fields");
        Require(line.find(" plan_has=1 plan_kind=quest_objective plan_quest=20 plan_dest=77 plan_zone=44 plan_age_s=300 plan_forced=0 "
            "plan_tier=A mode=QUEST ") != std::string::npos, "plan fields");
        Require(line.find(" quest_id=20 quest_level=21 quest_min=15 quest_delta=4 band_min=15 band_max=19 band_zone=44 band_mob=18") !=
            std::string::npos && line.back() == '8', "quest and band fields last");
        Fields empty;
        empty.name = nullptr;
        empty.planKind = nullptr;
        empty.planTier = nullptr;
        empty.mode = nullptr;
        Require(Format(empty, buf, sizeof(buf)) > 0 && std::string(buf).find(" name= epoch=0 ") != std::string::npos &&
            std::string(buf).find(" plan_kind=- ") != std::string::npos && std::string(buf).find(" mode=- ") != std::string::npos,
            "null strings print as empty / -");
    }

    std::cout << "death_context_policy_tests passed\n";
    return 0;
}
