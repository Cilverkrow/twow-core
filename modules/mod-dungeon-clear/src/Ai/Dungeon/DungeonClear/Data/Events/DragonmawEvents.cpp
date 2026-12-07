/*
 * Copyright (C) 2016+ AzerothCore <www.azerothcore.org>, released under GNU AGPL v3 license, you may redistribute it
 * and/or modify it under version 3 of the License, or (at your option), any later version.
 */

#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonEventTables.h"
#include "Ai/Dungeon/DungeonClear/Data/Events/DungeonRosterBuilders.h"

#include <cmath>

#include "Creature.h"
#include "Player.h"

#include "Ai/Dungeon/DungeonClear/Util/DcTargeting.h"

namespace
{
    bool DmSearistraszEnchanters(Player* bot, AiObjectContext* context);

    constexpr uint32 DM_MAP = 816;
    constexpr uint32 DM_SEARISTRASZ = 62072;
    constexpr uint32 DM_ENCHANTER = 62453;

    // twow-repo#752 step 4 (OB-50 spawns-752-s4.tsv sha 8a92316e, DB pin 3b): Searistrasz carries Enchanting Flames
    // (52249, ~-95 % damage taken) until all six Dragonmaw Enchanters are dead (instance_dragonmaw_retreat
    // OnCreatureDeath, MAX_DRAGONMAW_ENCHANTERS 6). They stand still (movement 0, no pool/group/linking) on a ring
    // around (-5981, -4289), 42-159 yd from Searistrasz, who patrols x ~ -5981, y -4191..-4235.
    struct DmSpot
    {
        float x, y, z;
    };
    // Visit order keeps the walk off Searistrasz's patrol line: the west side first (796, 797), back south past the
    // ring centre (>= 54 yd from the patrol's south end) to 795, then the east side (800, 799, 798). 799 is ~100 yd off
    // every route (OB-50) and sits late, so an unreachable 799 costs only the tail of the event.
    constexpr DmSpot DM_ENCHANTER_SPOTS[] = {
        { -6087.11f, -4289.63f, 324.43f },  // guid 2588796
        { -6021.87f, -4217.88f, 323.96f },  // guid 2588797
        { -6021.28f, -4361.11f, 323.96f },  // guid 2588795 (108 yd from the Lower Reserve Gate)
        { -5939.85f, -4360.82f, 323.96f },  // guid 2588800
        { -5874.59f, -4288.79f, 324.43f },  // guid 2588799
        { -5940.86f, -4217.44f, 323.96f },  // guid 2588798
    };

    // The farthest enchanter is 159 yd from Searistrasz; the event is due once the party is that close.
    constexpr float DM_SEARISTRASZ_DUE = 170.0f;
    // Same floor only (OB-10 n2): the lower cave (z 72-221) lies under parts of the ring in 2D.
    constexpr float DM_SEARISTRASZ_ZBAND = 30.0f;
    constexpr float DM_ENCHANTER_ARRIVE = 10.0f;
    constexpr float DM_ENCHANTER_SCAN = 30.0f;
    constexpr uint32 DM_ENCHANTER_WALK_TIMEOUT = 60000;
    constexpr uint32 DM_ENCHANTER_FIGHT_TIMEOUT = 120000;
}

// --- Dragonmaw Retreat (map 816) — the LEDGE down to the lower cave ---
//
// Turtle custom dungeon. Every boss past Gowlfang lives in a cave system that
// hangs ~150yd BELOW the entrance level, and the only way in is over a ledge:
// the walk down ends on a lip at z~221 and the next floor starts at z~214, a
// few yards across open air. Recast bakes no off-mesh link there, so stock
// boss-nav calls Web Master Torkon (62067, z 72.6) unreachable and the clear
// stalls with the party strung out along the descent.
//
// Measured 2026-08-31, ten parties over an afternoon: every run ended at 2 of
// 11 bosses (Bogpaw + Gowlfang, which stand 3.7yd apart at the top), nobody
// ever below z 240, and the followers spread over 80 vertical yards while the
// tank waited on a spread gate they could not close. Four separate follower
// mechanisms were measured and none was the cause - the dungeon simply had no
// event file, alone among the 29 that have one.
//
// Same shape as the Serpentis drop in WailingCavernsEvents.cpp, and for the
// same reasons:
//
//   ANCHORED   - an OBJECTIVE anchor sits on the LIP, which is approach-side
//                mesh and therefore reachable. Boss-nav drives the tank there
//                like to any boss; the event then jumps the one off-mesh leg.
//
//   PERSISTENT - the drop is ONE-WAY. A non-persistent anchored event rewinds
//                to step 0 after any >1s Drive gap (landing among trash is
//                enough), and that rewind would re-run MoveTo(lip) and walk the
//                bot back toward a lip it can no longer reach from below.
//
//   TWO STEPS  - settle exactly on the lip first (the objective's arrive radius
//                can leave the tank several yards off, and the leap is only
//                11.6yd across), then jump. The Jump step is idempotent: it is
//                done once the bot is within radius of the landing.
//
// Coordinates are from in-game observation (a GM stood at the ledge and read
// them off): 11.6yd across, 7.4yd down. That is comfortably inside what a
// run-speed MoveJump covers - Wailing Caverns' proven leap is 9.4 across and
// 5.6 down - and far short of the 148yd fall a straight drop from this lip
// would be.
//
// NOT verified yet: whether the FOLLOWERS make the leap. There is no jump
// handling anywhere in DcFollowerActions - the followers ride breadcrumb
// splines - so they presumably arrive by running off the lip and taking the
// 7.4yd fall, which is what they must already do at Wailing Caverns. If they
// strand on the near side instead, this is the spot for a TeleportParty step
// (see DungeonEventRegistry.h), which exists for exactly a one-way drop whose
// two sides are disconnected mesh islands.

