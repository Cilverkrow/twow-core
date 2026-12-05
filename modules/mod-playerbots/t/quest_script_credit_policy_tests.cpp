// AiPlayerbot.QuestScriptCredit (bug fix, default 0): the table lookup, the key, the caps, the re-assert bound (OB-10 d-1) and the
// line formats (QuestScriptCreditPolicy.h). Hand-rolled Require(), std::exit(1) on failure, no gtest, no game library.
#include "QuestScriptCreditPolicy.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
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
}

// The lookup is constexpr (OB-10 condition 4: no allocation in the trigger's entry test).
static_assert(ai::quest_script_credit::RowForGo(2010700u)->quest == 40003u, "constexpr lookup of the 40003 GO");
static_assert(ai::quest_script_credit::RowForGo(190767u) == nullptr, "190767 is not a table GO");
static_assert(ai::quest_script_credit::RowForDestinationEntry(-2010700)->go == 2010700u, "negative destination entry");
static_assert(ai::quest_script_credit::KeyOn(1u) && !ai::quest_script_credit::KeyOn(0u), "key 0/1");

int main()
{
    using namespace ai::quest_script_credit;

    // 1) Table and lookup.
    {
        Row const* row = RowForGo(2010700u);
        Require(row && row->quest == 40003u && row->objective == 0u && row->helper == 60301u && row->go == 2010700u, "row 40003");
        Require(RowForGo(0u) == nullptr && RowForGo(60301u) == nullptr && RowForGo(2010701u) == nullptr, "no other GO");
        Require(RowForDestinationEntry(-2010700) == row, "GO destination entry");
        Require(RowForDestinationEntry(2010700) == nullptr, "a creature entry of the same number is no table GO");
        Require(RowForDestinationEntry(0) == nullptr, "entry 0");
        Require(RowForDestinationEntry(std::numeric_limits<std::int32_t>::min()) == nullptr, "INT32_MIN, no overflow");
        Require(sizeof(kTable) / sizeof(kTable[0]) == 1u, "one row (D4: GO use only)");
    }

    // 2) Key: only 1 is on (fail closed).
    {
        Require(KeyOn(1u), "1 on");
        Require(!KeyOn(0u) && !KeyOn(2u) && !KeyOn(3u) && !KeyOn(0xFFFFFFFFu), "everything else off");
    }

    // 3) Objective flag (the generic loop's 1 << (objective + 1) = QuestObjective1 for slot 0), qualifiers.
    {
        Row const& row = *RowForGo(2010700u);
        Require(ObjectiveFlag(row) == 2u, "objective 0 -> bit 1");
        Row const r3{1u, 3u, 2u, 3u};
        Require(ObjectiveFlag(r3) == 16u, "objective 3 -> bit 4");
        Require(NeedQualifier(row) == "40003,0", "need qualifier");
        Require(UsesQualifier(row) == "qsc uses 40003", "use counter qualifier");
        Require(kMaxUses == 2u && kMaxReasserts == 5u && kReassertGapMs == 10000u && kSearchYards == 20.0f, "OB-10 bounds");
    }

    // 4) Boot check: every skip reason, in order; ok only with all templates and the helper in the objective slot.
    {
        Row const& row = *RowForGo(2010700u);
        Require(BootSkipReason(true, 60301, true, true, row) == nullptr, "ok");
        Require(std::string(BootSkipReason(false, 60301, true, true, row)) == "quest_missing", "quest missing");
        Require(std::string(BootSkipReason(true, 0, true, true, row)) == "objective_mismatch", "objective empty");
        Require(std::string(BootSkipReason(true, -60301, true, true, row)) == "objective_mismatch", "objective is a GO");
        Require(std::string(BootSkipReason(true, 60302, true, true, row)) == "objective_mismatch", "other helper");
        Require(std::string(BootSkipReason(true, 60301, false, true, row)) == "helper_missing", "helper missing");
        Require(std::string(BootSkipReason(true, 60301, true, false, row)) == "go_missing", "GO missing");
        Row const bad{40003u, 4u, 60301u, 2010700u};
        Require(std::string(BootSkipReason(true, 60301, true, true, bad)) == "objective_mismatch", "slot out of range");
        Require(FormatBootLine(row, nullptr) == "[QuestScriptCredit] boot quest=40003 obj=0 helper=60301 go=2010700 result=ok", "boot ok");
        Require(FormatBootLine(row, "go_missing") ==
            "[QuestScriptCredit] boot quest=40003 obj=0 helper=60301 go=2010700 result=skip:go_missing", "boot skip");
    }

    // 5) Re-assert bound (OB-10 d-1): one per 10 s, five per phase, then one Cap and Capped for the rest of the phase.
    {
        ReassertState s;
        Require(NextReassert(s, 1000u) == Reassert::Set && s.count == 1u, "first re-assert at once");
        Require(NextReassert(s, 1000u + 9999u) == Reassert::Wait && s.count == 1u, "within 10 s: wait");
        Require(NextReassert(s, 11000u) == Reassert::Set && s.count == 2u, "after 10 s");
        Require(NextReassert(s, 21000u) == Reassert::Set, "3");
        Require(NextReassert(s, 31000u) == Reassert::Set, "4");
        Require(NextReassert(s, 41000u) == Reassert::Set && s.count == 5u, "5");
        Require(NextReassert(s, 51000u) == Reassert::Cap && s.capped, "cap after five");
        Require(NextReassert(s, 61000u) == Reassert::Capped && NextReassert(s, 999999u) == Reassert::Capped, "capped stays");
        Require(s.count == 5u, "no count after the cap");
        ReassertState w;
        Require(NextReassert(w, 0xFFFFF000u) == Reassert::Set, "near the wrap");
        Require(NextReassert(w, 0x00001000u) == Reassert::Wait, "wrap: 8192 ms later is still within 10 s");
        Require(NextReassert(w, 0x00001000u + 2000u) == Reassert::Set, "wrap: 10192 ms later");
        ReassertState fresh;   // a new WORK phase resets the bound (TravelTarget: arrival)
        Require(fresh.count == 0u && !fresh.capped && NextReassert(fresh, 5u) == Reassert::Set, "new phase");
    }

    // 6) Use line: credit by count or by status COMPLETE (1); no_effect otherwise.
    {
        UseFacts f;
        f.guid = 1234u; f.level = 10u; f.quest = 40003u; f.objective = 0u; f.go = 2010700u; f.goGuid = 4010537u; f.dist = 3.3f;
        f.coreRange = true; f.goState = 0u; f.uses = 1u; f.reasserts = 2u; f.statusBefore = 3u; f.countBefore = 0u; f.countAfter = 1u;
        f.statusAfter = 1u;
        Require(Credited(f), "count up = credit");
        Require(FormatUseLine(f) ==
            "[QuestScriptCredit] bot=1234 level=10 quest=40003 obj=0 go=2010700 guid=4010537 dist=3.3 core_range=1 go_state=0 uses=1 "
            "reasserts=2 status_before=3 count_before=0 count_after=1 status_after=1 result=credit", "use line credit");
        f.countAfter = 0u; f.statusAfter = 3u; f.coreRange = false;
        Require(!Credited(f), "no change = no_effect");
        Require(FormatUseLine(f).find(" core_range=0 ") != std::string::npos && FormatUseLine(f).find("result=no_effect") != std::string::npos,
            "use line no_effect");
        f.statusBefore = 3u; f.statusAfter = 1u; f.countAfter = 0u;
        Require(Credited(f), "status to COMPLETE = credit");
        f.statusBefore = 1u; f.statusAfter = 1u;
        Require(!Credited(f), "already complete, no change = no_effect");
        Require(FormatCapLine(1234u, 10u, *RowForGo(2010700u), 5u, 1u) ==
            "[QuestScriptCredit] bot=1234 level=10 quest=40003 go=2010700 event=reassert_cap reasserts=5 uses=1", "cap line");
    }

    std::cout << "quest_script_credit_policy_tests passed\n";
    return 0;
}
