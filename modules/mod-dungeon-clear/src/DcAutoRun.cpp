/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "DcAutoRun.h"

#include <atomic>
#include <cstdint>
#include <ctime>
#include <string>

#include "Group.h"
#include "Map.h"
#include "Player.h"

#include "Playerbots.h"
#include "PlayerbotAI.h"
#include "playerbot/DungeonRunBridge.h"

#include "DcStrategyGate.h"
#include "TestRun/DcTestDungeonRegistry.h"
#include "Ai/Dungeon/DungeonClear/Util/DcLeaderSignal.h"
#include "Ai/Dungeon/DungeonClear/Util/DcRun.h"

namespace
{
    std::atomic<bool> g_enabled{ false };

    char const* const kNonCombat = "dungeon clear";
    char const* const kCombat = "dungeon clear combat";

    template <typename F>
    void ForMembers(Player* bot, F&& f)
    {
        if (Group* group = bot ? bot->GetGroup() : nullptr)
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* member = ref->getSource())
                    f(member);
    }

    ai::dungeon_run::Start StartHook(Player* any, std::string* why)
    {
        using ai::dungeon_run::Start;
        auto refuse = [why](Start s, char const* text) { if (why) *why = text; return s; };
        if (!g_enabled.load())
            return refuse(Start::Off, "DungeonClear.AutoRun = 0");
        if (!any || !DcAutoRun::BotOnlyGroup(any))
            return refuse(Start::Off, "not a bot-only group");

        // every member on the same dungeon map, none mid-teleport (the manager asks again on its next pass)
        Map* map = any->FindMap();
        if (!map || !map->IsDungeon() || any->IsBeingTeleported())
            return refuse(Start::Pending, "not in the dungeon yet");
        bool together = true;
        ForMembers(any, [&](Player* m) { together = together && !m->IsBeingTeleported() && m->FindMap() == map; });
        if (!together)
            return refuse(Start::Pending, "members still zoning");

        Player* leader = DcLeaderSignal::FindLeaderTank(any);
        PlayerbotAI* leaderAI = leader ? GET_PLAYERBOT_AI(leader) : nullptr;
        if (!leaderAI)
            return refuse(Start::Refused, "no living tank bot to lead");
        if (DcRun::Of(leaderAI).enabled)
            return Start::Running;

        // the strategies first, on the members' own map threads (gate); `dc on` below then writes values only
        bool installed = true;
        ForMembers(any, [&](Player* m) {
            DcStrategyGate::RequestAutoRun(m->GetObjectGuid());
            PlayerbotAI* ai = GET_PLAYERBOT_AI(m);
            installed = installed && ai && ai->HasStrategy(kNonCombat, BOT_STATE_NON_COMBAT) &&
                        ai->HasStrategy(kCombat, BOT_STATE_COMBAT);
        });
        if (!installed)
            return refuse(Start::Pending, "DC strategies being installed");

        leaderAI->DoSpecificAction("dc on", Event(DcAutoRun::Source, "", nullptr), true);
        if (DcRun::Of(leaderAI).enabled)
            return Start::Running;
        return refuse(Start::Refused, "dc on did not take (see 'DC command refused' in the log)");
    }

    // twow-repo#751 follow-up (OB-10 + CLI-GRP 05.12.2026): the highest boss level per dungeon map, from OB-50's
    // bosstop-751.tsv (sha 33b055c0, DB pin 3b f4d0ef98, routes b70bc1a4). Maps without a row report bossTop = 0 (unknown).
    struct BossTop
    {
        std::uint32_t mapId;
        std::uint32_t level;
    };
    constexpr BossTop kBossTop[] = {
        { 389, 16 }, { 822, 16 }, { 43, 23 }, { 36, 21 }, { 33, 26 }, { 34, 28 },
        { 48, 28 }, { 47, 33 }, { 90, 34 }, { 820, 26 }, { 816, 32 },
    };

    // Pure data from the registry and the table above; no game state, any thread. Wing maps: the row with the lowest level.
    bool RunInfoHook(std::uint32_t mapId, ai::dungeon_run::RunInfo* out)
    {
        if (!out)
            return false;
        DcTestDungeonRegistry::Row const* best = nullptr;
        for (DcTestDungeonRegistry::Row const& row : DcTestDungeonRegistry::All())
            if (row.mapId == mapId && (!best || row.recommendedLevel < best->recommendedLevel))
                best = &row;
        if (!best)
            return false;
        out->runLevel = best->recommendedLevel;
        out->bossTop = 0;
        for (BossTop const& b : kBossTop)
            if (b.mapId == mapId)
                out->bossTop = b.level;
        out->entryMap = best->mapId;
        out->x = best->x;
        out->y = best->y;
        out->z = best->z;
        out->o = best->o;
        return true;
    }

    void StopHook(Player* any, char const* why)
    {
        if (!g_enabled.load() || !any)
            return;
        if (Player* leader = DcLeaderSignal::FindLeaderTank(any))
            if (PlayerbotAI* leaderAI = GET_PLAYERBOT_AI(leader))
                if (DcRun::Of(leaderAI).enabled)
                    leaderAI->DoSpecificAction("dc off", Event(DcAutoRun::Source, why ? why : "", nullptr), true);
        ForMembers(any, [](Player* m) { DcStrategyGate::ClearAutoRun(m->GetObjectGuid()); });
    }
}

namespace DcAutoRun
{
    void SetEnabled(bool on)
    {
        g_enabled.store(on);
        ai::dungeon_run::Hooks& hooks = ai::dungeon_run::Registered();
        hooks.start = on ? &StartHook : nullptr;
        hooks.stop = on ? &StopHook : nullptr;
        hooks.runInfo = on ? &RunInfoHook : nullptr;   // twow-repo#751 follow-up: run level, bossTop, entry for part A
    }

    bool Enabled() { return g_enabled.load(); }

    bool HooksRegistered()
    {
        ai::dungeon_run::Hooks const& hooks = ai::dungeon_run::Registered();
        return hooks.start != nullptr && hooks.stop != nullptr && hooks.runInfo != nullptr;
    }

    bool BotOnlyGroup(Player* bot)
    {
        if (!bot || !bot->GetGroup())
            return false;
        bool botsOnly = true;
        ForMembers(bot, [&](Player* m) {
            PlayerbotAI* ai = GET_PLAYERBOT_AI(m);
            botsOnly = botsOnly && ai && !ai->IsRealPlayer();
        });
        return botsOnly;
    }

    void OnRunEnded(PlayerbotAI* leaderAI, Player* leader, char const* reason)
    {
        if (!g_enabled.load() || !leaderAI || !leader || !BotOnlyGroup(leader))
            return;
        ai::dungeon_run::Mailbox().Note(leader->GetGUIDLow(), reason ? reason : "", uint32(time(nullptr)));
        ForMembers(leader, [](Player* m) { DcStrategyGate::ClearAutoRun(m->GetObjectGuid()); });
    }
}