void RegisterDragonmawEvents(std::vector<DungeonEvent>& out)
{
    // The lip the party leaps FROM (end of the walked descent, approach-side
    // mesh, where the objective anchor sits) and the shelf it lands ON, from
    // which stairs carry on down to Torkon.
    constexpr float DM_LIP_X  = -6192.31f;
    constexpr float DM_LIP_Y  = -3954.77f;
    constexpr float DM_LIP_Z  =   220.96f;
    constexpr float DM_LAND_X = -6193.41f;
    constexpr float DM_LAND_Y = -3966.28f;
    constexpr float DM_LAND_Z =   213.55f;

    out.push_back(
        EventBuilder(816, 1, "Drop into the lower cave")
            .Anchored(/*orderIndex*/ 2)
            .Persistent()
            // 1. Settle on the lip. Radius 3, not the objective's 6: at 6 the
            //    tank can stand far enough off-line that an 11.6yd leap misses.
            .MoveTo(DM_LIP_X, DM_LIP_Y, DM_LIP_Z, /*radius*/ 3.0f)
            // 2. Leap the gap onto the shelf. Done once landed; stock nav then
            //    walks the stairs down to Torkon.
            .Jump(DM_LAND_X, DM_LAND_Y, DM_LAND_Z, /*radius*/ 5.0f)
            .Build());

    // twow-repo#752 step 4: the six Dragonmaw Enchanters before Searistrasz. Each spot: walk there, then fight until
    // no enchanter is left within 30 yd (an already dead one makes the step Done at once). Optional: a timeout skips
    // the rest instead of stalling a bot-only run for a human; the boss then still carries the flames.
    EventBuilder searistrasz(DM_MAP, 2, "Dragonmaw Enchanters (Searistrasz' Enchanting Flames)");
    searistrasz.Conditional(&DmSearistraszEnchanters).Persistent().Optional().PanelBeforeBoss(DM_SEARISTRASZ);
    for (DmSpot const& s : DM_ENCHANTER_SPOTS)
    {
        searistrasz.MoveTo(s.x, s.y, s.z, DM_ENCHANTER_ARRIVE).Timeout(DM_ENCHANTER_WALK_TIMEOUT);
        searistrasz.KillCreatureEngage(DM_ENCHANTER, /*count*/ 1, DM_ENCHANTER_SCAN).Timeout(DM_ENCHANTER_FIGHT_TIMEOUT);
    }
    out.push_back(searistrasz.Build());
}

namespace
{
    // DUE while Searistrasz is alive, within DM_SEARISTRASZ_DUE (2D) on his floor (z band), and at least one enchanter still lives.
    bool DmSearistraszEnchanters(Player* bot, AiObjectContext* /*context*/)
    {
        Creature* boss = DcTargeting::FindLiveCreatureOnMap(bot, DM_SEARISTRASZ);
        if (!boss || bot->GetDistance2d(boss) > DM_SEARISTRASZ_DUE ||
            std::fabs(bot->GetPositionZ() - boss->GetPositionZ()) > DM_SEARISTRASZ_ZBAND)
            return false;
        return DcTargeting::FindLiveCreatureOnMap(bot, DM_ENCHANTER) != nullptr;
    }
}

void RegisterDragonmawRoster(std::vector<BossRosterPatch>& t)
{
    using namespace DcRoster;

    // The boss ORDER for this map is data, not code: it lives in
    // data/dc_roster.txt as `order 816 <entry> <n>` lines, walked and dictated
    // by the server owner (Bogpaw 1, Gowlfang 2, Torkon 3, Broodmother 4, ...).
    // This patch adds only the travel OBJECTIVE, keyed into that same 1..11
    // scale via orderOverride so the two orderings stay in one system.
    //
    // Key 2, shared with Torkon. NOTE THE OFF-BY-ONE, it cost a build: the
    // roster FILE counts from 1 (`order 816 62067 3` for Torkon) while the
    // internal sort keys count from 0, so Torkon lands on key 2, not 3. Keyed
    // to 3 the objective sorted onto the Broodmother's slot - BEHIND the ledge -
    // and the party walked at an unreachable Torkon instead. The roster dump in
    // DungeonBossesValue prints the resolved keys; read it, do not count them.
    //
    // At an equal key an Objective sorts BEFORE a Boss (BossRosterRegistry's
    // tie-break), so the party is driven to the lip, drops, and only then goes
    // looking for Torkon - who is on the far side and unreachable until it has.
    BossRosterPatch p;
    p.mapId = 816;
    p.add = {
        MakeObjective(OBJ(1), /*encounterIndex*/ 2, 816,
                      "Drop into the lower cave",
                      -6192.31f, -3954.77f, 220.96f, /*arriveRadius*/ 6.0f,
                      /*gateEntry*/ 0, /*hook*/ 0, /*eventId*/ 1,
                      /*orderOverride*/ 2),
    };
    t.push_back(std::move(p));
}
