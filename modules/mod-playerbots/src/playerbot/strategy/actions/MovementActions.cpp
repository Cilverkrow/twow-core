
#include "playerbot/playerbot.h"
#include "playerbot/PerformanceMonitor.h"
#include "MovementActions.h"
#include "Movement/MotionMaster.h"
#include "Movement/MovementGenerator.h"
#include "playerbot/FleeManager.h"
#include "playerbot/LootObjectStack.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/values/PositionValue.h"
#include "playerbot/strategy/values/Stances.h"
#include "Movement/TargetedMovementGenerator.h"
#include "playerbot/TravelMgr.h"
#include "Transports/Transport.h"
#ifdef MANGOSBOT_TWO
#include "Entities/Vehicle.h"
#endif
#include "playerbot/strategy/generic/CombatStrategy.h"
#include "playerbot/FarFollowPolicy.h"
#include "playerbot/FarMovePolicy.h"
#include "playerbot/LevelGuardPolicy.h"   // twow-repo#601 cand4 lever (ii): the guard counts in the [FarMove] line
#include "playerbot/PathFailPolicy.h"
#include "playerbot/IslandGuard.h"   // twow-repo#575 A3 step 4 M-c: Path.IslandGuard arrival snap / step-off
#include "playerbot/StartZonePolicy.h"
#include "playerbot/DangerMapConfig.h"
#include "playerbot/CohortPolicy.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "playerbot/ShortcutPolicy.h"   // twow-repo#595 P4 S0: [Shortcut] counters
#include "playerbot/BotUpdateTrace.h"   // twow-repo#541 (L0): NowUs/SinceUs for the path sub-phase trace
#include "playerbot/strategy/triggers/ProfessionUseTriggers.h"   // twow-repo#703 item 3: IsRosterBotOnItsOwn (Loot.MoveGiveUp)
#include "playerbot/PathReusePolicy.h"   // twow-repo#541 (L1): Perf.PartialPathReuse
#include "playerbot/RouteTimePolicy.h"   // twow-repo#592 (PATH-02): Perf.RouteTimeTrace
#include "playerbot/TransportEdgePolicy.h"   // twow-repo#342 (S1): Path.TransportEdgeTrace
#include "playerbot/TransportSameMapPolicy.h"   // twow-repo#575 H4: Path.TransportSameMapGuard
#include "playerbot/TransportBoardPolicy.h"   // twow-repo#342 (S3b-0): Path.TransportDeckProbe / TransportWaitTimeoutMin
#include "playerbot/MeleeFleeBreakPolicy.h"   // twow-repo#602 (MFB-W): the break's flee dispatch record
#include "playerbot/FleeAwayPolicy.h"   // twow-repo#602 (c): Rotation.FleeAway
#include "playerbot/TeleportCastWait.h"   // twow-repo#333 finding 4: hearthstone / teleport cast wait
#include "Maps/MapManager.h"   // twow-repo#601 cand4-B (RosterFarMove.ArriveSafe): the arrival point's continent region
#include "Maps/GridNotifiers.h"
#include "Maps/GridNotifiersImpl.h"
#include "Maps/CellImpl.h"

using namespace ai;

namespace
{
// A3 R9 / R2 wiring pair R9-2 (twow-repo#575, DESIGN-R9-2 D6/D12; AiPlayerbot.Replan / Replan.Shadow, default 0): the label of a
// teleport whose return line is pinned by other contracts (shortcut S0, far-move ArriveSafe). Declared above that line; when the
// scope ends it sets the far-move source or the hop mark only if Player::IsBeingTeleported() went from false to true, i.e. the
// teleport started (TeleportTo sets the near flag, or the far flag / the pending far teleport, before it returns true).
class RelocSiteMark
{
public:
    RelocSiteMark(PlayerbotAI* ai, Player* bot, bool hop, ai::replan::RelocSource source)
        : ai_(ai), bot_(bot), hop_(hop), source_(source), wired_(ai && bot && ai->ReplanWired()),
          was_(wired_ && bot->IsBeingTeleported())
    {
    }
    ~RelocSiteMark()
    {
        if (!wired_ || was_ || !bot_->IsBeingTeleported())
            return;
        if (hop_)
            ai_->MarkRelocHop();
        else
            ai_->SetLastRelocSource(source_);
    }
    RelocSiteMark(RelocSiteMark const&) = delete;
    RelocSiteMark& operator=(RelocSiteMark const&) = delete;

private:
    PlayerbotAI* ai_;
    Player* bot_;
    bool hop_;
    ai::replan::RelocSource source_;
    bool wired_;
    bool was_;
};

// Hotfix 8.36 (twow-repo#544): a real player within visibility of the straight route start -> target
// (same map) sees the bot walk; the few online real players are checked against the segment.
bool FarMoveRouteWatched(WorldPosition const& from, WorldPosition const& to)
{
    float const range = WorldPosition(from).getVisibilityDistance();
    for (auto const& [guid, player] : sRandomPlayerbotMgr.GetPlayers())
    {
        if (!player || !player->IsInWorld() || player->GetMapId() != from.getMapId())
            continue;
        if (far_move::SegmentDistance({ player->GetPositionX(), player->GetPositionY() }, { from.getX(), from.getY() },
                { to.getX(), to.getY() }) <= range)
            return true;
    }
    return false;
}

// Hotfix 8.36: the arrival point backYards before the target, on the navmesh and outside a
// danger-map cell; false = no safe point there.
// twow-repo#575 A3 step 4 M-c (AiPlayerbot.Path.IslandGuard, IslandGuardPolicy.h): ClosestCorrectPoint takes the nearest poly
// with no component check, and offline it put 858 of 907 linkable island starts onto a navmesh micro-island. With the switch
// on for the bot, a point on an island moves to the nearest main ground (SnapXY / IslandSnapDz); none there = no arrival point
// (the caller tries ArriveAltYards, then walks). islandCheck (optional) receives what the check did.
bool FarMoveArrivalPoint(Player* bot, WorldPosition const& from, WorldPosition const& to, float backYards, WorldPosition& out,
    ai::island::ArrivalCheck* islandCheck = nullptr)
{
    far_move::Point2 const p = far_move::ArrivalPoint({ from.getX(), from.getY() }, { to.getX(), to.getY() }, backYards);
    WorldPosition point(to.getMapId(), p.x, p.y, to.getZ(), 0.0f);
    if (!point.ClosestCorrectPoint(20.0f, 50.0f, bot->GetInstanceId()))
        return false;

    if (ai::cohort::Applies(sPlayerbotAIConfig.pathIslandGuard, bot->GetGUIDLow()))
    {
        float x = point.getX(), y = point.getY(), z = point.getZ();
        ai::island::ArrivalCheck const check = ai::island::CheckArrival(point.getMapId(), x, y, z, sPlayerbotAIConfig.pathIslandMaxPolys,
            sPlayerbotAIConfig.pathIslandSnapDz);
        if (islandCheck)
            *islandCheck = check;
        if (check.snap == ai::island::ArrivalSnap::IslandNoMain)
            return false;
        if (check.snap == ai::island::ArrivalSnap::IslandToMain)
            point = WorldPosition(point.getMapId(), x, y, z, 0.0f);
    }

    // twow-repo#575 A3 step 4 S4-4 (AiPlayerbot.Danger.Memory): DangerAt at the arrival point itself - own deaths and the shared
    // cells there by the real killer. The legacy query below asks from == to, and Query skips the start cell and its neighbours,
    // so it never saw anything (design F4); it stays for every other bot.
    PlayerbotAI* const pointAi = GetBotAI(bot);
    if (pointAi && ai::cohort::Applies(sPlayerbotAIConfig.dangerMemory, bot->GetGUIDLow()) && !pointAi->HasRealPlayerMaster())
    {
        if (pointAi->DangerAt(point.getMapId(), point.getX(), point.getY(), ai::danger_memory::Query::Arrive) == ai::danger_memory::Level::Avoid)
            return false;
    }
    else if (sPlayerbotAIConfig.dangerMapEnabled)
    {
        // re-deaths at camps (DangerMap.CountAddDeaths): the add-death rule only for bots the switch applies to
        danger_map::Params const params = danger_map::ConfigParams(ai::cohort::Applies(sPlayerbotAIConfig.dangerMapCountAddDeaths, bot->GetGUIDLow()));
        if (danger_map::Instance().Query(point.getMapId(), point.getX(), point.getY(), point.getX(), point.getY(), bot->GetLevel(),
                uint32(time(nullptr)), params).cells)
            return false;
    }

    out = point;
    return true;
}

// twow-repo#601 cand4-B (AiPlayerbot.RosterFarMove.ArriveSafe, FarMovePolicy.h): the creatures around point that would attack the
// bot there at once - the core's proximity aggro (AggressorAI / CreatureEventAI MoveInLineOfSight) without the LOS test.
class ArriveThreatCheck
{
public:
    ArriveThreatCheck(Player* bot, WorldPosition const& point) : bot(bot), point(point) {}

    bool operator()(Creature* creature)
    {
        if (!creature->IsAlive() || creature->IsNeutralToAll() || creature->GetVictim() || !creature->CanInitiateAttack() ||
            !creature->IsHostileTo(bot))
            return false;
        float const dx = creature->GetPositionX() - point.getX();
        float const dy = creature->GetPositionY() - point.getY();
        float const dz = far_move::AggroDz(creature->GetPositionZ() - point.getZ(),
            creature->GetObjectBoundingRadius() + bot->GetObjectBoundingRadius());
        return far_move::Threatens(std::sqrt(dx * dx + dy * dy), creature->GetAttackDistance(bot), dz, creature->CanFly());
    }

private:
    Player* bot;
    WorldPosition const& point;
};

// The creatures that would attack the bot at point, -1 when the point's grid is not loaded in the bot's map (no creature to see
// there yet) or the point lies in another continent region (Continents.Instanciate: each region is its own Map, updated by
// another thread, whose camp creatures a border grid of the bot's map does not hold - a false "free").
int32 ArriveThreats(Player* bot, WorldPosition const& point)
{
    Map* const map = bot->GetMap();
    if (!map || point.getMapId() != bot->GetMapId() || !map->IsLoaded(point.getX(), point.getY()))
        return -1;
    if (sMapMgr.GetContinentInstanceId(point.getMapId(), point.getX(), point.getY()) != map->GetInstanceId())
        return -1;
    std::list<Creature*> threats;
    ArriveThreatCheck check(bot, point);
    MaNGOS::CreatureListSearcher<ArriveThreatCheck> searcher(threats, check);
    Cell::VisitGridObjects(point.getX(), point.getY(), map, searcher, far_move::ArriveSafeSearchYards);
    return int32(threats.size());
}

// The arrival right before the teleport: arrive (chosen at the start of the far move, up to 240 s ago) and up to
// ArriveSafeSteps points ArriveSafeStepYards further back each (navmesh, danger map, grid loaded, same region) - the first one
// where no creature would attack the bot at once, else the one with the fewest threats (the farthest of equal ones). arrive
// itself when it cannot be checked (unchecked). The steps stop at the route start (a point there is no arrival). walkRest: a point further back was taken - the caller lets the bot walk the rest to this target
// (a point beyond ReactDistance would otherwise start the next far move back into the camp).
WorldPosition SafeFarMoveArrival(Player* bot, WorldPosition const& from, WorldPosition const& to, WorldPosition const& arrive,
    bool& walkRest)
{
    walkRest = false;
    far_move::ArriveSafeCounters& counters = far_move::SharedArriveSafeCounters();
    std::uint64_t const startUs = ai::bot_update::NowUs();
    int32 const first = ArriveThreats(bot, arrive);
    if (first < 0)
    {
        counters.unchecked.fetch_add(1, std::memory_order_relaxed);
        counters.NoteCost(uint32(ai::bot_update::SinceUs(startUs)));
        return arrive;
    }

    far_move::ArriveCandidate candidates[far_move::ArriveSafeSteps + 1];
    WorldPosition points[far_move::ArriveSafeSteps + 1];
    candidates[0].valid = true;
    candidates[0].threats = uint32(first);
    points[0] = arrive;
    // the steps go back from the first point's own distance to the target (ArriveBackYards, or ArriveAltYards after a danger cell)
    float const baseBack = std::sqrt((arrive.getX() - to.getX()) * (arrive.getX() - to.getX()) + (arrive.getY() - to.getY()) * (arrive.getY() - to.getY()));
    float const routeLength = std::sqrt((from.getX() - to.getX()) * (from.getX() - to.getX()) + (from.getY() - to.getY()) * (from.getY() - to.getY()));
    std::uint32_t count = 1;
    if (first)
    {
        for (; count <= far_move::ArriveSafeSteps; ++count)
        {
            float const back = baseBack + far_move::ArriveSafeStepYards * float(count);
            if (back >= routeLength)
                break;
            WorldPosition point;
            if (FarMoveArrivalPoint(bot, from, to, back, point))
            {
                int32 const threats = ArriveThreats(bot, point);
                candidates[count].valid = threats >= 0;
                candidates[count].threats = threats > 0 ? uint32(threats) : 0u;
                points[count] = point;
                if (threats == 0)
                {
                    ++count;
                    break;
                }
            }
        }
    }

    far_move::ArriveChoice const choice = far_move::ChooseArrival(candidates, count);
    counters.checked.fetch_add(1, std::memory_order_relaxed);
    switch (choice.outcome)
    {
        case far_move::ArriveOutcome::Kept: counters.kept.fetch_add(1, std::memory_order_relaxed); break;
        case far_move::ArriveOutcome::Shifted: counters.shifted.fetch_add(1, std::memory_order_relaxed); break;
        default: counters.unsafe.fetch_add(1, std::memory_order_relaxed); break;
    }
    counters.NoteCost(uint32(ai::bot_update::SinceUs(startUs)));
    walkRest = choice.index > 0;
    return points[choice.index];
}

// twow-repo#575 (PATH-01 #1, AiPlayerbot.Path.RouteFailDetail): one line per failed node route search within the minute's
// budget, plus a summary of the previous minute (all failures, logged lines, PATH-01 #3 honest fails).
void LogRouteFail(Player* bot, std::string const& action, WorldPosition const& from, WorldPosition const& to,
    path_fail::RouteFailDetail const& d)
{
    path_fail::Counters& counters = path_fail::SharedCounters();
    uint32 failed = 0, logged = 0, honest = 0;
    if (counters.Roll(uint64(time(nullptr)), failed, logged, honest))
        sLog.outBasic("[RouteFailDetail] summary failed=%u logged=%u honest=%u", failed, logged, honest);
    if (!counters.Take(sPlayerbotAIConfig.pathRouteFailDetailLinesPerMinute))
        return;

    float const dist = from.getMapId() == to.getMapId() ? from.distance(to) : -1.0f;
    // twow-repo#575 (live pin 3s, 04.12.2026): the bot's travel target behind this move (purpose, entry, its distance to the route
    // target), so a failing place can be tied to a quest, NPC or node. Read only for a logged line (the minute's budget).
    std::string destKind = "-";
    int32 destEntry = 0;
    float destDist = -1.0f;
    if (PlayerbotAI* botAi = GetBotAI(bot))
    {
        AiObjectContext* context = botAi->GetAiObjectContext();
        TravelTarget* travelTarget = AI_VALUE(TravelTarget*, "travel target");
        TravelDestination const* dest = travelTarget ? travelTarget->GetDestination() : nullptr;
        if (dest && !dynamic_cast<NullTravelDestination const*>(dest))
        {
            auto const it = TravelDestinationPurposeName.find(dest->GetPurpose());
            destKind = it != TravelDestinationPurposeName.end() ? it->second : "unknown";
            destEntry = dest->GetEntry();
            WorldPosition const* destPos = travelTarget->GetPosition();
            if (destPos && destPos->getMapId() == to.getMapId())
                destDist = destPos->distance(to);
        }
    }
    // twow-repo#592 (PATH-02): switch-gated fields at the end of the line; all switches off = empty, the same line as before.
    // twow-repo#575: the diagnosis appendix (path_fail::FormatDiag) comes last.
    std::string const suffix = route_time::FormatDetail(d.times) + route_precheck::FormatDetail(d.precheck) + (d.earlySkip ? " early_skip=1" : "") +
        path_fail::FormatDiag(d, destKind, destEntry, destDist) + path_fail::FormatHearthField(d);   // twow-repo#575 F4-2: last, empty when off
    sLog.outBasic("[RouteFailDetail] bot=%u level=%u alive=%u action=%s map=%u x=%.1f y=%.1f z=%.1f to_map=%u to_x=%.1f to_y=%.1f to_z=%.1f "
        "dist=%.0f pairs=%u bad_start=%u bad_end=%u start_nodes=%u end_nodes=%u start_node=\"%s\" start_dist=%.0f end_node=\"%s\" "
        "end_dist=%.0f direct_gap=%.1f no_nodes=%u cooldown=%u budget=%u transport=%u%s",
        bot->GetGUIDLow(), uint32(bot->GetLevel()), bot->IsAlive() ? 1u : 0u, action.c_str(), from.getMapId(), from.getX(), from.getY(),
        from.getZ(), to.getMapId(), to.getX(), to.getY(), to.getZ(), dist, d.pairs, d.badStart, d.badEnd, d.startNodes, d.endNodes,
        d.startNode.c_str(), d.startNodeDist, d.endNode.c_str(), d.endNodeDist, d.directGap, d.noNodes ? 1u : 0u,
        d.cooldownSkip ? 1u : 0u, d.budgetStop ? 1u : 0u, d.transportRoute ? 1u : 0u, suffix.c_str());
}

// twow-repo#575 (QFO 41747, AiPlayerbot.Path.PartialNoop): one line per no-op partial move within the minute's budget, plus a
// summary of the previous minute (all no-ops, logged lines).
void LogPartialNoop(Player* bot, std::string const& action, WorldPosition const& from, WorldPosition const& to, WorldPosition const& pathEnd)
{
    path_fail::Counters& counters = path_fail::PartialNoopCounters();
    uint32 noops = 0, logged = 0, unused = 0;
    if (counters.Roll(uint64(time(nullptr)), noops, logged, unused))
        sLog.outBasic("[MoveTo] summary partial_noop=%u logged=%u", noops, logged);
    if (!counters.Take(path_fail::DefaultLinesPerMinute))
        return;

    sLog.outBasic("[MoveTo] state=partial_noop bot=%u level=%u action=%s map=%u x=%.1f y=%.1f z=%.1f to_x=%.1f to_y=%.1f to_z=%.1f "
        "dist=%.1f end_x=%.1f end_y=%.1f end_z=%.1f end_gap=%.1f",
        bot->GetGUIDLow(), uint32(bot->GetLevel()), action.c_str(), from.getMapId(), from.getX(), from.getY(), from.getZ(),
        to.getX(), to.getY(), to.getZ(), from.distance(to), pathEnd.getX(), pathEnd.getY(), pathEnd.getZ(), pathEnd.distance(to));
}

// twow-repo#575 (PATH-01 b, AiPlayerbot.Path.TaxiTrace): summary of the previous minute, once.
void LogTaxiSummary(path_fail::TaxiCounters& counters)
{
    uint32 results[5] = {};
    uint32 waits = 0, logged = 0;
    if (counters.Roll(uint64(time(nullptr)), results, waits, logged))
        sLog.outBasic("[TaxiUse] summary ok=%u no_path=%u no_npc=%u too_far=%u failed=%u transport_waits=%u logged=%u",
            results[0], results[1], results[2], results[3], results[4], waits, logged);
}

// Distance from the bot to the start node of the stored TaxiPath (-1 = other map / unknown node).
float TaxiStartDistance(Player* bot, TaxiPathEntry const* tEntry)
{
    TaxiNodesEntry const* node = tEntry ? sTaxiNodesStore.LookupEntry(tEntry->from) : nullptr;
    if (!node || node->map_id != bot->GetMapId())
        return -1.0f;
    float const dx = node->x - bot->GetPositionX(), dy = node->y - bot->GetPositionY(), dz = node->z - bot->GetPositionZ();
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// twow-repo#575 (PATH-01 b, flight A/B 18.10.2026): why Player::ActivateTaxiPathTo refused a flight at the right start node.
// Its refusals send no reply or only a client packet, so the trace names the first check that holds, in the core's order.
// Read-only; only called for a res=failed line.
char const* TaxiRefusalReason(Player* bot, Creature* npc, TaxiPathEntry const* tEntry)
{
    if (bot->GetSession()->isLogingOut())
        return "logout";
    if (bot->IsInCombat())
        return "combat";
    if (bot->HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_DISABLE_MOVE))
        return "disable_move";
    if (!bot->IsTaxiCheater() && (!bot->m_taxi.IsTaximaskNodeKnown(tEntry->from) || !bot->m_taxi.IsTaximaskNodeKnown(tEntry->to)))
        return "unknown_node";
    if (npc && bot->IsMounted())
        return "mounted";
    if (npc && bot->IsInDisallowedMountForm())
        return "shapeshift";
    if (npc && bot->IsNonMeleeSpellCasted(false))
        return "casting";
    uint32 path = 0, cost = 0;
    sObjectMgr.GetTaxiPath(tEntry->from, tEntry->to, path, cost);
    if (!path)
        return "no_path";
    if (bot->GetMoney() < cost)
        return "money";
    return "other";
}

void LogTaxiUse(Player* bot, uint32 entry, TaxiPathEntry const* tEntry, bool needNpc, bool npcFound, path_fail::TaxiResult result,
    float startDist, char const* reason = nullptr)
{
    path_fail::TaxiCounters& counters = path_fail::SharedTaxiCounters();
    LogTaxiSummary(counters);
    counters.Count(result);
    if (!counters.Take(sPlayerbotAIConfig.pathRouteFailDetailLinesPerMinute))
        return;
    sLog.outBasic("[TaxiUse] bot=%u level=%u team=%s obj=%u from=%u to=%u need_npc=%u npc=%u res=%s map=%u x=%.1f y=%.1f start_dist=%.1f%s%s",
        bot->GetGUIDLow(), uint32(bot->GetLevel()), bot->GetTeam() == ALLIANCE ? "A" : "H", entry, tEntry ? tEntry->from : 0u,
        tEntry ? tEntry->to : 0u, needNpc ? 1u : 0u, npcFound ? 1u : 0u, path_fail::TaxiResultName(result), bot->GetMapId(),
        bot->GetPositionX(), bot->GetPositionY(), startDist, reason ? " reason=" : "", reason ? reason : "");
}

// A dock wait: the path wants a ship / zeppelin of this entry here and it is not boardable now.
void LogTransportWait(Player* bot, uint32 entry, WorldPosition const& dock)
{
    path_fail::TaxiCounters& counters = path_fail::SharedTaxiCounters();
    LogTaxiSummary(counters);
    counters.transportWaits.fetch_add(1, std::memory_order_relaxed);
    if (!counters.Take(sPlayerbotAIConfig.pathRouteFailDetailLinesPerMinute))
        return;
    sLog.outBasic("[TransportWait] bot=%u level=%u team=%s entry=%u map=%u dock_x=%.1f dock_y=%.1f dist=%.1f",
        bot->GetGUIDLow(), uint32(bot->GetLevel()), bot->GetTeam() == ALLIANCE ? "A" : "H", entry, dock.getMapId(), dock.getX(),
        dock.getY(), dock.getMapId() == bot->GetMapId() ? WorldPosition(bot).distance(dock) : -1.0f);
}

// twow-repo#342 (S1, AiPlayerbot.Path.TransportEdgeTrace): everything below runs only with the trace on (callers test it
// first). State in the bot's LastMovement (bot thread), counters relaxed atomics, one line per transition.
transport_edge::State& TransportEdgeState(PlayerbotAI* ai)
{
    return ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get().transportEdge;
}

// One step of the episode: the summary of the previous window first (rolled like LogTaxiSummary), every transition
// counted, the lines within the trace's own budget (dropped ones counted for the summary). at_map / at_x / at_y = the bot
// now, unless the caller recorded the position before the exit (arrive / exit_origin).
void LogTransportEdge(Player* bot, transport_edge::Step const& step, transport_edge::Key const& key, transport_edge::Extra const& extra,
    WorldPosition const* at = nullptr)
{
    if (!step.Any())
        return;
    transport_edge::Counters& counters = transport_edge::SharedCounters();
    transport_edge::Snapshot snapshot;
    if (counters.Roll(uint64(time(nullptr)), snapshot))
        sLog.outBasic("%s", transport_edge::FormatSummary(snapshot).c_str());
    counters.Account(step);
    transport_edge::BotInfo info;
    info.guid = bot->GetGUIDLow();
    info.level = uint32(bot->GetLevel());
    info.team = bot->GetTeam() == ALLIANCE ? 'A' : 'H';
    info.atMap = at ? at->getMapId() : bot->GetMapId();
    info.atX = at ? at->getX() : bot->GetPositionX();
    info.atY = at ? at->getY() : bot->GetPositionY();
    std::string lines[transport_edge::MaxLinesPerStep];
    std::size_t const n = transport_edge::Render(step, info, key, extra, lines);
    for (std::size_t i = 0; i < n; ++i)
        if (counters.Take())
            sLog.outBasic("%s", lines[i].c_str());
}

// The edge of the NODE_TRANSPORT run that starts at path[start], made the state's current key. Aboard: the episode's own
// key (the run ahead starts at the exit side). Otherwise an O(1) check of the two cached runs per tick (handed point, ride
// point, last point, end of the run: RunStill); only when neither matches, a bounded scan of the run (MaxRunScan points)
// and one read of the ride's GO template TaxiPath (DBC, MaxTaxiNodes). No node lookup.
transport_edge::State* TransportEdgeFor(Player* bot, transport_edge::State& state, std::vector<PathNodePoint> const& path,
    std::size_t start, bool minimal)
{
    if (bot->GetTransport())
    {
        state.current = transport_edge::State::EpisodeKey;
        return &state;
    }
    if (start >= path.size())
        return nullptr;
    auto const at = [&path](std::size_t i)
    {
        PathNodePoint const& p = path[i];
        transport_edge::RunPoint r;
        r.transport = p.type == PathNodeType::NODE_TRANSPORT;
        r.entry = p.entry;
        r.map = p.point.getMapId();
        r.x = p.point.getX();
        r.y = p.point.getY();
        return r;
    };
    if (state.UseCached(start, path.size(), at, minimal))
        return &state;

    // Run change: the scan below runs once per new run.
    transport_edge::RunId const id = transport_edge::ScanRun(start, path.size(), at);
    transport_edge::Key key = transport_edge::KeyOf(id, minimal);
    std::vector<transport_edge::PathNode> nodes;
    float moveSpeed = 0.0f;
    GameObjectInfo const* goInfo = key.ride ? sGOStorage.LookupEntry<GameObjectInfo>(key.ride) : nullptr;
    key.lift = goInfo && goInfo->type == GAMEOBJECT_TYPE_TRANSPORT;
    if (goInfo && goInfo->type == GAMEOBJECT_TYPE_MO_TRANSPORT && goInfo->moTransport.taxiPathId < sTaxiPathNodesByPath.size())
    {
        auto const& taxiPath = sTaxiPathNodesByPath[goInfo->moTransport.taxiPathId];
        moveSpeed = float(goInfo->moTransport.moveSpeed);
        nodes.reserve(std::min<std::size_t>(taxiPath.size(), transport_edge::MaxTaxiNodes));
        for (auto const& node : taxiPath)
        {
            if (nodes.size() >= transport_edge::MaxTaxiNodes)
                break;
            if (!node.i_ptr)
                continue;
            transport_edge::PathNode p;
            p.map = node->mapid;
            p.x = node->x;
            p.y = node->y;
            p.z = node->z;
            p.delay = node->delay;
            nodes.push_back(p);
        }
    }
    transport_edge::Derive(key, nodes, moveSpeed);
    state.Store(id, key);
    return &state;
}

// UseTransport's not-boardable exit: attempt (new key), route_changed / left (old episode closed), wait_timeout (once).
// twow-repo#342 (S3b-0): the threshold is AiPlayerbot.Path.TransportWaitTimeoutMin (default 15 = the fixed 900 s).
void TraceTransportWait(Player* bot, transport_edge::State& state, uint32 cand, float nearD2d)
{
    transport_edge::Step const step = transport_edge::OnWait(state, state.Current(), WorldTimer::getMSTime(),
        transport_board::WaitTimeoutMsOf(sPlayerbotAIConfig.pathTransportWaitTimeoutMin));
    transport_edge::Extra extra;
    extra.cand = cand;
    extra.nearD2d = nearD2d;
    LogTransportEdge(bot, step, state.episode.key, extra);
}

// Right after MoveOnTransport: board, or fail reason=board_point when nothing was boarded and the bot is not walking there.
void TraceTransportBoard(Player* bot, transport_edge::State& state, bool moved, bool doTeleport,
    transport_edge::PointRejects const& rejects, uint32 cand, float nearD2d)
{
    GenericTransport* boardedOn = bot->GetTransport();
    transport_edge::Step const step = transport_edge::OnBoardTry(state, state.Current(), WorldTimer::getMSTime(), boardedOn != nullptr,
        !boardedOn && (doTeleport || !moved));
    transport_edge::Extra extra;
    extra.cand = cand;
    extra.nearD2d = nearD2d;
    extra.got = boardedOn ? boardedOn->GetEntry() : 0;
    extra.tele = doTeleport;
    extra.rejects = rejects;
    LogTransportEdge(bot, step, state.episode.key, extra);
}

// The aboard exit: `exitAt` = the bot (on the vessel) right before MoveOffTransport. Its side decides arrive vs fail
// reason=exit_origin (the exit fired at the departure dock); ok = MoveOffTransport's answer; d_exit = 2D distance bot ->
// the edge's to point right after the call (a teleport the core finishes later still shows the position before it), -1 on
// another map.
void TraceTransportArrive(Player* bot, transport_edge::State& state, WorldPosition const& exitAt, bool ok)
{
    transport_edge::Side const side = transport_edge::ExitSide(state.episode.key, exitAt.getMapId(), exitAt.getX(), exitAt.getY());
    transport_edge::Step const step = transport_edge::OnArrive(state, WorldTimer::getMSTime(), side);
    if (!step.Any())
        return;
    transport_edge::Extra extra;
    extra.ok = ok;
    extra.side = side;
    if (step.previous.toMap == bot->GetMapId())
    {
        float const dx = bot->GetPositionX() - step.previous.toX, dy = bot->GetPositionY() - step.previous.toY;
        extra.dExit = std::sqrt(dx * dx + dy * dy);
    }
    LogTransportEdge(bot, step, step.previous, extra, &exitAt);
}

// The aboard wait: overrun once when aboard longer than the threshold (S3b-0: the same key as the wait).
void TraceTransportAboard(Player* bot, transport_edge::State& state)
{
    transport_edge::Step const step = transport_edge::OnAboard(state, WorldTimer::getMSTime(),
        transport_board::WaitTimeoutMsOf(sPlayerbotAIConfig.pathTransportWaitTimeoutMin));
    LogTransportEdge(bot, step, state.episode.key, transport_edge::Extra());
}
}

// #303: [FollowDiag] snapshot, defined next to FollowOnTransport.
static void LogFollowDiag(PlayerbotAI* ai, Player* bot, Unit* target, char const* point);

void MovementAction::CreateWp(Player* wpOwner, float x, float y, float z, float o, uint32 entry, bool important)
{
    float dist = wpOwner->GetDistance(x, y, z);
    float delay = 1000.0f * dist / wpOwner->GetSpeed(MOVE_RUN) + sPlayerbotAIConfig.reactDelay;

    //if(!important)
    //    delay *= 0.25;

    Creature* wpCreature = wpOwner->SummonCreature(entry, x, y, z - 1, o, TEMPSPAWN_TIMED_DESPAWN, delay);
    ai->AddAura(wpCreature, 246);

    if (!important)
        wpCreature->SetObjectScale(0.5f);
}

bool MovementAction::isPossible()
{
    return ai->CanMove();
}

bool MovementAction::isUseful()
{
    return !ai->HasStrategy("stay", ai->GetState());
}

bool MovementAction::MoveNear(uint32 mapId, float x, float y, float z, float distance)
{
    float angle = GetFollowAngle();
    return MoveTo(mapId, x + cos(angle) * distance, y + sin(angle) * distance, z);
}

bool MovementAction::MoveNear(WorldObject* target, float distance)
{
    if (!target)
        return false;

#ifdef MANGOS
    distance += target->GetObjectBoundingRadius();
#endif

    float x = target->GetPositionX();
    float y = target->GetPositionY();
    float z = target->GetPositionZ();
    float followAngle = GetFollowAngle();
    for (float angle = followAngle; angle <= followAngle + 2 * M_PI; angle += M_PI_F / 4.0f)
    {
#ifdef CMANGOS
        float dist = distance + target->GetObjectBoundingRadius();
        target->GetNearPoint(bot, x, y, z, bot->GetObjectBoundingRadius(), std::min(dist, ai->GetRange("follow")), angle);
#endif
#ifdef MANGOS
        float x = target->GetPositionX() + cos(angle) * distance,
             y = target->GetPositionY()+ sin(angle) * distance,
             z = target->GetPositionZ();
#endif
        if (!bot->IsWithinLOS(x, y, z + bot->GetCollisionHeight(), true))
            continue;
        bool moved = MoveTo(target->GetMapId(), x, y, z);
        if (moved)
            return true;
    }

    //ai->TellError("All paths not in LOS");
    return false;
}

bool MovementAction::FlyDirect(const WorldPosition &startPosition, const WorldPosition &endPosition, WorldPosition& movePosition, TravelPath movePath)
{
    //Fly directly.
#ifdef MANGOSBOT_ZERO
    return false;
#else
    if (!bot->IsFreeFlying())
        return false;

    if (!startPosition.isOutside())
        return false;

    float totalDistance = startPosition.distance(endPosition);  //Total distance to where we want to go
    float minDist = sPlayerbotAIConfig.targetPosRecalcDistance; //Minium distance a bot should move.
    float maxDist = sPlayerbotAIConfig.reactDistance;           //Maxium distance a bot can move in one single action.

    if (totalDistance < maxDist && !bot->IsFlying())
        return false;

    movePosition = endPosition;

    if (movePosition.getMapId() != startPosition.getMapId() || !movePosition.isOutside() || !movePosition.canFly()) //We can not fly to the end directly.
    {
        std::vector<WorldPosition> path;
        if (movePath.empty()) //Make a path starting at the end backwards to see if we can walk to some better place.
        {
            path = endPosition.getPathTo(startPosition, bot);            
        }
        else
        {
            path = movePath.getPointPath();
            std::reverse(path.begin(), path.end());
        }

        if (path.empty())
            return false;



        for (auto& p : path) //Find the furtest point where we can fly to directly.
            if (p.getMapId() == startPosition.getMapId() && p.isOutside() && p.canFly())
            {
                movePosition = p;
                totalDistance = startPosition.distance(movePosition);
                break;
            }
    }

    if (movePosition.getMapId() != startPosition.getMapId() || !movePosition.isOutside() || !movePosition.canFly())
        return false;

    if (movePosition.distance(startPosition) < minDist)
    {
        movePath.clear();
        AI_VALUE(LastMovement&, "last movement").setPath(movePath);

        if (movePosition.currentHeight() < minDist)
            return false;
        else
            movePosition.setZ(movePosition.getHeight());
    }

    uint32 flyHeight = 0;
    float originalZ = endPosition.getZ();
    bool detailedMove = ai->AllowActivity(DETAILED_MOVE_ACTIVITY);

    //Crop the distance we can travel to maxDist;
    if (totalDistance > maxDist)
    {
        flyHeight = std::min(100.0f, totalDistance / 10.0f);

        movePosition = movePosition.limit(startPosition, maxDist);

        if (!bot->IsFlying())
        {
            WorldPacket data(SMSG_SPLINE_MOVE_SET_FLYING, 9);
            data << bot->GetPackGUID();
            bot->SendMessageToSet(data, true);

            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING2);
#endif
            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_LEVITATING);
        }
    }
    else
    {
        bool needLand = false;

        if (const TerrainInfo* terrain = bot->GetTerrain())
        {
            float height = terrain->GetHeightStatic(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
            float ground = terrain->GetWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), height);
            if (bot->GetPositionZ() > originalZ && (bot->GetPositionZ() - originalZ < 5.0f) && (fabs(originalZ - ground) < 5.0f))
                needLand = true;
        }
        if (needLand)
        {
            WorldPacket data(SMSG_SPLINE_MOVE_UNSET_FLYING, 9);
            data << bot->GetPackGUID();
            bot->SendMessageToSet(data, true);

            if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
                bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
            if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
                bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING2);
#endif
            if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
                bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_LEVITATING);
        }
    }

    for (uint32 modZ = 0; modZ < maxDist / 5.0f; modZ++)
    {
        if (movePosition.currentHeight() > flyHeight && startPosition.IsInLineOfSight(movePosition))
            break;

        movePosition.setZ(movePosition.getZ() + 5.0f);

        if (movePosition.distance(startPosition) > maxDist)
            movePosition = movePosition.limit(startPosition, maxDist);
    }

    if (totalDistance > maxDist && !detailedMove && !ai->HasPlayerNearby(movePosition)) //Why walk if you can fly?
    {
        time_t now = time(0);

        AI_VALUE(LastMovement&, "last movement").nextTeleport = now + (time_t)MoveDelay(startPosition.distance(movePosition));

        bool const hopped = bot->TeleportTo(movePosition.getMapId(), movePosition.getX(), movePosition.getY(), movePosition.getZ(), startPosition.getAngleTo(movePosition));
        if (hopped)
            ai->MarkRelocHop();   // R9-2 (twow-repo#575, D6): the fly-direct hop is movement, no relocation
        return hopped;
    }

    MotionMaster& mm = *bot->GetMotionMaster();

    //Clean movement if not already moving the same way.
    if (mm.GetCurrent()->GetMovementGeneratorType() != POINT_MOTION_TYPE)
    {
        ai->StopMoving();
        mm.Clear();
    }
    else
    {
        float x, y, z;
        mm.GetDestination(x, y, z);

        if (movePosition.distance(WorldPosition(movePosition.getMapId(), x, y, z, 0)) > minDist)
        {
            ai->StopMoving();
            mm.Clear();
        }
    }
    mm.Clear(false, true);
    mm.MovePoint(movePosition.getMapId(), Position(movePosition.getX(), movePosition.getY(), movePosition.getZ(), 0.f), bot->IsFlying() ? FORCED_MOVEMENT_FLIGHT : FORCED_MOVEMENT_RUN, bot->IsFlying() ? bot->GetSpeed(MOVE_FLIGHT) : 0.f, bot->IsFlying());

    AI_VALUE(LastMovement&, "last movement").lastAreaTrigger = movePosition;

    return true;
#endif
}

bool MovementAction::UseTaxi(PlayerbotAI* ai, uint32 entry, bool needNpc)
{
    AiObjectContext* context = ai->GetAiObjectContext();
    Player* bot = ai->GetBot();

    TaxiPathEntry const* tEntry = sTaxiPathStore.LookupEntry(entry);

    if (!tEntry)
    {
#ifdef MANGOSBOT_TWO
        bot->OnTaxiFlightEject(true);
        ai->Unmount();
#endif
        bool goClick = ai->HandleSpellClick(entry); //Source gryphon of ebonhold.
        if (sPlayerbotAIConfig.pathTaxiTrace)   // twow-repo#575 (PATH-01 b): stored id unknown to TaxiPath.dbc
            LogTaxiUse(bot, entry, nullptr, needNpc, false, path_fail::TaxiResult::NoPath, -1.0f);
        return goClick;
    }

    // twow-repo#575 (PATH-01 E7, AiPlayerbot.CustomRaceStartZones): the goblin flying machines 50597 / 50598 are no
    // flight masters (gossip script npc_flying_machine). At the start node the bot takes the path as the script does.
    if (sPlayerbotAIConfig.customRaceStartZones && ai::start_zone::IsScriptedTaxi(entry))
    {
        float const startDist = TaxiStartDistance(bot, tEntry);
        bool const inReach = startDist >= 0.0f && startDist <= path_fail::TaxiStartReach;
        bool flew = false;
        if (inReach)
        {
            bot->OnTaxiFlightEject(true);
            ai->Unmount();
            bot->GetMotionMaster()->Clear();
            flew = bot->ActivateTaxiPathTo(entry, 0, true);
            sLog.outBasic("[Travel] state=scripted_taxi bot=%u level=%u path=%u ok=%u", bot->GetGUIDLow(), bot->GetLevel(),
                entry, flew ? 1u : 0u);
        }
        if (sPlayerbotAIConfig.pathTaxiTrace)
            LogTaxiUse(bot, entry, tEntry, needNpc, false, flew ? path_fail::TaxiResult::Ok :
                (inReach ? path_fail::TaxiResult::Failed : path_fail::TaxiResult::TooFar), startDist);
        return flew;
    }

    Creature* unit = nullptr;

    if (needNpc)
    {
        std::list<ObjectGuid> npcs = AI_VALUE(std::list<ObjectGuid>, "nearest npcs");
        for (std::list<ObjectGuid>::iterator i = npcs.begin(); i != npcs.end(); i++)
        {
            unit = bot->GetNPCIfCanInteractWith(*i, UNIT_NPC_FLAG_FLIGHTMASTER);
            if (unit)
                break;
        }

        if (!unit)
        {
            if (sPlayerbotAIConfig.pathTaxiTrace)   // twow-repo#575 (PATH-01 b)
                LogTaxiUse(bot, entry, tEntry, needNpc, false, path_fail::TaxiResult::NoNpc, TaxiStartDistance(bot, tEntry));
            return false;
        }

        if (unit && !bot->m_taxi.IsTaximaskNodeKnown(tEntry->from))
        {
            bot->GetSession()->SendLearnNewTaxiNode(unit);

            unit->SetFacingTo(unit->GetAngle(bot));
        }
    }

    uint32 botMoney = bot->GetMoney();
    if (ai->HasCheat(BotCheatMask::gold) || ai->HasCheat(BotCheatMask::taxi))
    {
        bot->SetMoney(botMoney + tEntry->price);
    }

    bot->OnTaxiFlightEject(true);

    ai->Unmount();

    // twow-repo#575 (PATH-01 b, AiPlayerbot.Path.TaxiCancelForm): with a flight master, ActivateTaxiPathTo refuses a
    // disallowed mount form (druid travel form, shaman Ghost Wolf; Unit::IsInDisallowedMountForm) and Unmount does not end
    // it. Flight A/B 18.10.2026: all 6 bots with res=failed in path_b were druids or shamans, one looping at Rut'theran.
    // 0 = as before.
    if (sPlayerbotAIConfig.pathTaxiCancelForm && unit && bot->IsInDisallowedMountForm())
        bot->RemoveSpellsCausingAura(SPELL_AURA_MOD_SHAPESHIFT);

    bool goTaxi = bot->ActivateTaxiPathTo({tEntry->from, tEntry->to}, unit, 1);

    // twow-repo#575 (PATH-01 b): a refused flight farther than the core's reach from the stored start node is "tooFar".
    if (sPlayerbotAIConfig.pathTaxiTrace)
    {
        float const startDist = TaxiStartDistance(bot, tEntry);
        path_fail::TaxiResult const result = goTaxi ? path_fail::TaxiResult::Ok :
            ((startDist < 0.0f || startDist > path_fail::TaxiStartReach) ? path_fail::TaxiResult::TooFar : path_fail::TaxiResult::Failed);
        LogTaxiUse(bot, entry, tEntry, needNpc, unit != nullptr, result, startDist,
            result == path_fail::TaxiResult::Failed ? TaxiRefusalReason(bot, unit, tEntry) : nullptr);
    }

    if (!goTaxi)
        bot->SetMoney(botMoney);

    return goTaxi;
}

bool MovementAction::MoveOnTransport(PlayerbotAI* ai, GenericTransport* transport, bool doTeleport, transport_edge::PointRejects* rejects)
{
    AiObjectContext* context = ai->GetAiObjectContext();
    Player* bot = ai->GetBot();
    WorldPosition botPos(bot);

    uint32 radius = 20;

    GenericTransport* botTrans = bot->GetTransport();

    std::vector<WorldPosition> path;

    WorldPosition transPos = botPos.RandomPointOnTrans(transport, 20.0f, doTeleport ? nullptr : bot, path, rejects);

    if (!transPos)
        return false;

    if (doTeleport)
    {
        bot->GetMap()->PlayerRelocation(bot, transPos.getX(), transPos.getY(), transPos.getZ(), bot->GetOrientation());
        transport->AddPassenger(bot, true);
        // Boarding is the one leg of travel nothing recorded. setNewTarget writes an
        // event for every destination a bot picks - taker, giver, objective - but the
        // vessel it needs to get there was invisible in the log, so "do bots use boats
        // at all" could only be argued, never counted. It fires once per boarding, so
        // it costs nothing next to the rest of bot_events.csv.
        sPlayerbotAIConfig.logEvent(ai, "BoardTransport", transport->GetName(), std::to_string(transport->GetEntry()));
        bot->SendHeartBeat();
        return true;
    }

    bot->SetTransport(botTrans);

    if (path.empty())
    {
        path = WorldPosition(transport).getPathStepFrom(botPos, bot);

        if (path.empty())
            return false;
    }
    else
    {
        transport->AddPassenger(bot, true);
        sPlayerbotAIConfig.logEvent(ai, "BoardTransport", transport->GetName(), std::to_string(transport->GetEntry()));

        ai->StopMoving();

        if (!bot->GetMotionMaster()->empty())
            if (MovementGenerator* movgen = bot->GetMotionMaster()->top())
                movgen->Interrupt(*bot);

        bot->SendHeartBeat();

        if (!bot->GetMotionMaster()->empty())
            if (MovementGenerator* movgen = bot->GetMotionMaster()->top())
                movgen->Reset(*bot);
    }

    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
    {
        for (auto& p : path)
        {
            Creature* wpCreature = bot->SummonCreature(2334, p.getX(), p.getY(), p.getZ(), 0, TEMPSPAWN_TIMED_DESPAWN, 10000.0f);

            transport->AddPassenger(wpCreature, true);

            wpCreature->NearTeleportTo(p.getX(), p.getY(), p.getZ(), wpCreature->GetOrientation());

            ai->AddAura(wpCreature, 246);

            if (p == path.back())
                ai->AddAura(wpCreature, 1130);
        }
    }

    bot->GetMotionMaster()->Clear();

    std::vector<G3D::Vector3> pointPath = transPos.toPointsArray(path);
#ifndef MANGOSBOT_TWO
    bot->GetMotionMaster()->MovePath(pointPath, FORCED_MOVEMENT_RUN, false, false);
#else
    bot->GetMotionMaster()->MovePath(pointPath, FORCED_MOVEMENT_RUN, false);
#endif

    return true;
}

bool MovementAction::MoveOffTransport(PlayerbotAI* ai, WorldPosition exitPos, bool doTeleport)
{
    AiObjectContext* context = ai->GetAiObjectContext();
    Player* bot = ai->GetBot();
    WorldPosition botPos(bot);

    if (!bot->GetTransport())
    {
        return false;
    }

    GenericTransport* transport = bot->GetTransport();

    transport->RemovePassenger(bot);

    if (doTeleport)
    {
        bot->TeleportTo(exitPos.getMapId(), exitPos.getX(), exitPos.getY(), exitPos.getZ(), exitPos.getO(), 0);
        return true;
    }

    bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);

    std::vector<WorldPosition> path = WorldPosition(bot).getPathStepFrom(exitPos, bot, false);

    if (path.empty())
    {
        return false;
    }

    if (exitPos.sqDistance(path.back()) > 5.0f)
    {
        return false;
    }

    bot->GetMotionMaster()->Clear();

    std::vector<G3D::Vector3> pointPath = exitPos.toPointsArray(path);
#ifndef MANGOSBOT_TWO
    bot->GetMotionMaster()->MovePath(pointPath, FORCED_MOVEMENT_RUN, false, false);
#else
    bot->GetMotionMaster()->MovePath(pointPath, FORCED_MOVEMENT_RUN, false);
#endif

    return true;
}

// twow-repo#342 (S3b-0, AiPlayerbot.Path.TransportDeckProbe): everything below runs only with the probe on (UseTransport
// tests it first). Read only: nothing here changes where a bot goes or whether it boards, no RNG; counters relaxed atomics,
// the wait record in the bot's LastMovement (bot thread).

// The vessel stands in a stop frame (Transport.cpp:162) whose node lies within StopRadiusYards (2D) of the dock. Progress
// read once; key frames are static template data; bounded by MaxTaxiNodes.
static bool VesselAtStopNear(GenericTransport* transport, WorldPosition const& dock)
{
    if (!transport->GetTransportTemplate())
        return false;
    uint32 const progress = transport->GetPathProgress();
    std::size_t n = 0;
    for (KeyFrame const& frame : transport->GetKeyFrames())
    {
        if (++n > transport_edge::MaxTaxiNodes)
            break;
        if (!transport_board::AtStopFrame(progress, frame.ArriveTime, frame.DepartureTime))
            continue;
        if (!frame.Node || frame.Node->mapid != dock.getMapId())
            return false;
        float const dx = frame.Node->x - dock.getX(), dy = frame.Node->y - dock.getY();
        return transport_board::StopNear(std::sqrt(dx * dx + dy * dy));
    }
    return false;
}

// twow-repo#342 (S3b-1, CLI-Deep nit): VesselAtStopNear at most once per StopCheckMs per bot, vessel and dock; the board
// gate, the exit gate and the deck probe share the stored answer (the bot's own record, bot thread).
static bool VesselAtStopNearPaced(GenericTransport* transport, WorldPosition const& dock, transport_board::StopCheck& check)
{
    uint32 const nowMs = WorldTimer::getMSTime();
    if (!transport_board::StopCheckFresh(check, transport->GetEntry(), dock.getMapId(), dock.getX(), dock.getY(), nowMs))
        transport_board::NoteStopCheck(check, transport->GetEntry(), dock.getMapId(), dock.getX(), dock.getY(), nowMs,
            VesselAtStopNear(transport, dock));
    return check.answer;
}

// The summary of the previous window first (rolled like LogTransportEdge), then the probe counted in the new window, the
// line within the probe's own budget (dropped ones counted for the summary).
static void LogTransportBoardLine(std::string const& line)
{
    transport_board::Counters& counters = transport_board::SharedCounters();
    transport_board::Snapshot snapshot;
    if (counters.Roll(uint64(time(nullptr)), snapshot))
        sLog.outBasic("%s", transport_board::FormatSummary(snapshot, sPlayerbotAIConfig.pathTransportBoardFix).c_str());
    counters.Account();
    if (counters.Take())
        sLog.outBasic("%s", line.c_str());
}

// Every dock wait tick and after a failed boarding: keeps the bot's wait record (handed entry + dock) and probes once per
// wait, from the wait branch only while the vessel stands at its stop near the dock (needStop). Counted with its line.
// S3b-1: the stop test is paced (VesselAtStopNearPaced), so a waiting bot does not walk the key frames every tick.
static void NoteDeckProbe(PlayerbotAI* ai, GenericTransport* transport, uint32 entry, WorldPosition const& dock, bool needStop)
{
    LastMovement& lastMove = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get();
    transport_board::DeckWait& deck = lastMove.transportDeck;
    if (!transport_board::DeckProbeOpen(deck, entry, dock.getMapId(), dock.getX(), dock.getY(), WorldTimer::getMSTime()))
        return;
    if (!transport || transport->GetMapId() != dock.getMapId() ||
        (needStop && !VesselAtStopNearPaced(transport, dock, lastMove.transportBoard.stop)))
        return;
    GameObjectInfo const* info = sGOStorage.LookupEntry<GameObjectInfo>(transport->GetEntry());
    if (!info)
        return;
    deck.probed = true;
    transport_board::DeckProbe const probe = WorldPosition::ProbeVesselDeck(transport);
    LogTransportBoardLine(transport_board::FormatDeck(ai->GetBot()->GetGUIDLow(), transport->GetEntry(), info->displayId,
        WorldPosition::GetTransporFloorOffset(transport->GetEntry()), probe));
}

// twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix, default 1, 0 = rollback): the boarding fix. Everything below is reached only
// with the switch on (BoardFor answers nullptr off, the callers test the switch before the ride-record blocks). State in the
// bot's LastMovement (transportBoard, bot thread); counters relaxed atomics. D7: the deck ray and the stop test read the
// vessel without the map tree lock; the vessel relocates its model in sTransportMgr.Update on the world thread before the
// map (bot) update. A torn read would cost the fell-off check a ride (the recovery below then acts), any other gate one tick.

static transport_board::Point PointOf(WorldPosition const& p)
{
    return transport_board::PointOf(p.getMapId(), p.getX(), p.getY(), p.getZ());
}

static WorldPosition PositionOf(transport_board::Point const& p)
{
    return p.set ? WorldPosition(p.map, p.x, p.y, p.z) : WorldPosition();
}

// The bot stands on the vessel it boarded with the fix.
static bool FixedRideOf(Player* bot, LastMovement const& lastMove)
{
    GenericTransport* const on = bot->GetTransport();
    return on && lastMove.transportBoard.ride.set && lastMove.transportBoard.ride.entry == on->GetEntry();
}

bool MovementAction::HasFixedRide(PlayerbotAI* ai)
{
    return FixedRideOf(ai->GetBot(), ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get());
}

// The caller's S3b state for UseTransport, nullptr unless the fix is on. Per call: runEnd (path[at] is the last point of its
// NODE_TRANSPORT run: no boarding from the arrival side) and, off the vessel, the run's tail (arrival dock = the run's last
// point, exit = the point after it) that a boarding stores in the ride record. Bounded by MaxRunScan, no node lookup; a run
// whose end the scan does not reach gets no tail (no ride record: the legacy aboard flow, as S1's ScanRun calls it unknown).
// walker (HandleSpecialMovement): the bot's position, so the board gate opens only near the dock (WalkerNearDock).
static transport_board::BotState* BoardFor(PlayerbotAI* ai, std::vector<PathNodePoint> const& path, std::size_t at, bool walker)
{
    if (!sPlayerbotAIConfig.pathTransportBoardFix)
        return nullptr;
    transport_board::BotState& board = ai->GetAiObjectContext()->GetValue<LastMovement&>("last movement")->Get().transportBoard;
    board.runEnd = false;
    board.exited = false;
    board.pending = transport_board::Tail();
    board.walker = walker ? PointOf(WorldPosition(ai->GetBot())) : transport_board::Point();
    if (at >= path.size() || ai->GetBot()->GetTransport())
        return &board;
    std::size_t last = at;
    while (last + 1 < path.size() && last - at < transport_edge::MaxRunScan)
    {
        transport_edge::RunPoint next;
        next.transport = path[last + 1].type == PathNodeType::NODE_TRANSPORT;
        next.entry = path[last + 1].entry;
        if (transport_edge::EndsRun(next, path[at].entry))
            break;
        ++last;
    }
    board.runEnd = last == at;
    if (last - at >= transport_edge::MaxRunScan)   // the run's end not reached: no tail (never a mid-ride point as arrival)
        return &board;
    board.pending.arrival = PointOf(path[last].point);
    board.pending.exit = PointOf(last + 1 < path.size() ? path[last + 1].point : path[last].point);
    return &board;
}

// Aboard a fixed ride the stored path starts at that ride's arrival dock whatever re-planned or cleared it (review 1 HIGH-2):
// found in the path and cut to (a linear scan; after the first cut or rebuild the dock is the front), or rebuilt as
// { arrival, exit }.
static void KeepRideTail(LastMovement& lastMove)
{
    transport_board::Ride const& ride = lastMove.transportBoard.ride;
    std::vector<PathNodePoint>& points = lastMove.lastPath.getPath();
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        PathNodePoint const point = points[i];
        if (!transport_board::IsArrival(ride, point.type == PathNodeType::NODE_TRANSPORT, point.entry, point.point.getMapId(),
                point.point.getX(), point.point.getY()))
            continue;
        if (i)
            lastMove.lastPath.cutTo(point, false);
        return;
    }
    TravelPath tail;
    tail.addPoint(PositionOf(ride.arrival), PathNodeType::NODE_TRANSPORT, ride.entry);
    tail.addPoint(PositionOf(ride.exit.set ? ride.exit : ride.arrival));
    lastMove.setPath(tail);
}

// A fixed ride ended in UseTransport (MoveOffTransport placed the bot); the rest of its run at the front of the stored path
// (the arrival dock and any transport point of that ride, or an unfilled hop, right after it) leaves it, so no transport point
// of the finished ride stays in front (a bot off the vessel at a run end would wait there). No second teleport.
static void EndFixedRide(LastMovement& lastMove, uint32 entry)
{
    std::vector<PathNodePoint>& points = lastMove.lastPath.getPath();
    std::size_t n = 0;
    while (n < points.size() && points[n].type == PathNodeType::NODE_TRANSPORT && (points[n].entry == entry || !points[n].entry))
        ++n;
    points.erase(points.begin(), points.begin() + n);
    lastMove.lastTransportEntry = 0;
}

// Board gate with the fix: the legacy 5 yd test, or the vessel at its stop within StopRadiusYards of the handed dock (paced);
// never entry 0, never the run's last point (the arrival side), only on the dock's map; a walking bot only within
// BoardFromDockYards of the dock (review 18.10.: no deck teleport from up to ReactDistance away).
static bool FixBoardOpen(GenericTransport* transport, uint32 entry, uint32 botMap, WorldPosition const& dock,
    transport_board::BotState& board, bool legacyNear)
{
    if (!transport || dock.getMapId() != botMap || dock.getMapId() != transport->GetMapId())
        return false;
    if (!transport_board::WalkerNearDock(board.walker, PointOf(dock)))
        return false;
    return transport_board::BoardOpen(entry, board.runEnd, legacyNear,
        entry && !board.runEnd && !legacyNear && VesselAtStopNearPaced(transport, dock, board.stop));
}

// Exit of a fixed ride: dock / exit are the stored arrival dock and exit point. Open only on the to side of the ride (S1
// ExitSide from the boarding point to the arrival dock), with the vessel on the dock's map and at that dock (legacy 5 yd or
// at its stop near it). An unusable stored exit (unset, (0,0,0), another map, > MaxExitFromDockYards) is replaced by the
// dock; without a usable dock there is no exit (never WorldPosition(), never another map).
static bool FixExitOpen(GenericTransport* transport, WorldPosition const& dock, WorldPosition& exit,
    transport_board::BotState& board, bool legacyNear)
{
    if (!transport_board::PointUsable(PointOf(dock)) || dock.getMapId() != transport->GetMapId())
        return false;
    transport_edge::Side const side = transport_board::RideSide(board.ride, transport->GetMapId(), transport->GetPositionX(),
        transport->GetPositionY());
    bool const atStop = side == transport_edge::Side::To && !legacyNear && VesselAtStopNearPaced(transport, dock, board.stop);
    if (!transport_board::ExitOpen(side, legacyNear, atStop))
        return false;
    if (!transport_board::ExitUsable(PointOf(exit), PointOf(dock)))
        exit = dock;
    return true;
}

// After a boarding try with the fix: aboard now = the ride record (the vessel, where it stood, the run's tail); the honest
// answer (false = nothing boarded, keep waiting: no silent true that teleports the bot onward).
static bool BoardAnswer(Player* bot, transport_board::BotState& board, bool moved, bool doTeleport)
{
    GenericTransport* const on = bot->GetTransport();
    if (on && board.pending.arrival.set)
        board.ride = transport_board::RideOf(on->GetEntry(), on->GetMapId(), on->GetPositionX(), on->GetPositionY(), board.pending);
    return transport_board::Boarded(on != nullptr, doTeleport, moved);
}

// One [TransportBoard] state=stranded line per lost-ride recovery: the summary of the previous window first, the recovery
// counted in its own window, the line within the shared S3b budget (dropped ones counted).
static void LogTransportRecovery(Player* bot, transport_board::Ride const& ride, transport_board::Recovery kind, WorldPosition const& at,
    std::uint64_t searchUs)
{
    transport_board::Counters& counters = transport_board::SharedCounters();
    transport_board::Snapshot snapshot;
    if (counters.Roll(uint64(time(nullptr)), snapshot))
        sLog.outBasic("%s", transport_board::FormatSummary(snapshot, true).c_str());
    counters.AccountRecovery(kind);
    if (counters.Take())
        sLog.outBasic("%s", transport_board::FormatRecovery(bot->GetGUIDLow(), ride, kind, at.getMapId(), at.getX(), at.getY(), searchUs).c_str());
}

// OB-10 #1 / #3: the ride record is set but the bot is not on that vessel (fell off, put off, teleported away); only an
// episode with a ride record gets here. The record is cleared first, so this runs once per lost ride.
// - within RecoverNearYards of the arrival dock or the exit: the run end leaves the stored path, the bot continues after it;
// - else one route search from the bot's own position to the stored path's end (getFullPath, as ResolveMovePath);
// - no route (or no stored path): the stored path is dropped and the existing rescues act (ZoneEscape, #587), no new one.
// true = the caller waits this tick (no route, or the bot is still being teleported: the record is kept for the next tick).
static bool RecoverLostRide(PlayerbotAI* ai, LastMovement& lastMove)
{
    Player* const bot = ai->GetBot();
    if (bot->IsBeingTeleported())
        return true;
    transport_board::Ride const lost = lastMove.transportBoard.ride;
    lastMove.transportBoard.ride = transport_board::Ride();
    lastMove.lastTransportEntry = 0;
    WorldPosition const at(bot);
    transport_board::Recovery kind = transport_board::Recovery::NoRoute;
    std::uint64_t searchUs = 0;   // OB-10 18.10.: the synchronous search's duration in the line (ABBA-1: > 50 ms often -> async)
    if (transport_board::RecoverNear(lost, at.getMapId(), at.getX(), at.getY()))
    {
        kind = transport_board::Recovery::Near;
        std::vector<PathNodePoint>& points = lastMove.lastPath.getPath();
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            PathNodePoint const point = points[i];
            if (!transport_board::IsArrival(lost, point.type == PathNodeType::NODE_TRANSPORT, point.entry, point.point.getMapId(),
                    point.point.getX(), point.point.getY()))
                continue;
            points.erase(points.begin(), points.begin() + i);   // up to the arrival dock
            break;
        }
        EndFixedRide(lastMove, lost.entry);   // and the rest of the run: the bot continues after it
    }
    else if (!lastMove.lastPath.empty())
    {
        std::uint64_t const searchStartUs = ai::bot_update::NowUs();
        TravelPath route = sTravelNodeMap.getFullPath(at, lastMove.lastPath.getBack(), bot);
        searchUs = ai::bot_update::SinceUs(searchStartUs);
        if (!route.empty())
        {
            kind = transport_board::Recovery::Search;
            lastMove.setPath(route);
        }
    }
    if (kind == transport_board::Recovery::NoRoute)
        lastMove.lastPath.clear();
    LogTransportRecovery(bot, lost, kind, at, searchUs);
    return kind == transport_board::Recovery::NoRoute;
}

bool MovementAction::UseTransport(PlayerbotAI* ai, uint32 entry, WorldPosition dockPosition, WorldPosition exitPosition, bool doTeleport, transport_edge::State* edge, transport_board::BotState* board)
{
    AiObjectContext* context = ai->GetAiObjectContext();
    Player* bot = ai->GetBot();
    WorldPosition botPos(bot);
    // twow-repo#342 (S1, AiPlayerbot.Path.TransportEdgeTrace): off = this one test; no state, no counters, no lines.
    bool const edgeTrace = sPlayerbotAIConfig.pathTransportEdgeTrace && edge;
    // twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix): board = the caller's S3b state (BoardFor: nullptr off).
    bool const boardFix = board && sPlayerbotAIConfig.pathTransportBoardFix;

    GenericTransport* transport = bot->GetTransport();

    if (transport)
    {
        GameObjectInfo const* data = sGOStorage.LookupEntry<GameObjectInfo>(transport->GetEntry());
        std::string transportName = transport->GetName();
        if (transportName.empty())
            transportName = data->name;

        // twow-repo#342 (S3b-1): a ride boarded by the fix ends only at the arrival dock stored at boarding, on the exit point
        // stored with it (FixExitOpen); the handed points are not used. Any other ride as before (legacyExit).
        bool const fixedRide = boardFix && board->ride.set && board->ride.entry == transport->GetEntry();
        if (fixedRide)
        {
            dockPosition = PositionOf(board->ride.arrival);
            exitPosition = PositionOf(board->ride.exit);
        }
        bool const legacyExit = dockPosition.mapid == bot->GetMapId() && dockPosition.sqDistance2d(transport) < INTERACTION_DISTANCE * INTERACTION_DISTANCE;
        if (fixedRide ? FixExitOpen(transport, dockPosition, exitPosition, *board, legacyExit) : legacyExit)
        {
            if (fixedRide)   // twow-repo#342 (S3b-1): the fixed ride ends here; the caller drops its run end
            {
                board->ride = transport_board::Ride();
                board->exited = true;
            }
            bool const leftTransport = MoveOffTransport(ai, exitPosition, doTeleport);
            if (edgeTrace)   // twow-repo#342 (S1): state=arrive or fail exit_origin (side of botPos), ok = MoveOffTransport's answer
                TraceTransportArrive(bot, *edge, botPos, leftTransport);
            ai->TellDebug(ai->GetMaster(), "Leaving transport " + transportName, "debug move");
            return true;
        }

        // twow-repo#342 (S3b-1): with the fix no re-teleport across the deck (each one logged BoardTransport again); urand
        // stays first, so the RNG order is the same off.
        if (urand(0, 50) && !(boardFix && doTeleport))
            MoveOnTransport(ai, transport, doTeleport);

        ai->TellDebug(ai->GetMaster(), "Waiting ontop of transport " + transportName + " at " + std::to_string((uint32)dockPosition.fDist(transport)) + "y from docking.", "debug move");

        if (edgeTrace)   // twow-repo#342 (S1): fail reason=overrun once when aboard longer than WaitTimeoutMs (15 min)
            TraceTransportAboard(bot, *edge);

        return false;
    }

    float minDist = 0;

    std::string transportName;

    // twow-repo#575 H4 (AiPlayerbot.Path.TransportSameMapGuard; default 1 since its acceptance unit, 10.11.2026): no scan of another map's
    // vessels from this map's update thread. A dock on another map id waits as before; a dock on the bot's map id is scanned on
    // the bot's own map instance (bot->GetMap(); the legacy scan took the first instance of that id, under the region layout
    // any region). TransportSameMapPolicy.h. 0 = the scan as before.
    bool const sameMapGuard = sPlayerbotAIConfig.pathTransportSameMapGuard;
    bool const scanDock = ai::transport_samemap::ScanAllowed(sameMapGuard, dockPosition.getMapId(), bot->GetMapId());
    std::set<GenericTransport*> const candidates = !scanDock ? std::set<GenericTransport*>() :   // twow-repo#342: named for cand=
        sameMapGuard ? dockPosition.getTransports(entry, bot->GetMap()) : dockPosition.getTransports(entry);
    for (auto& trans : candidates)
    {
        float distance = dockPosition.sqDistance2d(trans);

        if (minDist && distance > minDist)
            continue;

        transport = trans;
        minDist = distance;

        GameObjectInfo const* data = sGOStorage.LookupEntry<GameObjectInfo>(transport->GetEntry());
        transportName = transport->GetName();
        if (transportName.empty())
            transportName = data->name;
    }

    // twow-repo#342 (S3b-1): with TransportBoardFix the vessel at its stop near the handed dock opens too (FixBoardOpen), at
    // most one try per BoardRetryMs per ride; off: the legacy 5 yd test alone (legacyBoard).
    bool const legacyBoard = transport && dockPosition.mapid == bot->GetMapId() && dockPosition.sqDistance2d(transport) < INTERACTION_DISTANCE * INTERACTION_DISTANCE;
    if (boardFix ? (FixBoardOpen(transport, entry, bot->GetMapId(), dockPosition, *board, legacyBoard) && transport_board::BoardTryDue(*board, entry, WorldTimer::getMSTime())) : legacyBoard)
    {
        transport_edge::PointRejects rejects;
        bool const moved = MoveOnTransport(ai, transport, doTeleport, edgeTrace ? &rejects : nullptr);

        // twow-repo#342 (S1, OB-10 pin): this answers true also when nothing was boarded (MoveOnTransport false, e.g. no
        // point from RandomPointOnTrans); with the trace on that is 'fail reason=board_point', a boarding is 'state=board'.
        if (edgeTrace)
            TraceTransportBoard(bot, *edge, moved, doTeleport, rejects, uint32(candidates.size()), std::sqrt(minDist));
        // twow-repo#342 (S3b-0): nothing boarded (the S1 board_point case): the deck probe, once per wait; answer unchanged.
        if (sPlayerbotAIConfig.pathTransportDeckProbe && !bot->GetTransport() && (doTeleport || !moved))
            NoteDeckProbe(ai, transport, entry, dockPosition, false);

        // twow-repo#342 (S3b-1): with the fix the ride record of a boarding and the honest answer (false = keep waiting when
        // nothing was boarded); off: true as before.
        return boardFix ? BoardAnswer(bot, *board, moved, doTeleport) : true;
    }

    if (transportName.empty())
        ai->TellDebug(ai->GetMaster(), "Waiting for transport on different map.", "debug move");
    else
        ai->TellDebug(ai->GetMaster(), "Waiting for transport " + std::string(transportName) + " at " + std::to_string((uint32)sqrt(minDist)) + "y from docking.", "debug move");

    if (sPlayerbotAIConfig.pathTransportDeckProbe)   // twow-repo#342 (S3b-0): deck probe once per wait, vessel at its stop
        NoteDeckProbe(ai, transport, entry, dockPosition, true);

    if (edgeTrace)   // twow-repo#342 (S1): state=attempt on a new key, fail route_changed / left / wait_timeout
        TraceTransportWait(bot, *edge, uint32(candidates.size()), transport ? std::sqrt(minDist) : -1.0f);

    return false;
}

// twow-repo#342 (S1): the two episode ends outside the movement code; the callers test the trace switch first.
void MovementAction::TraceTransportEdgeFellOff(PlayerbotAI* ai)
{
    transport_edge::Step const step = transport_edge::OnFellOff(TransportEdgeState(ai), WorldTimer::getMSTime());
    LogTransportEdge(ai->GetBot(), step, step.previous, transport_edge::Extra());
}

void MovementAction::TraceTransportEdgeStallAbandon(PlayerbotAI* ai)
{
    transport_edge::Step const step = transport_edge::OnStallAbandon(TransportEdgeState(ai), WorldTimer::getMSTime());
    LogTransportEdge(ai->GetBot(), step, step.previous, transport_edge::Extra());
}

bool MovementAction::MinimalMove(PlayerbotAI* ai)
{
    if (!sPlayerbotAIConfig.enableMinimalMove)
        return false;

    auto pmo1 = sPerformanceMonitor.start(PERF_MON_ACTION, "minimalMove", ai);

    AiObjectContext* context = ai->GetAiObjectContext();
    Player* bot = ai->GetBot();
    LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");

    if (bot->IsTaxiFlying())
        return false;

    // twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix): a ride boarded with the fix. Aboard: the stored path starts at
    // its arrival dock (review 1 HIGH-2). Lost (fell off / put off): the recovery of OB-10 #1, once per lost ride.
    if (sPlayerbotAIConfig.pathTransportBoardFix && lastMove.transportBoard.ride.set)
    {
        GenericTransport* const on = bot->GetTransport();
        if (!transport_board::RideLost(lastMove.transportBoard.ride, on != nullptr, on ? on->GetEntry() : 0))
            KeepRideTail(lastMove);
        else if (RecoverLostRide(ai, lastMove))
            return true;
    }

    if (lastMove.lastPath.empty())
        return false;

    time_t now = time(0);

    if (lastMove.nextTeleport > now)
        return false;

    lastMove.nextTeleport = now + sPlayerbotAIConfig.passiveDelay/1000; //For teleports/transports/ect 

    std::vector<PathNodePoint>& path = lastMove.lastPath.getPath();

    auto nextStep = path.begin();

    bool doDelay = true;

    //Taxi handling: Start taxi and remove path until it ends.
    if (nextStep->type == PathNodeType::NODE_FLIGHTPATH)
    {
        if (nextStep->point.sqDistance(bot) > INTERACTION_DISTANCE * INTERACTION_DISTANCE)
        {
            if (bot->TeleportTo(nextStep->point))
                ai->MarkRelocHop();   // R9-2 (twow-repo#575, D6): the minimal-move hop to the flight master, no relocation

            return true;
        }

        bool didTaxi = UseTaxi(ai, nextStep->entry, false);

        for (auto& step : path)
        {
            if (step.type == PathNodeType::NODE_FLIGHTPATH && step.entry == nextStep->entry)
                continue;

            lastMove.lastPath.cutTo(step, false); //Remove path until next walk or taxi.
            break;
        }

        return true;
    }

   //Transport handling: If not on transport wait for transport and teleport on it when it's near (and cut to last transport point). If on transport wait until it is near exit and teleport to exit.
    if (nextStep != path.end() && nextStep->type == PathNodeType::NODE_TRANSPORT)
    {
        auto exitStep = std::next(nextStep);

        WorldPosition exitPos = (exitStep != path.end()) ? exitStep->point : nextStep->point;

        transport_edge::State* edge = nullptr;
        if (sPlayerbotAIConfig.pathTransportEdgeTrace)   // twow-repo#342 (S1)
            edge = TransportEdgeFor(bot, lastMove.transportEdge, path, 0, true);

        transport_board::BotState* const board = BoardFor(ai, path, 0, false);   // twow-repo#342 (S3b-1): nullptr unless the fix is on; teleport steps: no walker gate
        bool didTransport = UseTransport(ai, nextStep->entry, nextStep->point, exitPos, true, edge, board);

        if (!didTransport) //We did not board yet or are on the transport so just wait.
        {
            return true;
        }

        if (bot->GetTransport()) //Just boarded
        {
            PathNodePoint lastStep = *nextStep;

            for (auto& step : path)
            {
                if (step.type == PathNodeType::NODE_TRANSPORT && step.entry == nextStep->entry)
                {
                    lastStep = step;
                    continue;
                }

                break;
            }

            lastMove.lastPath.cutTo(lastStep, false); //Remove path up to last transport point.

            return true;
        }

        // twow-repo#342 (S3b-1, review 2 #9 / review 1 L-7): a fixed ride ended; MoveOffTransport already placed the bot on the
        // stored exit, so no second teleport, and an empty rest is never dereferenced.
        if (board && board->exited)
        {
            EndFixedRide(lastMove, nextStep->entry);
            return true;
        }

        //Ready to exit
        lastMove.lastPath.cutTo(*nextStep, true); //Removing boarding point.

        if (sPlayerbotAIConfig.pathTransportBoardFix && path.empty())   // twow-repo#342 (S3b-1): the run was the path's tail
            return true;

        nextStep = path.begin();

        bot->TeleportTo(nextStep->point);

        return true;
    }

    //Skip over stuff we don't walk.
    if (!nextStep->isWalkable())
    {
        auto it = std::find_if(std::next(nextStep), path.end(), [](const auto& step) {
            return step.isWalkable();
        });

        if (it != path.end())
        {
            nextStep = it;
            doDelay = true;
        }
    }

    if (!nextStep->isWalkable())
        return false;

    if (ai->HasPlayerNearby(nextStep->point, sWorld.getConfig(CONFIG_FLOAT_LISTEN_RANGE_YELL)))
        return true;

    if (bot->TeleportTo(nextStep->point))
        ai->MarkRelocHop();   // R9-2 (twow-repo#575, D6): the minimal-move step of a non-detailed bot, no relocation

    if (std::next(nextStep) == path.end())
    {
        lastMove.lastPath.clear();
        return true;
    }

    uint32 time = 0;

    for (auto it = std::next(nextStep); it != path.end(); ++it)
    {
        time += (nextStep->point.distance(bot) / bot->GetSpeedInMotion()) * 1000;

        nextStep = it;

        if (!it->isWalkable() || time > sPlayerbotAIConfig.passiveDelay)
            break;
    }

    lastMove.nextTeleport = now + (time / 1000);

    lastMove.lastPath.cutTo(*nextStep, false);

    return true;
}

bool MovementAction::WaitForTransport()
{
    LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");

    // twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix, OB-10 #2): a ride boarded with the fix (by MinimalMove or by
    // HandleSpecialMovement) is driven by its ride record, which replaces lastTransportEntry: the stored path starts at the
    // arrival dock (KeepRideTail), UseTransport exits only there, and a lost ride gets the recovery of OB-10 #1. Without a
    // ride record (fix off, master follow) the old flow below runs unchanged.
    if (sPlayerbotAIConfig.pathTransportBoardFix && lastMove.transportBoard.ride.set)
    {
        lastMove.lastTransportEntry = 0;
        GenericTransport* const on = bot->GetTransport();
        if (transport_board::RideLost(lastMove.transportBoard.ride, on != nullptr, on ? on->GetEntry() : 0))
            return RecoverLostRide(ai, lastMove);
        KeepRideTail(lastMove);
        TravelPath ridePath = lastMove.lastPath;
        PathNodePoint const rideDock = ridePath.getPath().front();
        PathNodePoint const rideExit = ridePath.getPath().size() < 2 ? rideDock : *std::next(ridePath.getPath().begin());
        transport_edge::State* edge = nullptr;
        if (sPlayerbotAIConfig.pathTransportEdgeTrace)   // twow-repo#342 (S1): aboard a fixed ride, the stored episode key
            edge = TransportEdgeFor(bot, lastMove.transportEdge, ridePath.getPath(), 0, false);
        transport_board::BotState* const board = BoardFor(ai, ridePath.getPath(), 0, false);
        if (!UseTransport(ai, rideDock.entry, rideDock.point, rideExit.point, sPlayerbotAIConfig.transportTeleportType > 0, edge, board))
            return true;
        if (board && board->exited)   // the fixed ride ended; its run end leaves the stored path
            EndFixedRide(lastMove, rideDock.entry);
        return false;
    }

    // Check if we need to resume transport journey
    if (!lastMove.lastTransportEntry)
        return false;

    GenericTransport* transport = bot->GetTransport();

    if (!transport || transport->GetEntry() != lastMove.lastTransportEntry || lastMove.lastPath.getPath().front().type != PathNodeType::NODE_TRANSPORT || lastMove.lastPath.getPath().front().entry != lastMove.lastTransportEntry)
    {
        lastMove.lastTransportEntry = 0;
        return false;
    }

    TravelPath path = lastMove.lastPath;

    if(!path.UpcommingSpecialMovement(bot, 0.0f, bot->GetTransport()))
        return false;

    PathNodePoint dockPoint = path.getPath().front();
    PathNodePoint telePoint = *std::next(path.getPath().begin());
        
    transport_edge::State* edge = nullptr;
    if (sPlayerbotAIConfig.pathTransportEdgeTrace)   // twow-repo#342 (S1): aboard, the stored episode key
        edge = TransportEdgeFor(bot, lastMove.transportEdge, path.getPath(), 0, false);

    if (!UseTransport(ai, dockPoint.entry, dockPoint.point, telePoint.point, sPlayerbotAIConfig.transportTeleportType > 0, edge))
        return true;

    lastMove.lastTransportEntry = 0;
    return false;
}

TravelPath MovementAction::ResolveMovePath(const WorldPosition& startPosition, const WorldPosition& endPosition, Unit* mover, LastMovement& lastMove, bool* outNoRoute)
{
    float totalDistance = startPosition.distance(endPosition);
    float maxDistChange = totalDistance * 0.1f;

    // twow-repo#541 (L0, AiPlayerbot.BotUpdateTrace): path sub-phases in the engine trace - the reuse decision
    // ("M:cache hit|miss <reason> backDist=<yd>"), the node route ("M:route <us> pairs=<n>"), the navmesh path
    // ("M:mmap <us> pts=<n>") and a rebuilt path thrown away for the old one ("M:keep last"). This is the live
    // route of every MoveTo (MoveTo returns MoveTo2 at once; its older body below that return is unreachable).
    // Off: traceEngine stays null - no clock read, no distance, no entry, the same path as before.
    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteTimeTrace): the route token gets the build's phase times after pts=
    // (" d= n= a= e= s= h= b= l= x= pf="); without that switch the appended text is empty.
    ai::Engine* const traceEngine = sPlayerbotAIConfig.botUpdateTrace ? ai->GetCurrentEngine() : nullptr;

    // Last long path still leads to roughly the same destination.
    if (!lastMove.lastPath.empty() && lastMove.lastPath.getBack().distance(endPosition) < maxDistChange)
    {
        if (traceEngine)
            traceEngine->TraceNote("M:cache hit near backDist=%.0f", lastMove.lastPath.getBack().distance(endPosition));
        return lastMove.lastPath;
    }

    if (traceEngine)
    {
        if (lastMove.lastPath.empty())
            traceEngine->TraceNote("M:cache miss empty backDist=-1 max=%.0f", maxDistChange);
        else
            traceEngine->TraceNote("M:cache miss %s backDist=%.0f max=%.0f",
                lastMove.lastPath.getBack().getMapId() != endPosition.getMapId() ? "map" : "far",
                lastMove.lastPath.getBack().distance(endPosition), maxDistChange);
    }

    // twow-repo#541 (L1, AiPlayerbot.Perf.PartialPathReuse, default 0): the path last built here for the same
    // destination is used again, without a rebuild, while it is younger than PartialPathReuseMs, still the stored
    // path (same end point), the bot is on the map of the build, not on a transport and not yet at the path's end.
    // A rebuild that ends no closer to the destination is thrown away below anyway (keep-old rule), so the skipped
    // rebuild only delays a truly better path by at most PartialPathReuseMs. Every reset of lastPath or the
    // movement (clear(), setPath) and a destination change of more than maxDistChange still force a rebuild.
    // Off: no clock read, no stamp, the same rebuild as before.
    bool const pathReuse = sPlayerbotAIConfig.perfPartialPathReuse;
    if (pathReuse)
    {
        bool reuse = false;
        uint32 ageMs = 0;
        if (lastMove.pathReuseStamped && !lastMove.lastPath.empty())
        {
            WorldPosition const pathEnd = lastMove.lastPath.getBack();
            ageMs = WorldTimer::getMSTimeDiff(lastMove.pathReuseBuiltMs, WorldTimer::getMSTime());
            reuse = path_reuse::MayReuse(true,
                pathEnd.getMapId() == lastMove.pathReuseBack.getMapId() && pathEnd.distance(lastMove.pathReuseBack) < path_reuse::SameEndYards,
                lastMove.pathReuseDest.getMapId() == endPosition.getMapId() && lastMove.pathReuseDest.distance(endPosition) < maxDistChange,
                lastMove.pathReuseStartMap == startPosition.getMapId(),
                pathEnd.getMapId() == startPosition.getMapId() && startPosition.distance(pathEnd) < sPlayerbotAIConfig.targetPosRecalcDistance,
                bot->GetTransport() != nullptr,
                ageMs, sPlayerbotAIConfig.perfPartialPathReuseMs);
        }

        if (reuse)
        {
            path_reuse::hits.fetch_add(1, std::memory_order_relaxed);
            if (traceEngine)
                traceEngine->TraceNote("M:reuse hit age=%ums", ageMs);
            return lastMove.lastPath;
        }

        path_reuse::misses.fetch_add(1, std::memory_order_relaxed);
    }

    bool needsLongPath = false;
        
    if (startPosition.getMapId() != endPosition.getMapId())
        needsLongPath = true;
    else if (totalDistance > sPlayerbotAIConfig.sightDistance)
        needsLongPath = true;
#ifdef MANGOSBOT_TWO
    else if (startPosition.getMapId() == 609 && fabs(startPosition.getZ() - endPosition.getZ()) > 20.0f)
        needsLongPath = true;
#endif

    TravelPath outMovePath;
    bool noRoute = false;

    if (needsLongPath && !sTravelNodeMap.getNodes().empty() && !bot->InBattleGround())
    {
        // twow-repo#575 (PATH-01 #1): with the trace on, the search reports what it saw; a failure is logged below.
        // twow-repo#541 (L0): the engine trace reads the searched node pairs from the same detail (detail.pairs).
        path_fail::RouteFailDetail detail;
        bool const traceFail = sPlayerbotAIConfig.pathRouteFailDetail;
        std::uint64_t const routeStartUs = traceEngine ? ai::bot_update::NowUs() : 0;
        outMovePath = sTravelNodeMap.getFullPath(startPosition, endPosition, bot, (traceFail || traceEngine) ? &detail : nullptr); //Pathfind using nodes.
        if (traceEngine)
            traceEngine->TraceNote("M:route %lluus pairs=%u pts=%u%s", (unsigned long long)ai::bot_update::SinceUs(routeStartUs),
                detail.pairs, uint32(outMovePath.getPath().size()), route_time::FormatToken(detail.times).c_str());
        if (outMovePath.empty())
        {
            noRoute = true;
            if (traceFail)
                LogRouteFail(bot, getName(), startPosition, endPosition, detail);
        }
    }
    else
    {
        std::uint64_t const mmapStartUs = traceEngine ? ai::bot_update::NowUs() : 0;
        std::vector<WorldPosition> path = startPosition.getPathTo(endPosition, bot); //Navemesh pathfinding only.
        if (traceEngine)
            traceEngine->TraceNote("M:mmap %lluus pts=%u", (unsigned long long)ai::bot_update::SinceUs(mmapStartUs), uint32(path.size()));

        outMovePath.addPath(path);
    }

    if (!lastMove.lastPath.empty() && !outMovePath.empty() && lastMove.lastPath.getBack().distance(endPosition) <= outMovePath.getBack().distance(endPosition))
    {
        outMovePath = lastMove.lastPath;
        if (traceEngine)
            traceEngine->TraceNote("M:keep last");
    }

    if (outMovePath.empty())
        outMovePath.addPoint(endPosition);

    // twow-repo#541 (L1): stamp the path that MoveTo2 stores as lastPath next (also a kept old path: the rebuild just
    // ran and was not better, so the next one is due PartialPathReuseMs from now). twow-repo#575 (PATH-01 #3): not
    // when no node route was found - the result is only the target point, and reusing it would skip the
    // HonestRouteFail answer and the L1b route-fail cooldown, which already make the next try cheap.
    if (pathReuse && !noRoute)
    {
        lastMove.pathReuseStamped = true;
        lastMove.pathReuseDest = endPosition;
        lastMove.pathReuseBack = outMovePath.getBack();
        lastMove.pathReuseStartMap = startPosition.getMapId();
        lastMove.pathReuseBuiltMs = WorldTimer::getMSTime();
    }

    if (outNoRoute)
        *outNoRoute = noRoute;

    return outMovePath;
}

bool MovementAction::HandleSpecialMovement(TravelPath& path)
{
    PathNodePoint currentPoint = path.getPath().front();
    PathNodePoint nextPoint;
    if (path.getPath().size() > 1)
        nextPoint = *std::next(path.getPath().begin());

    //Game object portals
    if (currentPoint.type == PathNodeType::NODE_STATIC_PORTAL && currentPoint.entry)
    {
        GameObjectInfo const* goInfo = sGOStorage.LookupEntry<GameObjectInfo>(currentPoint.entry);
        if (!goInfo || goInfo->type != GAMEOBJECT_TYPE_SPELLCASTER)
            return false;

        uint32 spellId = goInfo->spellcaster.spellId;
        const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);

        if (pSpellInfo->EffectTriggerSpell[0])
            pSpellInfo = sServerFacade.LookupSpellInfo(pSpellInfo->EffectTriggerSpell[0]);

        bool hasTeleportEffect = pSpellInfo->Effect[0] == SPELL_EFFECT_TELEPORT_UNITS || pSpellInfo->Effect[1] == SPELL_EFFECT_TELEPORT_UNITS || pSpellInfo->Effect[2] == SPELL_EFFECT_TELEPORT_UNITS;
        if (!hasTeleportEffect)
            return false;

        if (bot->IsMounted())
        {
            if (bot->IsFlying() && WorldPosition(bot).currentHeight() > 10.0f)
                return false;
            ai->Unmount();
        }

        std::list<ObjectGuid> gos = *context->GetValue<std::list<ObjectGuid>>("nearest game objects");
        for (auto i = gos.begin(); i != gos.end(); ++i)
        {
            GameObject* go = ai->GetGameObject(*i);
            if (!go || go->GetEntry() != currentPoint.entry)
                continue;

            if (!bot->GetGameObjectIfCanInteractWith(go->GetObjectGuid(), MAX_GAMEOBJECT_TYPE))
                continue;

            ai->UseGameObjectDirect(*i);   // Hotfix 8.8 (#474)
            return true;
        }

        return false;
    }

    if (currentPoint.type == PathNodeType::NODE_AREA_TRIGGER)
    {
        if (currentPoint.entry)
            AI_VALUE(LastMovement&, "last area trigger").lastAreaTrigger = currentPoint.entry;
        else
            return bot->TeleportTo(nextPoint.point.getMapId(), nextPoint.point.getX(), nextPoint.point.getY(), nextPoint.point.getZ(), nextPoint.point.getO(), 0) ? true : false;
    }

    //We are getting 'on' transport.
    if (nextPoint.type == PathNodeType::NODE_TRANSPORT)
    {
        transport_edge::State* edge = nullptr;
        if (sPlayerbotAIConfig.pathTransportEdgeTrace)   // twow-repo#342 (S1)
            edge = TransportEdgeFor(bot, TransportEdgeState(ai), path.getPath(), 1, false);
        transport_board::BotState* const board = BoardFor(ai, path.getPath(), 1, true);   // twow-repo#342 (S3b-1): nullptr unless the fix is on; a walker
        bool usedTransport = UseTransport(ai, nextPoint.entry, nextPoint.point, WorldPosition(), sPlayerbotAIConfig.transportTeleportType > 0, edge, board);
        if (!usedTransport && !bot->GetTransport() && sPlayerbotAIConfig.pathTaxiTrace)   // twow-repo#575 (PATH-01 b)
            LogTransportWait(bot, nextPoint.entry, nextPoint.point);
        if (!usedTransport && !bot->GetTransport())   // twow-repo#342 ABBA-1 §6: the dock wait pauses PosStuck (PosStuckPolicy.h)
            AI_VALUE(LastMovement&, "last movement").transportWaitMs = WorldTimer::getMSTime();

        uint32 lastTransportEntry = 0;

        if (usedTransport)
            AI_VALUE(LastMovement&, "last movement").lastTransportEntry = nextPoint.entry;

        WaitForReach(1000.0f);
        return true;
    }

    if (currentPoint.type == PathNodeType::NODE_TRANSPORT)
    {
        transport_edge::State* edge = nullptr;
        if (sPlayerbotAIConfig.pathTransportEdgeTrace)   // twow-repo#342 (S1)
            edge = TransportEdgeFor(bot, TransportEdgeState(ai), path.getPath(), 0, false);
        transport_board::BotState* const board = BoardFor(ai, path.getPath(), 0, true);   // twow-repo#342 (S3b-1): nullptr unless the fix is on; a walker
        bool usedTransport = UseTransport(ai, currentPoint.entry, currentPoint.point, nextPoint.point, sPlayerbotAIConfig.transportTeleportType > 0, edge, board);
        if (!usedTransport && !bot->GetTransport() && sPlayerbotAIConfig.pathTaxiTrace)   // twow-repo#575 (PATH-01 b)
            LogTransportWait(bot, currentPoint.entry, currentPoint.point);
        if (!usedTransport && !bot->GetTransport())   // twow-repo#342 ABBA-1 §6: the dock wait pauses PosStuck (PosStuckPolicy.h)
            AI_VALUE(LastMovement&, "last movement").transportWaitMs = WorldTimer::getMSTime();

        uint32 lastTransportEntry = 0;

        if (!usedTransport)
        {
            if (bot->GetTransport())
                lastTransportEntry = nextPoint.entry;
        }
        else
        {
            if (board && board->exited)   // twow-repo#342 (S3b-1): a fixed ride ended (the bot is placed): no second teleport
            {
                EndFixedRide(AI_VALUE(LastMovement&, "last movement"), currentPoint.entry);
                return true;
            }
            if (!bot->GetTransport())
                return bot->TeleportTo(nextPoint.point.getMapId(), nextPoint.point.getX(), nextPoint.point.getY(), nextPoint.point.getZ(), nextPoint.point.getO(), 0) ? true : false;

            lastTransportEntry = nextPoint.entry;
        }

        if (lastTransportEntry)
            AI_VALUE(LastMovement&, "last movement").lastTransportEntry = lastTransportEntry;

        WaitForReach(1000.0f);
        return true;
    }

    if (nextPoint.type == PathNodeType::NODE_FLIGHTPATH && nextPoint.entry)
        return UseTaxi(ai, nextPoint.entry, true) ? true : false;

    if (nextPoint.type == PathNodeType::NODE_TELEPORT && nextPoint.entry)
    {
        bool canCastNow = !bot->IsFlying() || WorldPosition(bot).currentHeight() < 10.0f;
        uint32 const reactDelay = sPlayerbotAIConfig.reactDelay;

        // twow-repo#333 finding 4 (TeleportCastPolicy.h): a hearthstone or teleport the bot already prepares is waited for -
        // failing the step reset the path, ran the move retries out, and the next movement interrupted the cast. HoldFor arms
        // the watch that ends the hold when the spell stops PREPARING (PlayerbotAI::UpdateAI).
        if (teleport_cast::PreparedWaitMs(bot, nextPoint.entry, reactDelay))
        {
            SetDuration(teleport_cast::HoldFor(ai, bot, nextPoint.entry, reactDelay));
            return true;
        }

        if (nextPoint.entry == 8690) // Hearthstone
        {
            if (AI_VALUE2(bool, "action useful", "hearthstone") && canCastNow)
            {
                if (!ai->DoSpecificAction("hearthstone", Event("move action"), true))
                    return false;
                // twow-repo#333 finding 4: hold for the started cast; the engine sets the AI wait to this action's duration.
                SetDuration(teleport_cast::HoldFor(ai, bot, nextPoint.entry, reactDelay));
                return true;
            }
        }
        else if (sServerFacade.IsSpellReady(bot, nextPoint.entry) && canCastNow && AI_VALUE2(uint32, "has reagents for", nextPoint.entry) > 0)
        {
            if (AI_VALUE2(uint32, "current mount speed", "self target"))
            {
                ai->Unmount();
#ifdef MANGOSBOT_TWO
                return false;
#endif
            }

            ai->RemoveShapeshift();

            if (ai->DoSpecificAction("cast", Event("rpg action", chat->formatWorldobject(bot) + " " + std::to_string(nextPoint.entry)), true))
            {
                // twow-repo#333 finding 4: hold for the started cast.
                SetDuration(teleport_cast::HoldFor(ai, bot, nextPoint.entry, reactDelay));
                return true;
            }
        }

        AI_VALUE(LastMovement&, "last movement").setPath(TravelPath());
        return false;
    }

    return false;
}

void MovementAction::UpdateFlyingState(
    WorldPosition& movePosition,
    float totalDistance,
    float originalZ,
    float maxDist,
    bool isWalking)
{
#ifndef MANGOSBOT_ZERO
    bool isFly = bot->IsFlying();
    bool isFar = false;
    bool needFly = false;
    bool needLand = false;

    // Ascend when the next walking waypoint is far and in clear LOS overhead.
    if (totalDistance > maxDist && isWalking)
    {
        isFar = true;
        needFly = true;

        Position pos = bot->GetPosition();
#ifdef MANGOSBOT_TWO
        if (!bot->GetMap()->IsInLineOfSight(pos.x, pos.y, pos.z + 100.f, movePosition.getX(), movePosition.getY(), movePosition.getZ() + 100.f, bot->GetPhaseMask(), true))
#else
        if (!bot->GetMap()->IsInLineOfSight(pos.x, pos.y, pos.z + 100.f, movePosition.getX(), movePosition.getY(), movePosition.getZ() + 100.f, true))
#endif
            needFly = false;

        if (needFly)
        {
            if (const TerrainInfo* terrain = bot->GetTerrain())
            {
                float destHeight = terrain->GetHeightStatic(movePosition.getX(), movePosition.getY(), movePosition.getZ());
                float destGround = terrain->GetWaterOrGroundLevel(movePosition.getX(), movePosition.getY(), movePosition.getZ(), destHeight);

                float botHeight = terrain->GetHeightStatic(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                float botGround = terrain->GetWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), botHeight);

                // Fly up if the ground isn't blocking the path (skip tunnels).
                if (totalDistance > maxDist && destGround <= movePosition.getZ())
                    movePosition.setZ(std::min(std::max(destGround, botGround) + 100.0f,
                        std::max(movePosition.getZ() + 10.0f, bot->GetPositionZ() + 10.0f)));
                else
                    movePosition.setZ(std::max(std::max(destGround, botGround), bot->GetPositionZ() - 10.0f));
            }
        }
    }

    // Ascend toward a raised destination even when not far (e.g. ledge above).
    if (!isFar && !isFly && originalZ > bot->GetPositionZ() && (originalZ - bot->GetPositionZ()) > 5.0f)
        needFly = true;

    // Descend when close to the ground-level destination.
    if (!isFar && isFly)
    {
        if (const TerrainInfo* terrain = bot->GetTerrain())
        {
            float height = terrain->GetHeightStatic(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
            float ground = terrain->GetWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), height);
            if (bot->GetPositionZ() > originalZ && (bot->GetPositionZ() - originalZ < 5.0f) && (fabs(originalZ - ground) < 5.0f))
                needLand = true;
        }
    }

    // Apply FLYING flags.
    if (needFly && !isFly)
    {
        WorldPacket data(SMSG_SPLINE_MOVE_SET_FLYING, 9);
        data << bot->GetPackGUID();
        bot->SendMessageToSet(data, true);

        if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
        if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING2);
#endif
        if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
            bot->m_movementInfo.AddMovementFlag(MOVEFLAG_LEVITATING);
    }

    // Remove FLYING flags on landing.
    if (needLand)
    {
        WorldPacket data(SMSG_SPLINE_MOVE_UNSET_FLYING, 9);
        data << bot->GetPackGUID();
        bot->SendMessageToSet(data, true);

        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING2);
#endif
        if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
            bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_LEVITATING);
    }
#endif // !MANGOSBOT_ZERO
}

void MovementAction::DispatchMovement(TravelPath movePath, bool generatePath, bool masterWalking)
{
    MotionMaster& mm = *bot->GetMotionMaster();

    mm.Clear();

    ForcedMovement moveMode = masterWalking ? FORCED_MOVEMENT_WALK : FORCED_MOVEMENT_RUN;
#ifndef MANGOSBOT_ZERO
    if (bot->IsFlying())
        moveMode = FORCED_MOVEMENT_FLIGHT;
#endif

    std::vector<WorldPosition> path = movePath.getPointPath();

    bool const pointMove = !generatePath || !bot->IsFreeFlying();
    // twow-repo#592 (PATH-02 A20, AiPlayerbot.Perf.DispatchPrecomputedPath, default 0): the MovePoint below searches a core
    // path that MovePath replaces right away. On, the MovePoint comes after the path is final and takes it as its spline
    // (MotionMaster::MovePoint with a PointsArray): same generator, same final spline, one path search and two spline
    // launches less per dispatch. Fewer than 2 points (MovePath would do nothing): the MovePoint as before.
#ifdef MANGOSBOT_ZERO
    bool const precomputedPath = pointMove && sPlayerbotAIConfig.perfDispatchPrecomputedPath;
    WorldPosition const pointTarget = path.back();   // the MovePoint target as before: the end of the path before the hazard pass
#else
    bool const precomputedPath = false;
#endif
    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteTimeTrace): dispatch_* in [RouteTime] times the MovePoint (with
    // generatePath: the core path search; with A20 on: the MovePoint that takes the built path), per level band.
    bool const timeDispatch = generatePath && sPlayerbotAIConfig.perfRouteTimeTrace;

    if (pointMove && !precomputedPath)
    {
        WorldPosition movePosition = path.back();

        // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteTimeTrace): with generatePath this MovePoint runs a core path search
        // (MOVE_PATHFINDING) that MovePath below replaces right away (CLI audit A20); dispatch_* in [RouteTime].
        std::uint64_t const dispatchStartUs = timeDispatch ? ai::bot_update::NowUs() : 0;

#ifdef MANGOSBOT_ZERO
        // Tortoise's MovePoint signature is (id, x, y, z, options, speed, orientation),
        // NOT cmangos's (id, x, y, z, ForcedMovement, bool generatePath). The ported call
        // below used to pass `moveMode` into `options` and the `generatePath` bool into the
        // `speed` float — so generatePath==true set the velocity to 1.0 yd/s, making bots
        // crawl slower than walking. Translate the intent into proper MoveOptions instead and
        // leave speed at its default so it is derived from the run/walk movement flags.
        uint32 moveOptions = (moveMode == FORCED_MOVEMENT_WALK) ? MOVE_WALK_MODE : MOVE_RUN_MODE;
        if (generatePath)
            moveOptions |= MOVE_PATHFINDING;
        mm.MovePoint(movePosition.getMapId(),
            movePosition.getX(),
            movePosition.getY(),
            movePosition.getZ(),
            moveOptions);
#else
        mm.MovePoint(movePosition.getMapId(),
            Position(movePosition.getX(), movePosition.getY(), movePosition.getZ(), 0.f),
            moveMode,
            bot->IsFlying() ? bot->GetSpeed(MOVE_FLIGHT) : 0.f,
            bot->IsFlying());
#endif
        if (timeDispatch)
            route_time::Global().AddDispatch(ai::bot_update::SinceUs(dispatchStartUs), route_time::LevelBand(bot->GetLevel()));
    }

    GeneratePathAvoidingHazards(path);

    std::vector<G3D::Vector3> pointPath = WorldPosition().toPointsArray(path);
    float size = WorldPosition().getPathLength(path);

    bool usePath = true;

    if (usePath)
    {
        bool normalizeZ = true;

        for (auto& p : pointPath)
        {
            if (bot->GetTransport())
                bot->GetTransport()->CalculatePassengerPosition(p.x, p.y, p.z);
            bot->UpdateAllowedPositionZ(p.x, p.y, p.z);
            if (bot->GetTransport())
                bot->GetTransport()->CalculatePassengerOffset(p.x, p.y, p.z);
        }

#ifdef MANGOSBOT_ZERO
        if (precomputedPath)
        {
            // A20: the MovePoint of the block above, now with the final path as its spline. Target, id and options stay
            // as they were (MOVE_PATHFINDING too, for a re-init after a speed change); the spline gets MovePath's
            // settings (no fly, run). Fewer than 2 points: the MovePoint as before, MovePath would do nothing.
            std::uint64_t const dispatchStartUs = timeDispatch ? ai::bot_update::NowUs() : 0;
            uint32 moveOptions = (moveMode == FORCED_MOVEMENT_WALK) ? MOVE_WALK_MODE : MOVE_RUN_MODE;
            if (generatePath)
                moveOptions |= MOVE_PATHFINDING;
            if (pointPath.size() >= 2)
                mm.MovePoint(pointTarget.getMapId(), pointTarget.getX(), pointTarget.getY(), pointTarget.getZ(), moveOptions,
                    pointPath, false, false);
            else
                mm.MovePoint(pointTarget.getMapId(), pointTarget.getX(), pointTarget.getY(), pointTarget.getZ(), moveOptions);
            if (timeDispatch)
                route_time::Global().AddDispatch(ai::bot_update::SinceUs(dispatchStartUs), route_time::LevelBand(bot->GetLevel()));
            WaitForReach(size);
            return;
        }
#endif

#ifndef MANGOSBOT_TWO
        mm.MovePath(pointPath, moveMode, false, false);
#else
        mm.MovePath(pointPath, moveMode, false);
#endif
    }
    else
    {
        WorldPosition movePosition = path.back();

#ifdef MANGOSBOT_ZERO
        // Tortoise's MovePoint signature is (id, x, y, z, options, speed, orientation),
        // NOT cmangos's (id, x, y, z, ForcedMovement, bool generatePath). The ported call
        // below used to pass `moveMode` into `options` and the `generatePath` bool into the
        // `speed` float — so generatePath==true set the velocity to 1.0 yd/s, making bots
        // crawl slower than walking. Translate the intent into proper MoveOptions instead and
        // leave speed at its default so it is derived from the run/walk movement flags.
        uint32 moveOptions = (moveMode == FORCED_MOVEMENT_WALK) ? MOVE_WALK_MODE : MOVE_RUN_MODE;
        if (generatePath)
            moveOptions |= MOVE_PATHFINDING;
        mm.MovePoint(movePosition.getMapId(),
            movePosition.getX(),
            movePosition.getY(),
            movePosition.getZ(),
            moveOptions);
#else
        mm.MovePoint(movePosition.getMapId(),
            Position(movePosition.getX(), movePosition.getY(), movePosition.getZ(), 0.f),
            moveMode,
            bot->IsFlying() ? bot->GetSpeed(MOVE_FLIGHT) : 0.f,
            bot->IsFlying());
#endif
    }
    WaitForReach(size);
}

// twow-repo#592 (PATH-02 diag, AiPlayerbot.Perf.RouteTimeTrace): one reason per dispatch, against the bot's previous
// dispatch (route_time::ClassifyDispatch); the bot's own record, written only with the trace on.
void MovementAction::CountDispatchReason(WorldPosition const& startPos, WorldPosition const& endPos, LastMovement& lastMove)
{
    bool const sameMap = lastMove.dispatchSet && lastMove.dispatchTarget.getMapId() == endPos.getMapId();
    float const targetMoved = sameMap ? lastMove.dispatchTarget.distance(endPos) : 0.0f;
    float const moved = lastMove.dispatchFrom.getMapId() == startPos.getMapId() ? lastMove.dispatchFrom.distance(startPos) : route_time::RetryYards;
    route_time::Global().AddDispatchReason(route_time::ClassifyDispatch(inFollow, lastMove.dispatchSet, sameMap, targetMoved, moved));
    lastMove.dispatchSet = true;
    lastMove.dispatchTarget = endPos;
    lastMove.dispatchFrom = startPos;
}


Unit* MovementAction::GetMover(Player* bot)
{
#ifdef MANGOSBOT_TWO
    if (TransportInfo* transportInfo = bot->GetTransportInfo())
    {
        if (transportInfo->IsOnVehicle())
        {
            Unit* vehicle = (Unit*)transportInfo->GetTransport();
            if (vehicle && vehicle->GetVehicleInfo())
            {
                VehicleSeatEntry const* seat = vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat());
                if (!seat || !seat->HasFlag(SEAT_FLAG_CAN_CONTROL))
                    return bot;
            }
            return vehicle;
        }
    }
#endif
    return bot;
}

bool MovementAction::MoveTo2(const WorldPosition& endPos, bool idle, bool react, bool noPath, bool ignoreEnemyTargets)
{
    partialNoopHit = false;

    if (!endPos.isValid())
        return false;

    UpdateMovementState();

    if (!ai->CanMove())
        return false;

    Unit* mover = GetMover(bot);

    LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");

    bool detailedMove = ai->AllowActivity(DETAILED_MOVE_ACTIVITY, true);
    if (!detailedMove && lastMove.nextTeleport)
    {
        time_t now = time(0);
        if (lastMove.nextTeleport > now)
        {
            SetDuration((lastMove.nextTeleport - now) * 1000);
            return true;
        }
    }
    else
        lastMove.nextTeleport = 0;

    if (WaitForTransport())
        return true;

    // Hotfix 8.33a (twow-repo#544): RosterFarMove - no route at all for a far move nobody watches.
    // The bot waits the walking time (capped below the turn-in stall window) and then appears at
    // the target; a player at either end, a real master or combat (detailedMove) keeps the route.
    if (!detailedMove && sPlayerbotAIConfig.rosterFarMove && endPos.getMapId() == bot->GetMapId() && !bot->GetTransport())
    {
        WorldPosition const farStart(bot);
        float const farDistance = farStart.distance(endPos);
        far_move::Counters& counters = far_move::SharedCounters();
        // Hotfix 8.36: a target without a safe arrival point is walked until the target changes.
        bool const declined = lastMove.farMoveDeclinedSet &&
            lastMove.farMoveDeclined.getMapId() == endPos.getMapId() && lastMove.farMoveDeclined.distance(endPos) <= far_move::SameTargetYards &&
            far_move::DeclineActive(uint64(lastMove.farMoveDeclinedUntil), uint64(time(nullptr)));   // twow-repo#601 cand4-B: an ArriveSafe decline lapses
        if (farDistance > sPlayerbotAIConfig.reactDistance && !declined && !ai->HasPlayerNearby(farStart) && !ai->HasPlayerNearby(endPos) &&
            !(sPlayerbotAIConfig.rosterFarMoveWatchRoute && FarMoveRouteWatched(farStart, endPos)))
        {
            time_t const now = time(nullptr);
            far_move::Step const step = far_move::Next(uint64(now), uint64(lastMove.farMoveAt),
                lastMove.farMoveAt && lastMove.farMoveTarget.distance(endPos) <= far_move::SameTargetYards);
            if (counters.LogDue(uint64(now)))
            {
                uint32 const started = counters.started.exchange(0, std::memory_order_relaxed);
                uint32 const retargeted = counters.retargeted.exchange(0, std::memory_order_relaxed);
                uint32 const arrived = counters.arrived.exchange(0, std::memory_order_relaxed);
                uint32 const watched = counters.watched.exchange(0, std::memory_order_relaxed);
                uint32 const arriveAlt = counters.arriveAlt.exchange(0, std::memory_order_relaxed);
                uint32 const arriveWalk = counters.arriveWalk.exchange(0, std::memory_order_relaxed);
                uint32 const arriveDeaths = counters.arriveDeaths.exchange(0, std::memory_order_relaxed);
                // twow-repo#601 (CLI-PATH ArriveSafe A/B, 28.10.2026): cohort B's share; read apart from the totals, so one minute
                // may shift a count to the next - sums over a window are exact.
                uint32 const arrivedB = counters.arrivedB.exchange(0, std::memory_order_relaxed);
                uint32 const arriveDeathsB = counters.arriveDeathsB.exchange(0, std::memory_order_relaxed);
                if (started || retargeted || arrived || watched || arriveAlt || arriveWalk || arriveDeaths || arrivedB || arriveDeathsB)
                {
                    // twow-repo#601 cand4-B (AiPlayerbot.RosterFarMove.ArriveSafe): with the switch the line carries the arrival check
                    // (checked / kept / shifted / unsafe / unchecked and its cost); off, the same line as before.
                    std::string safe;
                    if (sPlayerbotAIConfig.rosterFarMoveArriveSafe)
                    {
                        far_move::ArriveSafeCounters& s = far_move::SharedArriveSafeCounters();
                        // the outcomes before checked (the writer counts checked first), so kept + shifted + unsafe <= checked
                        uint32 const kept = s.kept.exchange(0, std::memory_order_relaxed);
                        uint32 const shifted = s.shifted.exchange(0, std::memory_order_relaxed);
                        uint32 const unsafe = s.unsafe.exchange(0, std::memory_order_relaxed);
                        uint32 const checked = s.checked.exchange(0, std::memory_order_relaxed);
                        uint32 const unchecked = s.unchecked.exchange(0, std::memory_order_relaxed);
                        uint64 const checkUs = s.checkUs.exchange(0, std::memory_order_relaxed);
                        uint32 const calls = checked + unchecked;
                        char buf[200];
                        snprintf(buf, sizeof(buf), " safe_checked=%u safe_kept=%u safe_shifted=%u safe_unsafe=%u safe_unchecked=%u check_us_avg=%u check_us_max=%u",
                            checked, kept, shifted, unsafe, unchecked, calls ? uint32(checkUs / calls) : 0u,
                            s.checkUsMax.exchange(0, std::memory_order_relaxed));
                        safe = buf;
                    }
                    // twow-repo#601 cand4 lever (ii) (RosterFarMove.LevelGuard): the target-choice guard's counts of this minute.
                    if (sPlayerbotAIConfig.rosterFarMoveLevelGuard)
                    {
                        ai::level_guard::Counters& g = ai::level_guard::SharedCounters();
                        char buf[96];
                        snprintf(buf, sizeof(buf), " guard_checked=%u guard_skip=%u guard_skip_b=%u",
                            g.checked.exchange(0, std::memory_order_relaxed), g.skip.exchange(0, std::memory_order_relaxed),
                            g.skipB.exchange(0, std::memory_order_relaxed));
                        safe += buf;
                        // twow-repo#575 / #703 item 5: the sub-keys' mechanism counts, each only with its key on (the line is
                        // unchanged with both 0)
                        if (sPlayerbotAIConfig.rosterFarMoveLevelGuardZWindow)
                        {
                            snprintf(buf, sizeof(buf), " guard_zfiltered=%u", g.zFiltered.exchange(0, std::memory_order_relaxed));
                            safe += buf;
                        }
                        if (sPlayerbotAIConfig.rosterFarMoveLevelGuardSkipHarmless)
                        {
                            snprintf(buf, sizeof(buf), " guard_eventfiltered=%u", g.eventFiltered.exchange(0, std::memory_order_relaxed));
                            safe += buf;
                        }
                    }
                    sLog.outBasic("[FarMove] started=%u retargeted=%u arrived=%u watched=%u arrive_alt=%u arrive_walk=%u arrive_deaths=%u arrived_b=%u arrive_deaths_b=%u%s",
                        started, retargeted, arrived, watched, arriveAlt, arriveWalk, arriveDeaths, arrivedB, arriveDeathsB, safe.c_str());
                }
            }

            if (step == far_move::Step::Start)
            {
                // Hotfix 8.36: the trip ends ArriveBackYards before the target (navmesh ground, no
                // danger-map cell); else a second point further back; else the bot walks.
                WorldPosition arrive = endPos;
                bool useArrive = true;
                // twow-repo#575 M-c (Path.IslandGuard): what the island check did for the point that is used (the snap= field at the arrival)
                ai::island::ArrivalCheck islandCheck;
                if (sPlayerbotAIConfig.rosterFarMoveArriveBackYards > 0.0f)
                {
                    bool found = FarMoveArrivalPoint(bot, farStart, endPos, sPlayerbotAIConfig.rosterFarMoveArriveBackYards, arrive, &islandCheck);
                    if (!found)
                        islandCheck = ai::island::ArrivalCheck();
                    if (!found && FarMoveArrivalPoint(bot, farStart, endPos, far_move::ArriveAltYards, arrive, &islandCheck))
                    {
                        found = true;
                        counters.arriveAlt.fetch_add(1, std::memory_order_relaxed);
                    }
                    if (!found)
                    {
                        counters.arriveWalk.fetch_add(1, std::memory_order_relaxed);
                        lastMove.farMoveDeclined = endPos;
                        lastMove.farMoveDeclinedSet = true;
                        lastMove.farMoveDeclinedUntil = 0;   // twow-repo#601 cand4-B: the 8.36 decline holds until the target changes
                        lastMove.farMoveAt = 0;
                        useArrive = false;
                    }
                }

                if (useArrive)
                {
                    // Hotfix 8.33b: a pending far move is only replaced by another far target; started
                    // counts fresh trips, retargeted the replaced ones (target re-chosen elsewhere).
                    if (lastMove.farMoveAt)
                        counters.retargeted.fetch_add(1, std::memory_order_relaxed);
                    else
                        counters.started.fetch_add(1, std::memory_order_relaxed);
                    lastMove.farMoveTarget = endPos;
                    lastMove.farMoveArrive = arrive;
                    lastMove.farMoveArriveSet = true;
                    lastMove.farMoveIslandSnap = uint8(islandCheck.snap);
                    lastMove.farMoveIslandSnapDistance = islandCheck.distance;
                    lastMove.farMoveIslandPolys = islandCheck.polys;
                    lastMove.farMoveAt = now + far_move::WaitSeconds(farStart.distance(arrive), bot->GetSpeed(MOVE_RUN));
                    if (mover == bot)
                        ai->StopMoving();
                    SetDuration(std::min<uint32>(uint32(lastMove.farMoveAt - now), 10) * IN_MILLISECONDS);
                    return true;
                }
            }
            else if (step == far_move::Step::Wait)
            {
                SetDuration(std::min<uint32>(uint32(lastMove.farMoveAt - now), 10) * IN_MILLISECONDS);
                return true;
            }
            else
            {
                // twow-repo#601 cand4-B (AiPlayerbot.RosterFarMove.ArriveSafe, FarMovePolicy.h): the arrival point (ArriveBackYards > 0)
                // is checked now, right before the teleport - a point where creatures would attack the bot at once is given up for
                // one further back.
                bool walkRest = false;
                if (lastMove.farMoveArriveSet && ai::cohort::Applies(sPlayerbotAIConfig.rosterFarMoveArriveSafe, bot->GetGUIDLow()))
                    lastMove.farMoveArrive = SafeFarMoveArrival(bot, farStart, endPos, lastMove.farMoveArrive, walkRest);
                WorldPosition const arrive = lastMove.farMoveArriveSet ? lastMove.farMoveArrive : endPos;
                // twow-repo#575 M-c (Path.IslandGuard): the island check of the point chosen at the start; an ArriveSafe shift above
                // keeps it (the shifted point went through FarMoveArrivalPoint too, but is not described here). Read once, then reset.
                ai::island::ArrivalSnap const islandSnap = lastMove.farMoveArriveSet ?
                    ai::island::ArrivalSnap(lastMove.farMoveIslandSnap) : ai::island::ArrivalSnap::Unchecked;
                float const islandSnapDistance = lastMove.farMoveIslandSnapDistance;
                uint32 const islandPolys = lastMove.farMoveIslandPolys;
                lastMove.farMoveIslandSnap = uint8(ai::island::ArrivalSnap::Unchecked);
                lastMove.farMoveIslandSnapDistance = 0.0f;
                lastMove.farMoveIslandPolys = 0;
                lastMove.farMoveArriveSet = false;
                lastMove.clear();
                lastMove.farMoveAt = 0;
                if (walkRest)
                {
                    // the bot walks the rest to this target and pulls on its own; the decline lapses after ArriveSafeDeclineSeconds, so
                    // a bot that died there far-moves to the same target again after its corpse run
                    lastMove.farMoveDeclined = endPos;
                    lastMove.farMoveDeclinedSet = true;
                    lastMove.farMoveDeclinedUntil = now + far_move::ArriveSafeDeclineSeconds;
                }
                counters.arrived.fetch_add(1, std::memory_order_relaxed);
                if (ai::cohort::InB(bot->GetGUIDLow()))
                    counters.arrivedB.fetch_add(1, std::memory_order_relaxed);
                // twow-repo#601 cand4 lever (ii) (CLI-PATH 31.10.2026): with ActivityTrace one line per far-move arrival - the
                // per-bot arrival counts for the bot-cluster CI and the trip behind it (origin=travel: the travel target is this
                // trip's target; other: a MoveTo the target choice and its guard never saw). Log only.
                if (sPlayerbotAIConfig.activityTrace)
                {
                    TravelTarget* travelTarget = AI_VALUE(TravelTarget*, "travel target");
                    WorldPosition const* travelPos = travelTarget ? travelTarget->GetPosition() : nullptr;
                    TravelDestination const* travelDest = travelTarget ? travelTarget->GetDestination() : nullptr;
                    bool const fromTravel = travelPos && travelDest && travelPos->getMapId() == endPos.getMapId() &&
                        travelPos->distance(endPos) <= far_move::ArriveTraceTravelYards;
                    QuestTravelDestination const* questDest = fromTravel ? dynamic_cast<QuestTravelDestination const*>(travelDest) : nullptr;
                    // twow-repo#575 M-c (Path.IslandGuard): " snap=none|island>main|island>none snap_d= comp=" only when the switch
                    // checked this bot's point; otherwise the line is unchanged.
                    char islandField[96] = "";
                    if (islandSnap != ai::island::ArrivalSnap::Unchecked)
                        snprintf(islandField, sizeof(islandField), " snap=%s snap_d=%.1f comp=%u", ai::island::SnapName(islandSnap),
                            islandSnapDistance, islandPolys);
                    sLog.outBasic("[FarMoveArrive] bot=%u level=%u cohort=%c purpose=%u quest=%u entry=%d map=%u tx=%.0f ty=%.0f ax=%.0f ay=%.0f far_dist=%.0f origin=%s%s",
                        bot->GetGUIDLow(), bot->GetLevel(), ai::cohort::Letter(bot->GetGUIDLow()),
                        fromTravel ? uint32(travelDest->GetPurpose()) : 0u, questDest ? questDest->GetQuestId() : 0u,
                        fromTravel ? travelDest->GetEntry() : 0, endPos.getMapId(), endPos.getX(), endPos.getY(), arrive.getX(),
                        arrive.getY(), farStart.distance(arrive), fromTravel ? "travel" : "other", islandField);
                }
                lastMove.farMoveArrivedAt = now;
                RelocSiteMark const arrivalMark(ai, bot, false, ai::replan::RelocSource::FarMoveArrival);   // R9-2 (D12)
                // twow-repo#595 P4 S0 (AiPlayerbot.Shortcut.Trace): counted only, the teleport below is unchanged.
                if (sPlayerbotAIConfig.shortcutTrace)
                    sRandomPlayerbotMgr.CountShortcut(ai::shortcut::Mech::FarMove, bot, arrive.getMapId(), arrive.getX(), arrive.getY(), arrive.getZ());
                return bot->TeleportTo(arrive.getMapId(), arrive.getX(), arrive.getY(), arrive.getZ(), farStart.getAngleTo(endPos));
            }
        }
        else if (farDistance > sPlayerbotAIConfig.reactDistance && !declined && sPlayerbotAIConfig.rosterFarMoveWatchRoute &&
            !ai->HasPlayerNearby(farStart) && !ai->HasPlayerNearby(endPos))
            counters.watched.fetch_add(1, std::memory_order_relaxed);   // a player near the route: walk visibly
    }
    // Hotfix 8.33b (v37 test realm f2: 93-223 far moves started per minute, 5-32 arrived): a short
    // move, combat or a player in view (no far branch above) no longer cancels the pending far move;
    // the walking time keeps running and the trip resumes. Only arrival or another far target end it.

    WorldPosition startPos(bot);
    float totalDistance = startPos.distance(endPos);
    float maxDistChange = totalDistance * 0.1f;

    if (totalDistance < sPlayerbotAIConfig.targetPosRecalcDistance)
    {
        if (!lastMove.lastPath.empty() && lastMove.lastPath.getBack().distance(endPos) <= totalDistance)
            lastMove.clear();

        if (mover == bot)
            ai->StopMoving();
        else
            mover->InterruptMoving(true);

        return false;
    }

    WorldPosition flyMovePosition;
    if (FlyDirect(startPos, endPos, flyMovePosition, lastMove.lastPath))
        return true;

    // twow-repo#575 A3 step 4 M-c (AiPlayerbot.Path.IslandGuard, IslandGuardPolicy.h): the fallback for a bot that already stands
    // on a navmesh micro-island - every path out of it ends partial (q959 bot 2062: 8,100 s). Before the route is built, at most
    // once per StepOffIntervalSeconds per bot: on an island with main ground within IslandStepOffYards (|dz| <= 3) in line of
    // sight, the bot moves straight onto it (no path search - there is no path from the island). Not on a transport, in water,
    // flying or with a far move pending (its arrival is snapped in FarMoveArrivalPoint). [IslandGuard] summary once a minute.
    if (sPlayerbotAIConfig.pathIslandGuard)
    {
        ai::island::Counters& islandCounters = ai::island::SharedCounters();
        time_t const islandNow = time(nullptr);
        if (islandCounters.LogDue(uint64(islandNow)))
        {
            uint32 const checked = islandCounters.checked.exchange(0, std::memory_order_relaxed);
            uint32 const island = islandCounters.island.exchange(0, std::memory_order_relaxed);
            uint32 const snapped = islandCounters.snapped.exchange(0, std::memory_order_relaxed);
            uint32 const noMain = islandCounters.noMain.exchange(0, std::memory_order_relaxed);
            uint32 const stepOff = islandCounters.stepOff.exchange(0, std::memory_order_relaxed);
            uint32 const across = islandCounters.across.exchange(0, std::memory_order_relaxed);
            uint32 const labelTiles = islandCounters.labelTiles.exchange(0, std::memory_order_relaxed);
            uint64 const labelUs = islandCounters.labelUs.exchange(0, std::memory_order_relaxed);
            islandCounters.stepOffLines.store(0, std::memory_order_relaxed);
            if (checked || stepOff || labelTiles)
                sLog.outBasic("[IslandGuard] checked=%u island=%u snapped=%u no_main=%u stepoff=%u across=%u label_tiles=%u label_us=%llu tiles=%u label_bytes=%llu",
                    checked, island, snapped, noMain, stepOff, across, labelTiles, (unsigned long long)labelUs, ai::island::LabelledTiles(),
                    (unsigned long long)islandCounters.labelBytes.load(std::memory_order_relaxed));
        }

        if (mover == bot && ai::cohort::Applies(sPlayerbotAIConfig.pathIslandGuard, bot->GetGUIDLow()) &&
            sPlayerbotAIConfig.pathIslandStepOffYards > 0.0f &&
            ai::island::StepOffAllowed(bot->GetTransport() != nullptr, bot->IsInWater() || bot->HasMovementFlag(MOVEFLAG_SWIMMING),
                bot->IsFlying(), lastMove.farMoveAt != 0, uint64(islandNow), uint64(lastMove.islandCheckAt)))
        {
            lastMove.islandCheckAt = islandNow;
            ai::island::StepOff const off = ai::island::FindStepOff(bot->GetMapId(), startPos.getX(), startPos.getY(), startPos.getZ(),
                sPlayerbotAIConfig.pathIslandMaxPolys, sPlayerbotAIConfig.pathIslandStepOffYards);
            if (off.found && bot->IsWithinLOS(off.x, off.y, off.z))
            {
                islandCounters.stepOff.fetch_add(1, std::memory_order_relaxed);
                if (islandCounters.StepOffLineAllowed())
                    sLog.outBasic("[IslandStepOff] bot=%u level=%u cohort=%c map=%u x=%.1f y=%.1f z=%.1f to_x=%.1f to_y=%.1f to_z=%.1f comp=%u d=%.1f dz=%.1f",
                        bot->GetGUIDLow(), bot->GetLevel(), ai::cohort::Letter(bot->GetGUIDLow()), bot->GetMapId(), startPos.getX(),
                        startPos.getY(), startPos.getZ(), off.x, off.y, off.z, off.polys, off.distance, off.dz);
                lastMove.clear();
                MotionMaster& mm = *bot->GetMotionMaster();
                mm.Clear();
                mm.MovePoint(bot->GetMapId(), off.x, off.y, off.z, FORCED_MOVEMENT_RUN, false);
                float const speed = std::max(1.0f, bot->GetSpeed(MOVE_RUN));
                SetDuration(std::max<uint32>(500, uint32(off.distance / speed * IN_MILLISECONDS) + 200));
                return true;
            }
        }
    }

    bool isWalking = false;

    bool noRoute = false;
    TravelPath movePath = ResolveMovePath(startPos, endPos, mover, lastMove, &noRoute);

    lastMove.setPath(movePath);

    if (movePath.empty())
        return false;

    // twow-repo#575 (QFO 41747, AiPlayerbot.Path.PartialNoop): the path ends short of the target and the bot already stands
    // at that end (navmesh island, e.g. the Tower of Azora interior). Without the switch the shortcut below leaves the bot's
    // own position, MoveTo reports success and the travel retry counter never runs; on, the move fails, so travel targets
    // count the retry, cool down and a turn-in counts as failed (#485 park), rpg targets are dropped.
    if (sPlayerbotAIConfig.pathPartialNoop && partialNoopScope && !noPath && !bot->GetTransport() && !bot->InBattleGround())
    {
        WorldPosition const pathEnd = movePath.getBack();
        bool const sameMap = pathEnd.getMapId() == startPos.getMapId() && pathEnd.getMapId() == endPos.getMapId();
        if (path_fail::IsPartialNoop(sameMap, sameMap ? startPos.distance(pathEnd) : 0.0f, sameMap ? pathEnd.distance(endPos) : 0.0f,
                sPlayerbotAIConfig.pathPartialNoopReach, sPlayerbotAIConfig.pathPartialNoopGap))
        {
            LogPartialNoop(bot, getName(), startPos, endPos, pathEnd);
            partialNoopHit = true;
            partialNoopEnd = pathEnd;
            return false;
        }
    }

    if (!bot->GetTransport())
        movePath.makeShortCut(startPos, sPlayerbotAIConfig.reactDistance, bot);

    if (movePath.empty())
    {
        lastMove.setPath(movePath);
        // twow-repo#575 (PATH-01 #3, AiPlayerbot.Path.HonestRouteFail): only the target point was left because no node
        // route was found, and it lies beyond react distance. Reporting success made the bot search again on the next
        // tick for minutes; on, the move fails, so travel targets count the retry and rpg targets are dropped. A route
        // that collapses keeps the old answer.
        if (noRoute && sPlayerbotAIConfig.pathHonestRouteFail)
        {
            path_fail::SharedCounters().honest.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        return true; // Path collapsed — will rebuild next tick.
    }


    TravelNodePathType pathType = TravelNodePathType::none;
    uint32 entry = 0;
    WorldPosition telePosition;
    bool specialMovement = movePath.UpcommingSpecialMovement(startPos, sPlayerbotAIConfig.reactDistance,bot->GetTransport());

    if (specialMovement)
        return HandleSpecialMovement(movePath);
    
    if (bot->GetTransport()) //Transports needed to be handled before now.
        return false;

    if (!movePath.empty())
    {
        lastMove.moveEvent = ai->GetLastEvent();
        lastMove.setPath(movePath);
    }

    movePath.ClipPath(ai, mover, ignoreEnemyTargets);

    if(ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
    {
        for (auto& p : movePath.getPath())
        {
            Creature* wpCreature = bot->SummonCreature(2334, p.point.getX(), p.point.getY(), p.point.getZ(), 0, TEMPSPAWN_TIMED_DESPAWN, 10000.0f);
            ai->AddAura(wpCreature, 246);
            if (p.point == movePath.getBack())
                ai->AddAura(wpCreature, 1130);
        }
    }   

    if (movePath.empty())
    {
        return false;
    }

    if (movePath.getFront().getMapId() == endPos.getMapId() && !endPos.isUnderWater())
    {
        for (auto& p : movePath.getPath())
        {
            if (p.point.isUnderWater())
            {
                p.point.setAtWaterSurface();
            }
        }
    }

    if (!react)
    {
        float fullPathDist = startPos.getPathLength(movePath.getPointPath());
        float waitDist = (totalDistance > sPlayerbotAIConfig.reactDistance) ? fullPathDist - 10.0f : fullPathDist;
        WaitForReach(waitDist);
    }

    if (bot == mover)
    {
        bot->HandleEmoteState(0);
        if (!bot->IsStandState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);

        if (bot->IsNonMeleeSpellCasted(true, false, true))
            ai->InterruptSpell(false);
    }

    if (totalDistance > sPlayerbotAIConfig.reactDistance && !detailedMove)
    {
        WorldPosition teleportPosition = movePath.getBack();
        RelocSiteMark const hopMark(ai, bot, true, ai::replan::RelocSource::Unknown);   // R9-2 (D6): a hop, no relocation
        // Only skip the walk animation via a hard teleport if nobody is
        // watching from either end -- checking just the destination let a
        // bot teleport away in full view of a player standing at its
        // current position, which reads as the bot "zooming" instantly to
        // its new spot instead of walking there.
        if (!ai->HasPlayerNearby(teleportPosition) && !ai->HasPlayerNearby(startPos))
        {
            time_t now = time(0);
            lastMove.nextTeleport = now + (time_t)MoveDelay(startPos.distance(teleportPosition));
            // twow-repo#595 P4 S0 (AiPlayerbot.Shortcut.Trace): the hop (critic C02) counted only, the teleport is unchanged.
            if (sPlayerbotAIConfig.shortcutTrace)
                sRandomPlayerbotMgr.CountShortcut(ai::shortcut::Mech::Hop, bot, teleportPosition.getMapId(), teleportPosition.getX(), teleportPosition.getY(), teleportPosition.getZ());
            return bot->TeleportTo(teleportPosition.getMapId(),
                teleportPosition.getX(),
                teleportPosition.getY(),
                teleportPosition.getZ(),
                startPos.getAngleTo(teleportPosition));
        }
    }

    bool masterWalking = false;
    if (sPlayerbotAIConfig.walkDistance)
    {
        if (Unit* master = ai->GetMaster())
        {
            if (sServerFacade.IsFriendlyTo(bot, master) && master->m_movementInfo.HasMovementFlag(MOVEFLAG_WALK_MODE) && sServerFacade.GetDistance2d(bot, master) < sPlayerbotAIConfig.walkDistance
                && ai->GetState() != BotState::BOT_STATE_COMBAT)
            {
                masterWalking = true;
            }
        }
    }

    bool generatePath = !noPath && !bot->IsFlying() && !bot->HasMovementFlag(MOVEFLAG_SWIMMING) && !bot->IsInWater() && !sServerFacade.IsUnderwater(bot);

#ifndef MANGOSBOT_ZERO
    if (bot->IsFreeFlying())
    {
        if (bot->HasMovementFlag(MOVEFLAG_SWIMMING) && startPos.isInWater() && !startPos.isUnderWater() && !endPos.isInWater())
        {
            generatePath = true;
        }

        WorldPosition movePosition = movePath.getBack();
        //Todo fix this for paths.
        UpdateFlyingState(movePosition, totalDistance, startPos.getZ(), sPlayerbotAIConfig.reactDistance, isWalking);
    }
#endif


    // DEBUG: Check for Ironforge AH roof climbing bug
    // IF Auction House is at approx -4900, -950, 500 (Military Ward)
    const float IF_AH_X = -4900.0f;
    const float IF_AH_Y = -950.0f;
    const float IF_AH_Z = 500.0f;
    const float IF_AH_MAP = 0.0f;  // Eastern Kingdoms
    const float CHECK_RADIUS = 150.0f;
    
    if (bot->GetMapId() == (uint32)IF_AH_MAP && 
        startPos.sqDistance2d(WorldPosition(0, IF_AH_X, IF_AH_Y, 0)) < CHECK_RADIUS * CHECK_RADIUS && 
        !movePath.empty())
    {
        // Calculate total XY distance and total Z change in path
        float totalXY = 0.0f;
        float totalZ = 0.0f;
        float maxZDelta = 0.0f;
        WorldPosition prevPos = startPos;
        
        for (const auto& point : movePath.getPointPath())
        {
            float dXY = sqrtf(prevPos.sqDistance2d(WorldPosition(0, point.coord_x, point.coord_y, 0)));
            float dZ = fabs(point.coord_z - prevPos.coord_z);
            totalXY += dXY;
            totalZ += dZ;
            if (dZ > maxZDelta) maxZDelta = dZ;
            prevPos = point;
        }
        
        // Check if Z change is abnormally large compared to XY (climbing through roof)
        // Normal walking should have Z/X ratio < 0.5, roof climbing can be > 2.0
        bool isAbnormalClimb = (totalZ > 5.0f && totalXY > 0.1f && totalZ / totalXY > 1.5f) || maxZDelta > 50.0f;
        
        if (isAbnormalClimb)
        {
            bool isFromLastPath = (!lastMove.lastPath.empty() && lastMove.lastPath.getPointPath().size() == movePath.getPointPath().size());
            
            sLog.outError("[BOT PATH BUG] %s near IF AH - abnormal upward path detected!", bot->GetName());
            sLog.outError("[BOT PATH BUG] Bot pos: %.1f,%.1f,%.1f (map %d). Target: %.1f,%.1f,%.1f", 
                bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetMapId(),
                movePath.getBack().coord_x, movePath.getBack().coord_y, movePath.getBack().coord_z);
            sLog.outError("[BOT PATH BUG] Path stats: %u points, XY=%.1f, Z_total=%.1f, maxZ_delta=%.1f, ratio=%.2f",
                (uint32)movePath.getPointPath().size(), totalXY, totalZ, maxZDelta, totalXY > 0 ? totalZ/totalXY : 0);
            sLog.outError("[BOT PATH BUG] Route type: %s (lastPath empty: %s, detailedMove: %s)",
                isFromLastPath ? "REUSED from lastPath" : "FRESH route",
                lastMove.lastPath.empty() ? "yes" : "no",
                detailedMove ? "yes" : "no");
            
            // Log first few path points
            char pathBuf[512];
            snprintf(pathBuf, sizeof(pathBuf), "[BOT PATH BUG] Path points: ");
            // Hold the vector. getPointPath() returns BY VALUE, so
            // `getPointPath()[i]` handed out a reference into a temporary that
            // died at the end of that very statement - the next line then read
            // freed memory (AddressSanitizer: heap-use-after-free, freed and
            // read two lines apart inside this function). Binding a const& to
            // the result of operator[] does not extend the vector's lifetime;
            // only binding to the temporary itself would.
            //
            // It also rebuilt the whole vector on every call, so printing five
            // points cost six rebuilds.
            std::vector<WorldPosition> const pathPoints = movePath.getPointPath();
            int logCount = std::min((int)pathPoints.size(), 5);
            for (int i = 0; i < logCount; i++)
            {
                WorldPosition const& p = pathPoints[i];
                char pointBuf[64];
                snprintf(pointBuf, sizeof(pointBuf), "[#%d: %.1f,%.1f,%.1f] ", i, p.coord_x, p.coord_y, p.coord_z);
                strncat(pathBuf, pointBuf, sizeof(pathBuf) - strlen(pathBuf) - 1);
            }
            sLog.outError("%s", pathBuf);
        }
    }
    // END DEBUG

    // twow-repo#592 (PATH-02 diag): the reason of this dispatch in [RouteTime] (AiPlayerbot.Perf.RouteTimeTrace only).
    if (sPlayerbotAIConfig.perfRouteTimeTrace)
        CountDispatchReason(startPos, endPos, lastMove);

    DispatchMovement(movePath, generatePath, masterWalking);

    if (!idle)
        ClearIdleState();

    return true;
}

bool MovementAction::MoveTo(uint32 mapId, float x, float y, float z, bool idle, bool react, bool noPath, bool ignoreEnemyTargets)
{
    return MoveTo2(WorldPosition(mapId, x, y, z), idle, react, noPath, ignoreEnemyTargets);

    WorldPosition endPosition(mapId, x, y, z, 0);
    if (!endPosition.isValid())
        return false;

    UpdateMovementState();

    if (!ai->CanMove())
        return false;

    bool isVehicle = false;
    Unit* mover = bot;
#ifdef MANGOSBOT_TWO
    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (transportInfo && transportInfo->IsOnVehicle())
    {
        Unit* vehicle = (Unit*)transportInfo->GetTransport();
        if (vehicle && vehicle->GetVehicleInfo())
        {
            VehicleSeatEntry const* seat = vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat());
            if (!seat || !seat->HasFlag(SEAT_FLAG_CAN_CONTROL))
                return false;
        }

        isVehicle = true;
        mover = vehicle;
    }
#endif

    bool detailedMove = ai->AllowActivity(DETAILED_MOVE_ACTIVITY, true);

    if (!detailedMove)
    {
        time_t now = time(0);
        if (AI_VALUE(LastMovement&, "last movement").nextTeleport > now) //We can not teleport yet. Wait.
        {
            SetDuration((AI_VALUE(LastMovement&, "last movement").nextTeleport - now) * 1000);
            return true;
        }
    }

    float minDist = sPlayerbotAIConfig.targetPosRecalcDistance; //Minimum distance a bot should move.
    float maxDist = sPlayerbotAIConfig.sightDistance;           //Maximum distance a bot can move in one single action.
    float originalZ = z;                                        // save original destination height to check if bot needs to fly up

    bool generatePath = !bot->IsFlying() && !bot->HasMovementFlag(MOVEFLAG_SWIMMING) && !bot->IsInWater() && !sServerFacade.IsUnderwater(bot);
    if (noPath)
        generatePath = false;

    if (!isVehicle && !ai->CanMove())
    {
        if (sServerFacade.UnitIsDead(bot))
        {
            return false;
        }
        if (sServerFacade.isMoving(bot))
        {
            return false;
        }
    }

    LastMovement& lastMove = AI_VALUE(LastMovement&, "last movement");

    if (WaitForTransport())
        return true;

    WorldPosition startPosition = WorldPosition(bot); //Current location of the bot
    WorldPosition movePosition;

    float totalDistance = startPosition.distance(endPosition); //Total distance to where we want to go
    float maxDistChange = totalDistance * 0.1;                 //Maximum change between previous destination before needing a recalculation
    TravelPath movePath;

    if (totalDistance < minDist)
    {
        if (lastMove.lastMoveShort.distance(endPosition) < maxDistChange)
            lastMove.clear();
        if (mover == bot)
            ai->StopMoving();
        else
            mover->InterruptMoving(true);
        return false;
    }

    bool isWalking = false;

    if (FlyDirect(startPosition, endPosition, movePosition, lastMove.lastPath)) //Try flying in a straight line to target.
        return true;

    if (lastMove.lastMoveShort.distance(endPosition) < maxDistChange && startPosition.distance(lastMove.lastMoveShort) < maxDist && !bot->GetTransport()) //The last short movement was to the same place we want to move now.
        movePosition = endPosition;
    else if (!lastMove.lastPath.empty() && lastMove.lastPath.getBack().distance(endPosition) < maxDistChange) //The last long movement was to the same place we want to move now.
    {
        movePath = lastMove.lastPath;
    }
    else
    {
        movePosition = endPosition;

        if (startPosition.getMapId() != endPosition.getMapId() || totalDistance > maxDist || (startPosition.getMapId() == 609 && fabs(startPosition.getZ() - endPosition.getZ()) > 20.0f))
        {
            if (!sTravelNodeMap.getNodes().empty() && !bot->InBattleGround())
            {
                movePath = sTravelNodeMap.getFullPath(startPosition, endPosition, bot);

                // DEBUG: Log travel node path result - use TellDebug for debug move
                if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                {
                    std::ostringstream out;
                    out << "[Bot " << bot->GetName() << "] DEBUG: TravelNode path result: empty=" << movePath.empty()
                        << ", points=" << movePath.getPath().size()
                        << ", from=(" << startPosition.getX() << "," << startPosition.getY() << "," << startPosition.getZ() << ") "
                        << "to=(" << endPosition.getX() << "," << endPosition.getY() << "," << endPosition.getZ() << ")";
                    ai->TellDebug(ai->GetMaster(), out.str(), "debug move");
                }

                if (movePath.empty())
                {
                    // Debug path issues - use TellDebug for debug move
                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                    {
                        std::vector<TravelNode*> startNodes = sTravelNodeMap.getNodes(startPosition);
                        std::vector<TravelNode*> endNodes = sTravelNodeMap.getNodes(endPosition);
                        std::ostringstream out;
                        out << "[Bot " << bot->GetName() << "] Path empty! dist:" << uint32(totalDistance)
                            << " map:" << startPosition.getMapId()
                            << " startNodes:" << startNodes.size()
                            << " endNodes:" << endNodes.size();
                        ai->TellDebug(ai->GetMaster(), out.str(), "debug move");
                    }

                    //We have no path. Beyond 450yd the standard pathfinder will probably move the wrong way.
                    if (sServerFacade.IsDistanceGreaterThan(totalDistance, maxDist * 3))
                    {
                        movePath.clear();
                        movePath.addPoint(endPosition);
                        lastMove.setPath(movePath);

                        if (mover == bot)
                            ai->StopMoving();
                        else
                            mover->InterruptMoving(true);
                        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                            ai->TellPlayerNoFacing(GetMaster(), "I have no path");
                        return false;
                    }

                    movePosition = endPosition;
                }
                else if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                {
                    std::vector<WorldPosition> beginPath = endPosition.getPathFromPath({startPosition}, bot, 40), endPath;
                    sTravelNodeMap.m_nMapMtx.lock_shared();
                    TravelNodeRoute route = sTravelNodeMap.getRoute(startPosition, endPosition, beginPath, endPath, bot);

                    std::string routeList = "Route: ";

                    for (auto node : route.getNodes())
                    {
                        routeList += node->getName() + (node == route.getNodes().back() ? "" : ",");
                    }

                    if (!routeList.empty())
                        ai->TellPlayerNoFacing(GetMaster(), routeList);

                    route.cleanTempNodes();

                    sTravelNodeMap.m_nMapMtx.unlock_shared();
                }
            }
            else
            {
                //Use standard pathfinder to find a route.
                movePosition = endPosition;
            }
        }
    }

    if (movePath.empty() && movePosition.distance(startPosition) > maxDist)
    {
        // DEBUG: Before VMaps pathfinder - use TellDebug for debug move
        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
        {
            std::ostringstream out;
            out << "[Bot " << bot->GetName() << "] DEBUG: Before VMaps PathFinder, movePath.empty=" << movePath.empty()
                << ", dist=" << movePosition.distance(startPosition);
            ai->TellDebug(ai->GetMaster(), out.str(), "debug move");
        }

        PathFinder pathfinder(mover);
        //Use standard pathfinder to find a route.
        pathfinder.calculate(movePosition.getX(), movePosition.getY(), movePosition.getZ(), false);
        PathType type = pathfinder.getPathType();
        PointsArray const& points = pathfinder.getPath();

        // DEBUG: After VMaps pathfinder - use TellDebug for debug move
        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
        {
            std::ostringstream out;
            out << "[Bot " << bot->GetName() << "] DEBUG: After VMaps PathFinder: points=" << points.size()
                << ", pathType=" << (int)type;
            ai->TellDebug(ai->GetMaster(), out.str(), "debug move");
        }

        movePath.addPath(startPosition.fromPointsArray(points));
    }

    if (!lastMove.lastPath.empty() && !movePath.empty() && lastMove.lastPath.getBack().distance(endPosition) <= movePath.getBack().distance(endPosition)) //new path is worse than the last path. Keep going the old path.
    {
        movePath = lastMove.lastPath;
    }

    lastMove.setPath(movePath);

    if (!movePath.empty())
    {
        float oldDist;
        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
            oldDist = WorldPosition().getPathLength(movePath.getPointPath());

        if (!bot->GetTransport() && urand(0, 1))
            movePath.makeShortCut(startPosition, sPlayerbotAIConfig.reactDistance, bot);

        if (movePath.empty())
        {
            lastMove.setPath(movePath);

            if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                ai->TellPlayerNoFacing(GetMaster(), "Too far from path. Rebuilding.");
            return true;
        }

        TravelNodePathType pathType = TravelNodePathType::none;

        if (movePath.UpcommingSpecialMovement(startPosition, maxDist, bot->GetTransport()))
        {

            PathNodePoint nextPathPoint = movePath.getPath().front();
            PathNodeType pathType = nextPathPoint.type;
            uint32 entry = nextPathPoint.entry;

            if (pathType == PathNodeType::NODE_STATIC_PORTAL && entry) // && !IsRealPlayer(ai))
            {
                //Log bot movement
                if (sPlayerbotAIConfig.hasLog("bot_movement.csv"))
                {
                    WorldPosition telePos;
                    AreaTrigger const* at = sObjectMgr.GetAreaTrigger(entry);
                    if (at)
                        telePos = WorldPosition(at->target_mapId, at->target_X, at->target_Y, at->target_Z, at->target_Orientation);

                    std::ostringstream out;
                    out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
                    out << bot->GetName() << ",";
                    if (telePos && telePos != movePosition)
                        startPosition.printWKT({startPosition, movePosition, telePos}, out, 1);
                    else
                        startPosition.printWKT({startPosition, movePosition}, out, 1);

                    out << std::to_string(bot->getRace()) << ",";
                    out << std::to_string(bot->getClass()) << ",";
                    float subLevel = ai->GetLevelFloat();
                    out << subLevel << ",";
                    out << (entry ? entry : -1);

                    sPlayerbotAIConfig.log("bot_movement.csv", out.str().c_str());
                }

                GameObjectInfo const* goInfo = sGOStorage.LookupEntry<GameObjectInfo>(entry);
                if (!goInfo || goInfo->type != GAMEOBJECT_TYPE_SPELLCASTER)
                    return false;

                uint32 spellId = goInfo->spellcaster.spellId;
                const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(spellId);

                if (pSpellInfo->EffectTriggerSpell[0])
                    pSpellInfo = sServerFacade.LookupSpellInfo(pSpellInfo->EffectTriggerSpell[0]);

                if (pSpellInfo->Effect[0] != SPELL_EFFECT_TELEPORT_UNITS && pSpellInfo->Effect[1] != SPELL_EFFECT_TELEPORT_UNITS && pSpellInfo->Effect[2] != SPELL_EFFECT_TELEPORT_UNITS)
                    return false;

                if (bot->IsMounted())
                {
                    if (bot->IsFlying() && WorldPosition(bot).currentHeight() > 10.0f)
                        return false;

                    ai->Unmount();
                }

                std::list<ObjectGuid> gos = *context->GetValue<std::list<ObjectGuid>>("nearest game objects");
                for (std::list<ObjectGuid>::iterator i = gos.begin(); i != gos.end(); i++)
                {
                    GameObject* go = ai->GetGameObject(*i);
                    if (!go)
                        continue;

                    if (go->GetEntry() != entry)
                        continue;

                    if (!bot->GetGameObjectIfCanInteractWith(go->GetObjectGuid(), MAX_GAMEOBJECT_TYPE))
                        continue;

                    ai->UseGameObjectDirect(*i);   // Hotfix 8.8 (#474)
                    return true;
                }

                return false;
            }

            if (pathType == PathNodeType::NODE_AREA_TRIGGER)
            {
                //Log bot movement
                if (sPlayerbotAIConfig.hasLog("bot_movement.csv"))
                {
                    WorldPosition telePos;
                    if (entry)
                    {
                        AreaTrigger const* at = sObjectMgr.GetAreaTrigger(entry);
                        if (at)
                            telePos = WorldPosition(at->target_mapId, at->target_X, at->target_Y, at->target_Z, at->target_Orientation);
                    }
                    else
                        telePos = movePosition;

                    std::ostringstream out;
                    out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
                    out << bot->GetName() << ",";
                    if (telePos && telePos != movePosition)
                        startPosition.printWKT({startPosition, movePosition, telePos}, out, 1);
                    else
                        startPosition.printWKT({startPosition, movePosition}, out, 1);

                    out << std::to_string(bot->getRace()) << ",";
                    out << std::to_string(bot->getClass()) << ",";
                    float subLevel = ai->GetLevelFloat();
                    out << subLevel << ",";
                    out << (entry ? entry : -1);

                    sPlayerbotAIConfig.log("bot_movement.csv", out.str().c_str());
                }

                if (entry)
                {
                    AI_VALUE(LastMovement&, "last area trigger").lastAreaTrigger = entry;
                }
                else
                    return bot->TeleportTo(movePosition.getMapId(), movePosition.getX(), movePosition.getY(), movePosition.getZ(), movePosition.getO(), 0);
            }

            if (pathType == PathNodeType::NODE_TRANSPORT)
            {
                WorldPosition telePosition = std::next(movePath.getPath().begin())->point;
                bool usedTransport = UseTransport(ai, entry, bot->GetTransport() ? telePosition : movePosition, movePosition, sPlayerbotAIConfig.transportTeleportType > 0);
                if (!usedTransport)
                {
                    if (bot->GetTransport())
                        lastMove.lastTransportEntry = entry;

                    WaitForReach(1000.0f);
                }
                else
                {
                    if (!bot->GetTransport())
                    {
                        return bot->TeleportTo(movePosition.getMapId(), movePosition.getX(), movePosition.getY(), movePosition.getZ(), movePosition.getO(), 0);
                    }

                    lastMove.lastTransportEntry = entry;

                    WaitForReach(1000.0f);
                }

                return true;

                /*
            if (!bot->GetTransport()) //We are not yet on a transport.
            {
                for (auto& transport : startPosition.getTransports(entry))
                {
                    if (startPosition.isOnTransport(transport))
                    {
                        WorldPosition botPos(bot);
                        transport->AddPassenger(bot, true);
                        bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);
                        MANGOS_ASSERT(botPos.fDist(bot) < 500.0f);
                        entry = 0;
                        return true;
                    }
                    else
                    {
                        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                            ai->TellPlayer(GetMaster(), "transport at " + std::to_string(uint32(telePosition.distance(transport))) + "yards of entry");

                        if (telePosition.distance(transport) < INTERACTION_DISTANCE) //Transport has arrived Move on.
                        {
                            if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                                ai->TellPlayerNoFacing(GetMaster(), "Moving on to transport " + std::string(transport->GetName()));

                            movePosition = WorldPosition(transport);
                            movePosition.setZ(bot->GetPositionZ());

                            WorldPosition botPos(bot);                           
                            transport->AddPassenger(bot, true);
                            bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);
                            MANGOS_ASSERT(botPos.fDist(bot) < 500.0f);
                            ai->SetMoveToTransport(true);

                            for (float angle = 0; angle < 8; angle++)
                            {
                                WorldPosition onBoatPos(movePosition);
                                if(bot->GetTransport()->IsTransport())
                                    onBoatPos += WorldPosition(0, cos(angle / 4 * M_PI_F) * 5.0f, sin(angle / 4 * M_PI_F) * 10.0f);
                                std::vector<WorldPosition> step = onBoatPos.getPathStepFrom(bot, bot);
                                if (!step.empty() && abs(step.back().getZ() - movePosition.getZ()) < 2.0f)
                                {
                                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                                        ai->TellPlayerNoFacing(GetMaster(), "Found spot on boat moving to random place around");
                                    movePosition = step.back();
                                    break;
                                }
                            }

                            entry = 0;
                        }
                    }
                }
                if (entry) //We are not on a transport. Wait for it.
                {
                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                        ai->TellPlayerNoFacing(GetMaster(), "Waiting on transport");

                    WaitForReach(1000.0f);

                    if (!urand(0, 10) || startPosition.sqDistance2d(movePosition) < INTERACTION_DISTANCE)
                    {
                        if (!movePosition.GetReachableRandomPointOnGround(bot, INTERACTION_DISTANCE * 2, true))
                            return true;

                        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                            ai->TellPlayerNoFacing(GetMaster(), "Wandering while waiting.");
                    }
                    else
                        return true;
                }
            }
            else //We are on transport.
            {
                if (ai->GetMoveToTransport() && startPosition.isOnTransport(bot->GetTransport()))
                {
                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                        ai->TellPlayerNoFacing(GetMaster(), "I'm on " + std::string(bot->GetTransport()->GetName()));
                    ai->SetMoveToTransport(false);
                    entry = 0;
                }

                if (movePosition.getMapId() == bot->GetMapId() && ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                    ai->TellPlayer(GetMaster(), "transport at " + std::to_string(uint32(telePosition.distance(bot->GetTransport()))) + "yards of exit");

                if (movePosition.getMapId() == bot->GetMapId() && telePosition.distance(bot->GetTransport()) < INTERACTION_DISTANCE) //We have arived move off.
                {
                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                        ai->TellPlayerNoFacing(GetMaster(), "Moving off transport");

                    WorldPosition botPos(bot);
                    bot->GetTransport()->RemovePassenger(bot);
                    bot->NearTeleportTo(bot->m_movementInfo.pos.x, bot->m_movementInfo.pos.y, bot->m_movementInfo.pos.z, bot->m_movementInfo.pos.o);
                    MANGOS_ASSERT(botPos.fDist(bot) < 500.0f);
                    bot->StopMoving();
                }
                else //We are traveling with the boat.
                {
                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                        ai->TellPlayerNoFacing(GetMaster(), "Traveling with transport");

                    WaitForReach(1000.0f);

                    if (!urand(0, 10))
                    {
                        movePosition = bot;
                        if (movePosition.ComputePathToRandomPoint(bot, 10, true).empty() || !movePosition || movePosition.mapid != bot->GetMapId() || !movePosition.isOnTransport(bot->GetTransport()))
                            return true;

                        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                            ai->TellPlayerNoFacing(GetMaster(), "Wandering to random spot on boat");
                    }
                    else
                        return true;
                }
            }
            */
            }

            if (pathType == PathNodeType::NODE_FLIGHTPATH && entry)
            {
                return UseTaxi(ai, entry, true);
            }

            if (pathType == PathNodeType::NODE_TELEPORT && entry)
            {
                if (entry == 8690)
                {
                    if (AI_VALUE2(bool, "action useful", "hearthstone") && (!bot->IsFlying() || WorldPosition(bot).currentHeight() < 10.0f))
                    {
                        return ai->DoSpecificAction("hearthstone", Event("move action"), true);
                    }
                    else
                    {
                        movePath.clear();
                        lastMove.setPath(movePath);
                        return false;
                    }
                }
                else
                {
                    if (sServerFacade.IsSpellReady(bot, entry) && (!bot->IsFlying() || WorldPosition(bot).currentHeight() < 10.0f) && AI_VALUE2(uint32, "has reagents for", entry) > 0)
                    {
                        if (AI_VALUE2(uint32, "current mount speed", "self target"))
                        {
                            ai->Unmount();
#ifdef MANGOSBOT_TWO
                            return false;
#endif
                        }

                        ai->RemoveShapeshift();

                        if (ai->DoSpecificAction("cast", Event("rpg action", chat->formatWorldobject(bot) + " " + std::to_string(entry)), true))
                            return true;
                    }

                    movePath.clear();
                    lastMove.setPath(movePath);
                    return false;
                }
            }

            if (pathType == PathNodeType::NODE_PATH && movePath.getPath().begin()->type != PathNodeType::NODE_FLIGHTPATH)
                isWalking = true;
        }

        //if (!isTransport && bot->GetTransport())
        //    bot->GetTransport()->RemovePassenger(bot);
    }
    else if (bot->GetTransport()) //Wait until we can recalculate.
        return false;

    if (!movePath.empty() && movePath.getBack().distance(movePath.getFront()) > maxDist)
    {
        lastMove.moveEvent = ai->GetLastEvent();
        lastMove.setPath(movePath);
    }

    if (!movePosition || movePosition.getMapId() != bot->GetMapId())
    {
        if (!bot->GetTransport() || movePath.getPath().size() == 1)
            movePath.clear();
        lastMove.setPath(movePath);

        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
            ai->TellPlayerNoFacing(GetMaster(), "No point. Rebuilding.");

        return false;
    }

    if (movePosition.distance(startPosition) > maxDist && !bot->GetTransport())
    { //Use standard pathfinder to find a route.
        PathFinder path(mover);
        path.calculate(movePosition.getX(), movePosition.getY(), movePosition.getZ(), false);
        PathType type = path.getPathType();
        PointsArray const& points = path.getPath();
        movePath.addPath(startPosition.fromPointsArray(points));
        TravelNodePathType pathType;
        uint32 entry;
        WorldPosition telepos;
                       
        movePosition = movePath.getBack();
    }

    //Stop the path when we might get aggro.
    if (!ai->IsStateActive(BotState::BOT_STATE_COMBAT) && !bot->IsDead() && !ignoreEnemyTargets)
    {
        std::list<ObjectGuid> targets = AI_VALUE_LAZY(std::list<ObjectGuid>, "possible attack targets");

        if (!targets.empty() && movePosition)
        {
            PathFinder path(mover);
            path.calculate(movePosition.getX(), movePosition.getY(), movePosition.getZ(), false);
            PathType type = path.getPathType();
            PointsArray const& points = path.getPath();
            bool foundAggro = false;

            for (auto p : points)
            {
                WorldPosition point(startPosition.getMapId(), p.x, p.y, p.z, startPosition.getO());
                for (auto target : targets)
                {
                    if (!target.IsCreature())
                        continue;

                    Unit* unit = ai->GetUnit(target);
                    if (!unit)
                        continue;

                    if (unit->IsDead())
                        continue;

                    if (unit->GetLevel() > bot->GetLevel() + 5)
                        continue;

                    float range = unit->GetAttackDistance(bot);

                    if (WorldPosition(unit).sqDistance(point) > range * range)
                        continue;

                    if (!unit->CanAttackOnSight(bot))
                        continue;

                    if (!unit->IsWithinLOSInMap(bot))
                        continue;

                    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
                        ai->TellPlayerNoFacing(GetMaster(), "Found " + chat->formatWorldobject(unit) + " stopping early.");

                    movePosition = point;
                    foundAggro = true;
                    break;
                }
                if (foundAggro)
                    break;
            }
        }
    }

    if (movePosition == WorldPosition())
    {
        movePath.clear();
        lastMove.setPath(movePath);

        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
            ai->TellPlayerNoFacing(GetMaster(), "No point. Rebuilding.");
        return false;
    }

    if (movePosition.getMapId() == endPosition.getMapId() && movePosition.isUnderWater() && !endPosition.isUnderWater()) //Try to swim on the surface.
    {
        movePosition.setZ(movePosition.getHeight(true));

        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
            ai->TellPlayerNoFacing(GetMaster(), "Setting movePosition to water surface.");
    }

    //Visual waypoints
    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
    {
        if (!movePath.empty())
        {
            for (auto i : movePath.getPath())
            {
                if (i.point.getMapId() == bot->GetMapId())
                    CreateWp(bot, i.point.getX(), i.point.getY(), i.point.getZ(), 0.0, 2334);
            }
        }
        else
            CreateWp(bot, movePosition.getX(), movePosition.getY(), movePosition.getZ(), 0, 2334, true);
    }

    //Log bot movement
    if (sPlayerbotAIConfig.hasLog("bot_movement.csv") && lastMove.lastMoveShort != movePosition)
    {
        std::ostringstream out;
        out << sPlayerbotAIConfig.GetTimestampStr() << "+00,";
        out << bot->GetName() << ",";
        startPosition.printWKT({startPosition, movePosition}, out, 1);
        out << std::to_string(bot->getRace()) << ",";
        out << std::to_string(bot->getClass()) << ",";
        float subLevel = ai->GetLevelFloat();
        out << subLevel << ",";
        out << 0;

        sPlayerbotAIConfig.log("bot_movement.csv", out.str().c_str());
    }

    if (!react)
    {
        if (totalDistance > maxDist)
        {
            WaitForReach(startPosition.distance(movePosition) - 10.0f);
        }
        else
        {
            WaitForReach(startPosition.distance(movePosition));
        }
    }

    if (!isVehicle)
    {
        bot->HandleEmoteState(0);
        if (!bot->IsStandState())
            bot->SetStandState(UNIT_STAND_STATE_STAND);

        if (bot->IsNonMeleeSpellCasted(true, false, true))
        {
            ai->InterruptSpell(false);
        }
    }

    MotionMaster& mm = *mover->GetMotionMaster();

    /* Why do we do this?
    if (lastMove.lastMoveShort.distance(movePosition) < minDist)
    {
        bot->StopMoving();
        mm.Clear();
    }
    */

    // Clean movement if not already moving the same way.
    if (mm.GetCurrent()->GetMovementGeneratorType() != POINT_MOTION_TYPE || movePosition.fDist(lastMove.lastMoveShort) > 5.0f)
    {
        if (mover == bot)
            ai->StopMoving();
        else if (mover)
            mover->InterruptMoving(true);
    }

    if (totalDistance > maxDist && !detailedMove && !ai->HasPlayerNearby(movePosition)) //Why walk if you can fly?
    {
        time_t now = time(0);

        lastMove.nextTeleport = now + (time_t)MoveDelay(startPosition.distance(movePosition));

        bool const hopped = bot->TeleportTo(movePosition.getMapId(), movePosition.getX(), movePosition.getY(), movePosition.getZ(), startPosition.getAngleTo(movePosition));
        if (hopped)
            ai->MarkRelocHop();   // R9-2 (twow-repo#575, D6): the legacy MoveTo hop is movement, no relocation
        return hopped;
    }

    // walk if master walks and is close
    bool masterWalking = false;
    Unit* master = ai->GetMaster();
    if (master && sServerFacade.IsFriendlyTo(bot, master))
    {
        if (master->m_movementInfo.HasMovementFlag(MOVEFLAG_WALK_MODE) && sServerFacade.GetDistance2d(bot, master) < 20.0f
            && ai->GetState() != BotState::BOT_STATE_COMBAT)
            masterWalking = true;
    }

    // Prevent moving if requested to move into a hazard
    if (IsHazardNearPosition(movePosition))
    {
        if (!react)
        {
            SetDuration(sPlayerbotAIConfig.reactDelay);
        }

        return false;
    }

#ifdef MANGOSBOT_ZERO
        // See note above: map the bot's walk/run + generatePath intent onto Tortoise's
        // MoveOptions instead of mis-passing generatePath as the velocity (1.0 yd/s crawl).
        {
            uint32 moveOptions = masterWalking ? MOVE_WALK_MODE : MOVE_RUN_MODE;
            if (generatePath)
                moveOptions |= MOVE_PATHFINDING;
            mm.MovePoint(movePosition.getMapId(), movePosition.getX(), movePosition.getY(), movePosition.getZ(), moveOptions);
        }
#else
    if (!bot->IsFreeFlying())
    {
        // water transition
        if (bot->HasMovementFlag(MOVEFLAG_SWIMMING) && startPosition.isInWater() && !startPosition.isUnderWater() && !movePosition.isInWater())
            generatePath = true;

        mm.MovePoint(movePosition.getMapId(), movePosition.getX(), movePosition.getY(), movePosition.getZ(), masterWalking ? FORCED_MOVEMENT_WALK : FORCED_MOVEMENT_RUN, generatePath);
    }
    else
    {
        bool needFly = false;
        bool needLand = false;
        bool isFly = bot->IsFlying();
        bool isFar = false;

        // if bot is on flying mount, fly up or down depending on distance to target
        if (totalDistance > maxDist && isWalking)
        {
            isFar = true;
            needFly = true;
            // only use in clear LOS betweek points
            Position pos = bot->GetPosition();
#ifdef MANGOSBOT_TWO
            if (!bot->GetMap()->IsInLineOfSight(pos.x, pos.y, pos.z + 100.f, movePosition.getX(), movePosition.getY(), movePosition.getZ() + 100.f, bot->GetPhaseMask(), true))
#else
            if (!bot->GetMap()->IsInLineOfSight(pos.x, pos.y, pos.z + 100.f, movePosition.getX(), movePosition.getY(), movePosition.getZ() + 100.f, true))
#endif
                needFly = false;

            if (const TerrainInfo* terrain = bot->GetTerrain())
            {
                if (needFly)
                {
                    // get ground level data at next waypoint
                    float height = terrain->GetHeightStatic(movePosition.getX(), movePosition.getY(), movePosition.getZ());
                    float ground = terrain->GetWaterOrGroundLevel(movePosition.getX(), movePosition.getY(), movePosition.getZ(), height);

                    float botheight = terrain->GetHeightStatic(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                    float botground = terrain->GetWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), botheight);

                    // fly up if destination is far
                    if (totalDistance > maxDist && ground <= movePosition.getZ()) // check if ground level is not higher than path (tunnels)
                    {
                        movePosition.setZ(std::min(std::max(ground, botground) + 100.0f, std::max(movePosition.getZ() + 10.0f, bot->GetPositionZ() + 10.0f)));
                    }
                    else
                    {
                        movePosition.setZ(std::max(std::max(ground, botground), bot->GetPositionZ() - 10.0f));
                    }
                }
            }
        }

        if (!isFar && !isFly && originalZ > bot->GetPositionZ() && (originalZ - bot->GetPositionZ()) > 5.0f)
            needFly = true;

        if (needFly && !isFly)
        {
            WorldPacket data(SMSG_SPLINE_MOVE_SET_FLYING, 9);
            data << bot->GetPackGUID();
            bot->SendMessageToSet(data, true);

            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING2);
#endif
            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_LEVITATING);
        }

        if (!isFar && isFly)
        {
            if (const TerrainInfo* terrain = bot->GetTerrain())
            {
                float height = terrain->GetHeightStatic(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                float ground = terrain->GetWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), height);
                if (bot->GetPositionZ() > originalZ && (bot->GetPositionZ() - originalZ < 5.0f) && (fabs(originalZ - ground) < 5.0f))
                    needLand = true;
            }
            if (needLand)
            {
                WorldPacket data(SMSG_SPLINE_MOVE_UNSET_FLYING, 9);
                data << bot->GetPackGUID();
                bot->SendMessageToSet(data, true);

                if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
                    bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
                if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
                    bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING2);
#endif
                if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
                    bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_LEVITATING);
            }
        }
        mm.MovePoint(movePosition.getMapId(), Position(movePosition.getX(), movePosition.getY(), movePosition.getZ(), 0.f), bot->IsFlying() ? FORCED_MOVEMENT_FLIGHT : FORCED_MOVEMENT_RUN, bot->IsFlying() ? bot->GetSpeed(MOVE_FLIGHT) : 0.f, bot->IsFlying());
    }
#endif

    lastMove.lastMoveShort = movePosition;

    if (!idle)
        ClearIdleState();

    return true;
}


bool MovementAction::MoveTo(Unit* target, float distance)
{
    if (!target || !target->IsInWorld())
    {
        //ai->TellError("Seems I am stuck");
        return false;
    }

    float bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
    float tx = target->GetPositionX(), ty = target->GetPositionY(), tz = target->GetPositionZ();

    if (sServerFacade.IsHostileTo(bot, target))
    {
        Stance* stance = AI_VALUE(Stance*, "stance");
        WorldLocation loc = stance->GetLocation();
        if (Formation::IsNullLocation(loc) || loc.mapid == -1)
        {
            //ai->TellError("Nowhere to move");
            return false;
        }

        tx = loc.coord_x;
        ty = loc.coord_y;
        tz = loc.coord_z;
    }

    float distanceToTarget = sServerFacade.GetDistance2d(bot, tx, ty);
    if (sServerFacade.IsDistanceGreaterThan(distanceToTarget, sPlayerbotAIConfig.targetPosRecalcDistance))
    {
        /*
        float angle = bot->GetAngle(tx, ty);
        float needToGo = distanceToTarget - distance;

        float maxDistance = ai->GetRange("spell");
        if (needToGo > 0 && needToGo > maxDistance)
            needToGo = maxDistance;
        else if (needToGo < 0 && needToGo < -maxDistance)
            needToGo = -maxDistance;

        float dx = cos(angle) * needToGo + bx;
        float dy = sin(angle) * needToGo + by;
        float dz = bz + (tz - bz) * needToGo / distanceToTarget;
        */

        float dx = tx;
        float dy = ty;
        float dz = tz;
        return MoveTo(target->GetMapId(), dx, dy, dz);
    }

    return true;
}

float MovementAction::GetFollowAngle()
{
    Player* master = GetMaster();
    Group* group = master ? master->GetGroup() : bot->GetGroup();
    if (!group || group->GetMembersCount() == 1)
        return 0.0f;

    int index = 1;
    for (GroupReference *ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        if( ref->getSource() == master)
            continue;

        if( ref->getSource() == bot)
            return 2 * M_PI / (group->GetMembersCount() -1) * index;

        index++;
    }
    return 0;
}

bool MovementAction::IsMovingAllowed(Unit* target)
{
    if (!target)
        return false;

    if (bot->GetMapId() != target->GetMapId())
        return false;

    float distance = sServerFacade.GetDistance2d(bot, target);
    if (!bot->InBattleGround() && distance > sPlayerbotAIConfig.reactDistance)
        return false;

    return ai->CanMove();
}

bool MovementAction::IsMovingAllowed(uint32 mapId, float x, float y, float z)
{
    float distance = bot->GetDistance(x, y, z);
    if (!bot->InBattleGround() && distance > sPlayerbotAIConfig.reactDistance)
        return false;

    return ai->CanMove();
}

bool MovementAction::Follow(Unit* target, float distance)
{
    if (!distance)
        distance = ai->GetRange("follow");
    return Follow(target, distance, GetFollowAngle());
}

void MovementAction::UpdateMovementState()
{
    if (bot->IsInWater() || sServerFacade.IsUnderwater(bot))
    {
		bot->m_movementInfo.AddMovementFlag(MOVEFLAG_SWIMMING);
        bot->UpdateSpeed(MOVE_SWIM, true);
    }
    else
    {
		bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_SWIMMING);
        bot->UpdateSpeed(MOVE_SWIM, true);
    }

#ifndef MANGOSBOT_ZERO
    if (bot->IsFlying())
        bot->UpdateSpeed(MOVE_FLIGHT, true);
#endif
}

bool MovementAction::Follow(Unit* target, float distance, float angle)
{
    // twow-repo#592 (PATH-02 diag): every MoveTo2 dispatch below counts as follow in [RouteTime]; restored on every return.
    struct FollowScope
    {
        bool& flag;
        bool const previous;
        explicit FollowScope(bool& f) : flag(f), previous(f) { flag = true; }
        ~FollowScope() { flag = previous; }
    } const followScope(inFollow);

    if (!ai->IsSafe(target))
        return MoveTo2(target);

    MotionMaster &mm = *bot->GetMotionMaster();

    distance = distance <= target->GetObjectBoundingRadius() ? 0 : distance - target->GetObjectBoundingRadius();

    UpdateMovementState();

    if (FollowOnTransport(target))
        return true;

    WorldPosition botPos(bot);
    WorldPosition tarPos(target);

    //Move to target corpse if alive.
    if (!target->IsAlive() && bot->IsAlive() && target->GetObjectGuid().IsPlayer())
    {
        Player* pTarget = (Player*)target;

        Corpse* corpse = pTarget->GetCorpse();

        if (corpse)
        {
            WorldPosition cPos(corpse);

            if(botPos.fDist(cPos) > sPlayerbotAIConfig.spellDistance)
                return MoveTo(cPos.getMapId(),cPos.getX(),cPos.getY(), cPos.getZ());
            return false;
        }
    }

    float tDist = botPos.fDist(tarPos);

    if (tDist > sPlayerbotAIConfig.sightDistance || (target->IsFlying() && !bot->IsFreeFlying()) || target->IsTaxiFlying())
    {
        // #303 part 2: a real player beyond FarFollowMaxWalkDistance is not
        // walked to - the train 5 snapshot showed 4,600-8,300 yd walks across
        // the continent. The bot keeps its own activity and asks to be summoned.
        bool const realPlayerTarget = target->GetObjectGuid().IsPlayer() && IsRealPlayer((Player*)target);
        bool const hold = far_follow::Decide(tDist, sPlayerbotAIConfig.sightDistance,
            sPlayerbotAIConfig.farFollowMaxWalkDistance, realPlayerTarget) == far_follow::Decision::HOLD;

        // #303 diagnostic gate: this branch moves to a snapshot of the target's
        // position instead of following the unit (or, beyond the limit, holds).
        LogFollowDiag(ai, bot, target, hold ? "far_follow_hold" : "far_follow");

        if (hold)
        {

            Value<int32>* told = context->GetValue<int32>("manual int", "far follow told at");
            // Where the master stood at the last request (map + 2D, yards).
            Value<int32>* toldMap = context->GetValue<int32>("manual int", "far follow told map");
            Value<int32>* toldX = context->GetValue<int32>("manual int", "far follow told x");
            Value<int32>* toldY = context->GetValue<int32>("manual int", "far follow told y");
            int32 const now = int32(time(nullptr));
            float masterMoved = 0.0f;
            if (told->Get() > 0)
            {
                if (int32(target->GetMapId()) != toldMap->Get())
                    masterMoved = 1.0e9f;  // other map: always far
                else
                {
                    float const dx = target->GetPositionX() - float(toldX->Get());
                    float const dy = target->GetPositionY() - float(toldY->Get());
                    masterMoved = std::sqrt(dx * dx + dy * dy);
                }
            }
            if (far_follow::ShouldTell(now, told->Get(), 300, masterMoved, sPlayerbotAIConfig.farFollowMaxWalkDistance))
            {
                told->Set(now);
                toldMap->Set(int32(target->GetMapId()));
                toldX->Set(int32(target->GetPositionX()));
                toldY->Set(int32(target->GetPositionY()));
                std::ostringstream out;
                out << "I'm too far away (" << uint32(tDist) << " yd) to walk to you - summon me.";
                ai->TellPlayerNoFacing((Player*)target, out.str(), PlayerbotSecurityLevel::PLAYERBOT_SECURITY_ALLOW_ALL, false);
            }
            return false;
        }

        if (target->GetObjectGuid().IsPlayer())
        {
            Player* player = (Player*)target;

            if (ai->IsSafe(player))
            {
                if (GetBotAI(player)) //Try to move to where the bot is going if it is closer and in the same direction.
                {
                    WorldPosition longMove = PAI_VALUE(WorldPosition, "last long move");

                    if (longMove)
                    {
                        return MoveTo(longMove.getMapId(), longMove.getX(), longMove.getY(), longMove.getZ());
                    }
                }
            }

            if (player->IsTaxiFlying()) //Move to where the player is flying to.
            {
                const Taxi::Map tMap = player->GetTaxiPathSpline();
                if (!tMap.empty())
                {
                    auto tEnd = tMap.back();

                    if (tEnd)
                        return MoveTo(tEnd->mapid, tEnd->x, tEnd->y, tEnd->z);
                }
            }
        }
        if (!target->IsTaxiFlying()/* || bot->GetTransport()*/)
        {
            bool const moved = MoveTo(target, ai->GetRange("follow"));
            // #303: MoveTo walks to a snapshot of the target's position and
            // waits until it is reached. For a real player re-plan soon, so a
            // master who turns around is not run past to the old point.
            if (moved && realPlayerTarget)
                SetDuration(far_follow::ReplanMs);
            return moved;
        }
    }

    // Handle water transition
    {
        bool targetInWater = (tarPos.isInWater() || tarPos.isUnderWater()) && !botPos.isInWater() && !botPos.isUnderWater();
        bool selfInWater = (botPos.isInWater() || botPos.isUnderWater()) && !tarPos.isInWater() && !tarPos.isUnderWater();
        bool targetOnSurface = botPos.isUnderWater() && tarPos.isInWater() && !tarPos.isUnderWater();
        bool selfOnSurface = tarPos.isUnderWater() && botPos.isInWater() && !botPos.isUnderWater();
        if ((targetInWater || selfInWater || targetOnSurface || selfOnSurface) && !(tarPos.isUnderWater() && botPos.isUnderWater()))
        {
            // in or out of water
            WorldPosition moveToPos = (targetInWater || selfOnSurface) ? tarPos : botPos;
            Unit* targetToCheck = (targetInWater || selfOnSurface) ? target : bot;
            if (const TerrainInfo* terrain = moveToPos.getTerrain())
            {
                float bottom = terrain->GetHeightStatic(moveToPos.getX(), moveToPos.getY(), moveToPos.getZ());
                float waterLevel = terrain->GetWaterOrGroundLevel(moveToPos.getX(), moveToPos.getY(), moveToPos.getZ(), &bottom, true);
                bool canSwimToTarget = selfOnSurface && botPos.IsInLineOfSight(tarPos);
                moveToPos.setZ(waterLevel);
                if (waterLevel > -200000.0f && waterLevel > bottom)
                {
                    PathFinder pathfinder(bot);
                    //Use standard pathfinder to find a route.
                    WorldPosition prevPoint = botPos;
                    pathfinder.calculate(moveToPos.getVector3(), tarPos.getVector3());
                    Movement::PointsArray const& pathPoints = pathfinder.getPath();
                    if (pathPoints.size() >= 2)
                    {
                        for (uint32 i = 1; i < pathPoints.size() - 1; i++)
                        {
                            WorldPosition pathPoint(bot->GetMapId(), pathPoints[i].x, pathPoints[i].y, pathPoints[i].z);
                            if (selfInWater)
                            {
                                if (pathPoint.isInWater())
                                {
                                    prevPoint = pathPoint;
                                    continue;
                                }
                                if (!MoveTo(prevPoint))
                                {
                                    return MoveTo(pathPoint);
                                }
                                return true;
                            }
                        }
                    }
                    moveToPos = tarPos;
                    return MoveTo(moveToPos);
                }
            }
        }
    }

    bot->HandleEmoteState(0);
    if (!bot->IsStandState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);

    if (bot->IsNonMeleeSpellCasted(true))
    {
        bot->CastStop();
        ai->InterruptSpell();
    }

    AI_VALUE(LastMovement&, "last movement").Set(target);
    ClearIdleState();

#ifndef MANGOSBOT_ZERO
    if (bot->IsFreeFlying())
    {
        if (!bot->IsFlying() && target->IsFlying())
        {
            //Take off
            WorldPacket data(SMSG_SPLINE_MOVE_SET_FLYING, 9);
            data << bot->GetPackGUID();
            bot->SendMessageToSet(data, true);

            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FLYING2);
#endif
            if (!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
                bot->m_movementInfo.AddMovementFlag(MOVEFLAG_LEVITATING);
        }

        if (bot->IsFlying() && !target->IsFlying())
        {
            //Land
            bool needLand = false;

            if (const TerrainInfo* terrain = bot->GetTerrain())
            {
                float height = terrain->GetHeightStatic(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
                float ground = terrain->GetWaterOrGroundLevel(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), height);
                if (bot->GetPositionZ() < ground + 5.0f)
                    needLand = true;
            }
            if (needLand)
            {
                WorldPacket data(SMSG_SPLINE_MOVE_UNSET_FLYING, 9);
                data << bot->GetPackGUID();
                bot->SendMessageToSet(data, true);

                if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING))
                    bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING);
#ifdef MANGOSBOT_ONE
                if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FLYING2))
                    bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FLYING2);
#endif
                if (bot->m_movementInfo.HasMovementFlag(MOVEFLAG_LEVITATING))
                    bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_LEVITATING);

                if(!bot->m_movementInfo.HasMovementFlag(MOVEFLAG_FALLING))
                    bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_FALLING);
            }
        }
    }
#endif

    // Find jump shortcut
    if (ai->HasStrategy("follow jump", BotState::BOT_STATE_NON_COMBAT) && ai->AllowActivity())
    {
        WorldPosition botPos(bot);
        if (!botPos.isInWater())
        {
            bool tryJump = ai->DoSpecificAction("jump::follow", Event(), true);
            if (tryJump)
                return true;
        }
    }

    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE)
    {
        Unit* currentTarget = sServerFacade.GetChaseTarget(bot);
        if (currentTarget && currentTarget->GetObjectGuid() == target->GetObjectGuid() && sServerFacade.GetChaseAngle(bot) == angle && sServerFacade.GetChaseOffset(bot) == distance)
            return false;
    }

    mm.MoveFollow(target, distance, angle, true, sPlayerbotAIConfig.boostFollow);
    return true;
}

WorldPosition CalculatePerpendicularPoint(const WorldPosition& A, const WorldPosition& B, float offset, bool left = true)
{
    WorldPosition direction = (B - A);
    if (direction)
        direction = direction/direction.size();

    WorldPosition perpendicularDirection(0,-direction.getY(), direction.getX(), direction.getZ());

    if (!left)
    {
        perpendicularDirection.setX(-perpendicularDirection.getX());
        perpendicularDirection.setY(-perpendicularDirection.getY());
    }

    return B + (perpendicularDirection * offset);
}

bool MovementAction::ChaseTo(WorldObject* obj, float distance, float angle)
{
    if (!ai->CanMove())
    {
        sLog.outDetail("[BOT CHASE] %s: CanMove() blocked", bot->GetName());
        return false;
    }

    if (!ai->IsSafe(obj))
    {
        sLog.outDetail("[BOT CHASE] %s: IsSafe() blocked", bot->GetName());
        return false;
    }

#ifdef MANGOSBOT_TWO
    TransportInfo* transportInfo = bot->GetTransportInfo();
    if (transportInfo && transportInfo->IsOnVehicle())
    {
        Unit* vehicle = (Unit*)transportInfo->GetTransport();
        VehicleSeatEntry const* seat = vehicle->GetVehicleInfo()->GetSeatEntry(transportInfo->GetTransportSeat());
        if (!seat || !seat->HasFlag(SEAT_FLAG_CAN_CONTROL))
            return false;

        //vehicle->GetMotionMaster()->Clear();
        return MoveNear(obj, 30.0f);
        //vehicle->GetMotionMaster()->MoveChase((Unit*)obj, 30.0f, angle);
        //return true;
    }
#endif

    if (ai->HasStrategy("behind", BotState::BOT_STATE_COMBAT))
        angle = GetFollowAngle() / 3 + obj->GetOrientation() + M_PI;

    UpdateMovementState();

    bot->HandleEmoteState(0);
    if (!bot->IsStandState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);

#ifndef MANGOSBOT_ZERO
    if (bot->InArena())
        return MoveNear(obj, std::max(ATTACK_DISTANCE, distance));
#endif

    // Calculate the chase position
    const WorldPosition botPosition(bot);
    const WorldPosition targetPosition(obj);
    const Vector3 botPoint = botPosition.getVector3();
    const Vector3 targetPoint = targetPosition.getVector3();

    const float distanceToTarget = botPosition.distance(targetPosition);

    if (distanceToTarget > sPlayerbotAIConfig.sightDistance)
        return MoveTo(targetPosition.getMapId(), targetPosition.getX(), targetPosition.getY(), targetPosition.getZ());

    const Vector3 directionToTarget = (targetPoint - botPoint).directionOrZero();
    const Vector3 endPoint = botPoint + (directionToTarget * std::min(distance, distanceToTarget));
    WorldPosition endPosition(obj->GetMapId(), endPoint.x, endPoint.y, endPoint.z);
    endPosition.setZ(endPosition.getHeight());

    // twow-repo#541 (audit A14): with an empty hazards list every hazard check below can only log
    // (IsHazardNearPosition -> false, GeneratePathAvoidingHazards -> false), so skip the two path
    // searches and the LOS ray. Same end position, same MoveChase; only the detail log line differs.
    // Switch 0 = old path verbatim, the hazards value is not read here.
    const bool chaseHazardChecks = !sPlayerbotAIConfig.chaseSkipHazardPathWhenNoHazards ||
        !AI_VALUE(std::list<HazardPosition>, "hazards").empty();

    // Check if the end position is inside a hazard
    HazardPosition hazardPosition;
    if (chaseHazardChecks && IsHazardNearPosition(endPosition, &hazardPosition))
    {
        // Try to generate a nearby position outside the hazard
        const Vector3 hazardPoint = hazardPosition.first.getVector3();
        const float hazardRangeOffset = hazardPosition.second * 1.5f;

        // Generate point translated to the left
        Vector3 possibleEndPoint = CalculatePerpendicularPoint(endPoint, hazardPoint, hazardRangeOffset, true).getVector3();

        // Check if point is valid
        WorldPosition possibleEndPosition(bot->GetMapId(), possibleEndPoint.x, possibleEndPoint.y, possibleEndPoint.z);
        if (IsValidPosition(possibleEndPosition, botPosition))
        {
            endPosition.coord_x = possibleEndPoint.x;
            endPosition.coord_y = possibleEndPoint.y;
            endPosition.coord_z = possibleEndPoint.z;
        }
        else
        {
            // Generate point translated to the right
            possibleEndPoint = CalculatePerpendicularPoint(endPoint, hazardPoint, hazardRangeOffset, false).getVector3();

            endPosition.coord_x = possibleEndPoint.x;
            endPosition.coord_y = possibleEndPoint.y;
            endPosition.coord_z = possibleEndPoint.z;
        }
    }

    MotionMaster& mm = *bot->GetMotionMaster();

    // Prevent moving if requested to move into a hazard
    if (!chaseHazardChecks)
    {
        sLog.outDetail("[BOT CHASE] %s -> %s: dist=%.1f no hazards, hazard path checks skipped, using MoveChase", bot->GetName(), obj->GetName(), distanceToTarget);
    }
    else if (IsValidPosition(endPosition, botPosition))
    {
        std::vector<WorldPosition> path = botPosition.getPathTo(endPosition,bot);
        if (GeneratePathAvoidingHazards(path))
        {
            float distance = botPosition.getPathLength(path);
            mm.Clear(false, true);

            std::vector<G3D::Vector3> pointsArray = WorldPosition().toPointsArray(path);
#ifndef MANGOSBOT_TWO
            mm.MovePath(pointsArray, FORCED_MOVEMENT_RUN, false, false);
#else
            mm.MovePath(pointsArray, FORCED_MOVEMENT_RUN, false);
#endif
            sLog.outDetail("[BOT CHASE] %s -> %s: dist=%.1f target=%.1f pts=%u wait=%.2f (MovePath)",
                bot->GetName(), obj->GetName(), distanceToTarget, distance, (uint32)path.size(), distance / bot->GetSpeed(MOVE_RUN));
            WaitForReach(distance);
            return true;
        }
        sLog.outDetail("[BOT CHASE] %s -> %s: dist=%.1f no hazard-avoidance path (no hazards or unroutable), using MoveChase", bot->GetName(), obj->GetName(), distanceToTarget);
    }
    else
    {
        sLog.outDetail("[BOT CHASE] %s -> %s: dist=%.1f endPos invalid, falling back", bot->GetName(), obj->GetName(), distanceToTarget);
    }

    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE)
    {
        if (!bot->IsStopped() &&
            sServerFacade.GetChaseTarget(bot) == obj && 
            sServerFacade.GetChaseOffset(bot) == distance)
        {
            bot->SetTarget(obj); //Needed to keep chase going in combat.
            bot->Attack((Unit*)obj, false); //Needed to keep chase going in combat.
            return true;
        }
    }

    // charge
    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == EFFECT_MOTION_TYPE && !bot->IsStopped())
    {
        return false;
    }

    if (!ai->IsSafe(obj)) return false;

    // Find jump shortcut
    if (ai->HasStrategy("follow chase", BotState::BOT_STATE_NON_COMBAT) && ai->AllowActivity())
    {
        bool tryJump = ai->DoSpecificAction("jump::chase", Event(), true);
        if (tryJump)
            return true;
    }

    if (!endPosition.isValid()) return false;
    if (angle > 20) angle = 0;

    bot->SetTarget(obj); //Needed to keep chase going in combat.
    bot->Attack((Unit*)obj, false); //Needed to keep chase going in combat.

    mm.MoveChase((Unit*)obj, distance, angle);
    float dist = sServerFacade.GetDistance2d(bot, obj);
    float distDiff = dist > distance ? dist - distance : 0.f;
    sLog.outDetail("[BOT CHASE] %s -> %s: dist=%.1f target=%.1f wait=%.2f (MoveChase)",
        bot->GetName(), obj->GetName(), dist, distance, distDiff / bot->GetSpeed(MOVE_RUN));
    WaitForReach(distDiff);

    return true;
}

float MovementAction::MoveDelay(float distance)
{
    return distance / bot->GetSpeed(MOVE_RUN);
}

// #303: one correlated follow-state line for a bot of a real player, so a
// stuck follow can be explained from the log before anyone resets the bot.
static void LogFollowDiag(PlayerbotAI* ai, Player* bot, Unit* target, char const* point)
{
    if (!sPlayerbotAIConfig.followDiagnostics || !ai || !bot || !target || !ai->HasRealPlayerMaster())
        return;

    // At most once per bot every 5 seconds.
    Value<int32>* last = ai->GetAiObjectContext()->GetValue<int32>("manual int", "follow diag at");
    int32 const now = int32(time(nullptr));
    if (last->Get() && now - last->Get() < 5)
        return;
    last->Set(now);

    MotionMaster* mm = bot->GetMotionMaster();
    Unit* chase = sServerFacade.GetChaseTarget(bot);
    sLog.outBasic("[FollowDiag] point=%s bot=%u target=%u bot_map=%u bot_inst=%u target_map=%u target_inst=%u "
        "bot_tguid=%u bot_transport=%u target_tguid=%u target_transport=%u mg=%u chase=%u dist=%.1f "
        "bot_pos=%.1f,%.1f,%.1f target_pos=%.1f,%.1f,%.1f follow=%u stay=%u passive=%u state=%u teleporting=%u",
        point, bot->GetGUIDLow(), target->GetGUIDLow(), bot->GetMapId(), bot->GetInstanceId(),
        target->GetMapId(), target->GetInstanceId(),
        bot->m_movementInfo.t_guid.GetCounter(), bot->GetTransport() ? 1 : 0,
        target->m_movementInfo.t_guid.GetCounter(), target->GetTransport() ? 1 : 0,
        mm ? uint32(mm->GetCurrentMovementGeneratorType()) : 0, chase ? chase->GetGUIDLow() : 0,
        sServerFacade.GetDistance2d(bot, target),
        bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
        target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(),
        ai->HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) ? 1 : 0,
        ai->HasStrategy("stay", BotState::BOT_STATE_NON_COMBAT) ? 1 : 0,
        ai->HasStrategy("passive", BotState::BOT_STATE_COMBAT) ? 1 : 0,
        uint32(ai->GetState()), bot->IsBeingTeleported() ? 1 : 0);
}

bool MovementAction::FollowOnTransport(Unit* target)
{
    // #303: t_guid alone is not proof of a transport. The Core clears it only
    // when a server-side transport removes the passenger, and a player's t_guid
    // comes from the client (e.g. the Deeprun Tram). A stale bot t_guid without
    // a transport is cleared; a mismatch with no transport on either side is no
    // reason to stop - that used to freeze follow within sight distance.
    if (!bot->GetTransport() && !bot->m_movementInfo.t_guid.IsEmpty())
    {
        LogFollowDiag(ai, bot, target, "stale_transport_guid");
        bot->m_movementInfo.ClearTransportData();
        bot->m_movementInfo.RemoveMovementFlag(MOVEFLAG_ONTRANSPORT);
    }

    bool const onDifferentTransports = bot->m_movementInfo.t_guid != target->m_movementInfo.t_guid &&
        (bot->GetTransport() || target->GetTransport());
    if (onDifferentTransports && sServerFacade.IsDistanceLessOrEqualThan(sServerFacade.GetDistance2d(bot, target), sPlayerbotAIConfig.sightDistance))
    {
        LogFollowDiag(ai, bot, target, "transport_switch");
        ai->StopMoving();
        bool sendHeartbeat = false;

        if (GenericTransport* pMyTransport = bot->GetTransport())
        {
            sendHeartbeat = true;
            pMyTransport->RemovePassenger(bot);
            bot->Relocate(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
        }

        if (GenericTransport* pHisTransport = target->GetTransport())
        {
            sendHeartbeat = true;
            bot->Relocate(target->GetPositionX(), target->GetPositionY(), target->GetPositionZ());
            pHisTransport->AddPassenger(bot);
        }

        if (sendHeartbeat)
            bot->SendHeartBeat();

        return true;
    }

    return false;
}


void MovementAction::WaitForReach(float distance)
{
    float duration = 1000.0f * MoveDelay(distance) + sPlayerbotAIConfig.reactDelay;
    if (duration > sPlayerbotAIConfig.maxWaitForMove)
        duration = sPlayerbotAIConfig.maxWaitForMove;

    /*Unit* target = *ai->GetAiObjectContext()->GetValue<Unit*>("current target");
    Unit* player = *ai->GetAiObjectContext()->GetValue<Unit*>("enemy player target");
    if ((player || target) && duration > sPlayerbotAIConfig.globalCoolDown)
        duration = sPlayerbotAIConfig.globalCoolDown;*/

    if (duration < 0.0f)
        duration = 0.0f;

    SetDuration(duration);
}

void MovementAction::WaitForReach(const Movement::PointsArray& path)
{
    float distance = 0.0f;
    if(!path.empty())
    {
        const Vector3* previousPoint = &path[0]; 
        for (auto it = path.begin() + 1; it != path.end(); ++it)
        {
            const Vector3& pathPoint = (*it);
            distance += (*previousPoint - pathPoint).length();
            previousPoint = &pathPoint;
        }
    }

    WaitForReach(distance);
}

namespace
{
// twow-repo#602 (AiPlayerbot.Rotation.MeleeFleeBreak, MFB-W 23.10.): one flee dispatch for the break's loop test, in both
// Flee() branches; nothing when the switch is off or does not apply to the bot (cohort A, ranged without .Ranged).
void RecordFleeBreakDispatch(PlayerbotAI* botAi, Player* bot, LastMovement& lm, time_t now)
{
    namespace mfb = ai::melee_flee_break;
    if (!sPlayerbotAIConfig.rotationMeleeFleeBreak || !mfb::Applies(sPlayerbotAIConfig.rotationMeleeFleeBreak, bot->GetGUIDLow(),
            botAi->IsRanged(bot), sPlayerbotAIConfig.rotationMeleeFleeBreakRanged))
        return;
    lm.fleeBreakCount = mfb::NextCount(int64(now), int64(lm.fleeBreakAttempt), lm.fleeBreakCount,
        int64(sPlayerbotAIConfig.returnDelay / 1000));
    lm.fleeBreakAttempt = now;
}
}

bool MovementAction::Flee(Unit *target)
{
    Player* master = GetMaster();
    if (!target)
        target = master;

    if (!target)
        return false;

    if (!sPlayerbotAIConfig.fleeingEnabled)
        return false;

    if (!ai->CanMove())
    {
        ai->TellError(GetMaster(), "I am stuck while fleeing");
        return false;
    }

    HostileReference* ref = sServerFacade.GetThreatManager(target).getCurrentVictim();
    const bool isTarget = ref && ref->getTarget() == bot;

    time_t lastFlee = AI_VALUE(LastMovement&, "last movement").lastFlee;
    time_t now = time(0);
    uint32 fleeDelay = urand(2, sPlayerbotAIConfig.returnDelay / 1000);

    // let hunter kite mob
    if (isTarget && bot->getClass() == CLASS_HUNTER)
    {
        fleeDelay = 1;
    }

    if (lastFlee && sServerFacade.isMoving(bot))
    {
        if ((now - lastFlee) <= fleeDelay)
        {
            return true;
        }
    }
    
    const bool isHealer = ai->IsHeal(bot);
    const bool isTank = ai->IsTank(bot);
    const bool isDps = !isHealer && !isTank;
    const bool isRanged = ai->IsRanged(bot);
    const bool needHealer = !isHealer && AI_VALUE2(uint8, "health", "self target") < 50;

    Unit* fleeTarget = nullptr;
    Group* group = bot->GetGroup();
    if (group)
    {
        Unit* spareTarget = nullptr;
        std::vector<Unit*> possibleTargets;
        const float minFleeDistance = 5.0f;
        const float maxFleeDistance = isTarget ? 40.0f : ai->GetRange("spell") * 1.5;
        const float minRangedTargetDistance = ai->GetRange("spell") / 2 + ai->GetRange("follow");

        for (GroupReference* gref = group->GetFirstMember(); gref; gref = gref->next())
        {
            Player* groupMember = gref->getSource();

            // Ignore group member if is not alive or on a different zone
            if (!groupMember || groupMember->IsBeingTeleported() || groupMember == bot || groupMember == master || !sServerFacade.IsAlive(groupMember) || bot->GetMapId() != groupMember->GetMapId() || !SameMapObject(bot, groupMember))   // twow-repo#697: same Map object (reads the member's AI values below)
                continue;

            // Don't flee to group member if too close or too far
            float const distanceToGroupMember = sServerFacade.GetDistance2d(bot, groupMember);
            if (distanceToGroupMember < minFleeDistance || distanceToGroupMember > maxFleeDistance)
                continue;

            if (PlayerbotAI* groupMemberBotAi = GetBotAI(groupMember))
            {
                // Ignore if the group member is affected by an aoe spell
                if (groupMemberBotAi->GetAiObjectContext()->GetValue<bool>("has area debuff", "self target")->Get())
                    continue;
            }

            // If the bot is currently being targeted
            if(isTarget)
            {
                // Try to flee to tank
                if (ai->IsTank(groupMember))
                {
                    float distanceToTank = sServerFacade.GetDistance2d(bot, groupMember);
                    float distanceToTarget = sServerFacade.GetDistance2d(bot, target);
                    if (distanceToTank > minFleeDistance && distanceToTank < maxFleeDistance)
                    {
                        possibleTargets.push_back(groupMember);
                    }
                }
            }
            else
            {
                // Try to flee to healers (group healers together or approach a healer if needed)
                if ((isHealer && ai->IsHeal(groupMember)) || needHealer)
                {
                    const float distanceToTarget = sServerFacade.GetDistance2d(groupMember, target);
                    if (distanceToTarget > minRangedTargetDistance && (needHealer || groupMember->IsWithinLOSInMap(target, true)))
                    {
                        possibleTargets.push_back(groupMember);
                    }
                }
                // Try to flee to ranged (group ranged together)
                else if (isRanged && ai->IsRanged(groupMember))
                {
                    const float distanceToTarget = sServerFacade.GetDistance2d(groupMember, target);
                    if (distanceToTarget > minRangedTargetDistance && distanceToTarget < ai->GetRange("spell") &&
                        groupMember->IsWithinLOSInMap(target, true))
                    {
                        possibleTargets.push_back(groupMember);
                    }
                }
            }
        }

        if (!possibleTargets.empty())
        {
            fleeTarget = possibleTargets[urand(0, possibleTargets.size() - 1)];
        }
        else
        {
            // If nothing was found, let's try the master
            if (master && sServerFacade.IsAlive(master) && master->IsWithinLOSInMap(target, true))
            {
                // Don't flee to group member if too close or too far
                float const distanceToMaster = sServerFacade.GetDistance2d(bot, master);
                if (distanceToMaster > minFleeDistance && distanceToMaster < maxFleeDistance)
                {
                    if(isRanged)
                    {
                        const float distanceToTarget = sServerFacade.GetDistance2d(master, target);
                        if (distanceToTarget > minRangedTargetDistance && distanceToTarget < ai->GetRange("spell"))
                        {
                            fleeTarget = master;
                        }
                    }
                    else
                    {
                        fleeTarget = master;
                    }
                }
            }
        }
    }

    bool succeeded = false;
    if (fleeTarget)
    {
        succeeded = MoveNear(fleeTarget);
    }

    if (!ai->HasRealPlayerMaster() && !ai->IsRealPlayer(target))
    {
        bool fullDistance = false;
        if (target->IsPlayer())
            fullDistance = true;
        if (WorldPosition(bot).isOverworld())
            fullDistance = true;

        float distance = fullDistance ? (ai->GetRange("flee") * 2) : ai->GetRange("flee");

        MotionMaster* mm = bot->GetMotionMaster();

        // twow-repo#602 (c) (AiPlayerbot.Rotation.FleeAway): the core adds the chase angle to the enemy's facing, so the angle is
        // relative to it (straight away from the enemy on the bot's side), and a flee chase of the same enemy is kept for
        // ReissueMs instead of being re-issued with a new angle every pass (the old test below compares GetChaseOffset, which
        // reads 0, and GetChaseTarget is the bot's victim). Its own block in front of the unchanged old one (off path).
        // Rotation.FleeAway.Scope (26.10.): a bot of the mode's cohort outside the scope takes the old chase, counted as out_of_scope.
        // Only scope 2 asks for the pet: GetPet() resets a stale pet guid, so scopes 0 and 1 leave the old path untouched.
        bool fleeAway = ai::flee_away::Applies(sPlayerbotAIConfig.rotationFleeAway, bot->GetGUIDLow());
        if (fleeAway && !ai::flee_away::InScope(sPlayerbotAIConfig.rotationFleeAwayScope, bot->getClass() == CLASS_HUNTER,
                sPlayerbotAIConfig.rotationFleeAwayScope == 2 && bot->GetPet() && bot->GetPet()->IsAlive()))
        {
            ai::flee_away::counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0].outOfScope.fetch_add(1, std::memory_order_relaxed);
            fleeAway = false;
        }
        if (fleeAway)
        {
            LastMovement& lm = AI_VALUE(LastMovement&, "last movement");
            ai::flee_away::Counters& count = ai::flee_away::counters[ai::cohort::InB(bot->GetGUIDLow()) ? 1 : 0];
            uint32 const nowMs = WorldTimer::getMSTime();
            bool const chasing = mm->GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE;
            bool const sameEnemy = lm.fleeChaseTarget == target->GetObjectGuid();
            if (ai::flee_away::KeepChase(chasing, sameEnemy, WorldTimer::getMSTimeDiff(lm.fleeChaseMs, nowMs)))
            {
                count.kept.fetch_add(1, std::memory_order_relaxed);
                RecordFleeBreakDispatch(ai, bot, lm, now);   // twow-repo#602 MFB-W
                return true;
            }
            (chasing && sameEnemy ? count.reaimed : count.issued).fetch_add(1, std::memory_order_relaxed);
            mm->MoveChase(target, distance, ai::flee_away::RelativeAngle(target->GetAngle(bot), target->GetOrientation()));
            lm.fleeChaseTarget = target->GetObjectGuid();
            lm.fleeChaseMs = nowMs;
            RecordFleeBreakDispatch(ai, bot, lm, now);   // twow-repo#602 MFB-W
            return true;
        }

        if (mm->GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE)
        {
            // Penqle's ChaseMovementGenerator is templated; ServerFacade returns safe defaults.
            if (sServerFacade.GetChaseTarget(bot) == target && sServerFacade.GetChaseOffset(bot) == distance)
            {
                RecordFleeBreakDispatch(ai, bot, AI_VALUE(LastMovement&, "last movement"), now);   // twow-repo#602 MFB-W
                return true;
            }
        }

        mm->MoveChase(target, distance, WorldPosition(bot).getAngleTo(target));
        RecordFleeBreakDispatch(ai, bot, AI_VALUE(LastMovement&, "last movement"), now);   // twow-repo#602 MFB-W
        return true;
    }

    // Generate a position to flee
    if(!succeeded)
    {
        if (lastFlee && bot->GetGroup())
        {
            if (!lastFlee)
            {
                AI_VALUE(LastMovement&, "last movement").lastFlee = now;
            }
            else
            {
                if ((now - lastFlee) > fleeDelay)
                {
                    AI_VALUE(LastMovement&, "last movement").lastFlee = 0;
                }
                else
                {
                    succeeded = false;
                }
            }
        }
        bool fullDistance = false;
        if (target->IsPlayer())
            fullDistance = true;
        if (WorldPosition(bot).isOverworld())
            fullDistance = true;

        FleeManager manager(bot, fullDistance ? (ai->GetRange("flee") * 2) : ai->GetRange("flee"), bot->GetAngle(target) + M_PI);
        if (!manager.isUseful())
        {
            return false;
        }

        if (!urand(0, 50) && ai->HasStrategy("emote", BotState::BOT_STATE_NON_COMBAT))
        {
            std::vector<uint32> sounds;
            sounds.push_back(304); // guard
            sounds.push_back(306); // flee
            ai->PlayEmote(sounds[urand(0, sounds.size() - 1)]);
        }

        float rx, ry, rz;
        if (!manager.CalculateDestination(&rx, &ry, &rz))
        {
            ai->TellError(GetMaster(), "Nowhere to flee");
            return false;
        }

        if(MoveTo(target->GetMapId(), rx, ry, rz))
        {
            LastMovement& lm = AI_VALUE(LastMovement&, "last movement");
            // Count successive flee dispatches so FleeMultiplier can detect a flee loop and
            // hand priority back to spellcasting. A dispatch within the return window of the
            // previous one is "subsequent" (loop); otherwise it's a fresh flee episode.
            if (lm.lastFleeAttempt && (now - lm.lastFleeAttempt) <= (time_t)(sPlayerbotAIConfig.returnDelay / 1000))
                lm.fleeCount++;
            else
                lm.fleeCount = 1;
            lm.lastFleeAttempt = now;
            RecordFleeBreakDispatch(ai, bot, lm, now);   // twow-repo#602 MFB-W
            lm.lastFlee = time(0);
            succeeded = true;
        }
    }

    return succeeded;
}

void MovementAction::ClearIdleState()
{
    context->GetValue<time_t>("stay time")->Set(0);
    context->GetValue<ai::PositionMap&>("position")->Get()["random"].Reset();
}

bool MovementAction::IsValidPosition(const WorldPosition& position, const WorldPosition& visibleFromPosition)
{
    const WorldPosition botPosition(bot);
    return botPosition.canPathTo(position, bot) &&
           MaNGOS::IsValidMapCoord(position.getX(), position.getY(), position.getZ(), 0.0f) &&
           position.IsInLineOfSight(visibleFromPosition, bot->GetCollisionHeight()) &&
           !IsHazardNearPosition(position);
}

bool MovementAction::IsHazardNearPosition(const WorldPosition& position, HazardPosition* outHazard)
{
    AiObjectContext* context = GetBotAI(bot)->GetAiObjectContext();
    std::list<HazardPosition> hazards = AI_VALUE(std::list<HazardPosition>, "hazards");
    if (!hazards.empty())
    {
        for (const HazardPosition& hazard : hazards)
        {
            const WorldPosition& hazardPosition = hazard.first;
            const float hazardRange = hazard.second;
            const float distance = position.distance(hazardPosition);
            if (distance <= hazardRange)
            {
                if (outHazard)
                {
                    *outHazard = hazard;
                }

                return true;
            }
        }
    }

    return false;
}

bool MovementAction::GeneratePathAvoidingHazards(std::vector<WorldPosition>& movePath)
{
    std::list<HazardPosition> hazards = AI_VALUE(std::list<HazardPosition>, "hazards");
    if (hazards.empty())
        return false;

    std::vector<WorldPosition> collidingHazards;
    bool pathModified = false;

    // Start the iteration on the second point (the first and last points can't be modified)
    bool firstPoint = true;
    uint8 pointsInserted = 0;
    const uint8 maxPointsInserted = 20;
    WorldPosition previousPosition = movePath.front();
    for (uint32 i = 1; i < movePath.size() - 1; i++)
    {
        bool pointInserted = false;
        WorldPosition pathPoint = movePath[i];
        for (auto& [hazardPosition, hazardRange] : hazards)
        {
            const float hazardRangeOffset = hazardRange * 1.5f;

            // Check if the path point is inside a hazard
            {
                const float distanceToHazard = pathPoint.distance(hazardPosition);
                if (distanceToHazard <= hazardRange)
                {
                    collidingHazards.push_back(hazardPosition);

                    // Move the point out of the hazard range in perpendicular from previous point
                    // Generate point translated to the left
                    WorldPosition possiblePathPoint = CalculatePerpendicularPoint(previousPosition, hazardPosition, hazardRangeOffset, true);

                    // Check if point is valid
                    WorldPosition possiblePathPosition(bot->GetMapId(), possiblePathPoint.getX(), possiblePathPoint.getY(), possiblePathPoint.getZ());
                    if (IsValidPosition(possiblePathPosition, previousPosition))
                    {
                        pathModified = true;
                        pathPoint = possiblePathPoint;
                    }
                    else
                    {
                        // Generate point translated to the right
                        possiblePathPoint = CalculatePerpendicularPoint(previousPosition, hazardPosition, hazardRangeOffset, false);

                        // Check if point is valid
                        WorldPosition possiblePathPosition(bot->GetMapId(), possiblePathPoint.getX(), possiblePathPoint.getY(), possiblePathPoint.getZ());
                        if (IsValidPosition(possiblePathPosition, previousPosition))
                        {
                            pathModified = true;
                            pathPoint = possiblePathPoint;
                        }
                    }
                }
            }

            // Check if the line between the previous point and the current point goes through a hazard
            // Don't check for the line between the first point and second
            if (!firstPoint && (pointsInserted < maxPointsInserted))
            {
                WorldPosition directionFromPreviousPoint = (pathPoint - previousPosition);
                const float distanceToPreviousPoint = std::max(directionFromPreviousPoint.size(), 0.0001f);
                directionFromPreviousPoint = directionFromPreviousPoint / distanceToPreviousPoint;
                WorldPosition inBetweenPathPoint = previousPosition + (directionFromPreviousPoint * distanceToPreviousPoint * 0.5f);

                // Check if the point between path points is inside a hazard
                WorldPosition directionFromHazard = (inBetweenPathPoint - hazardPosition);
                const float distanceToHazard = std::max(directionFromHazard.size(), 0.0001f);
                if (distanceToHazard <= hazardRange)
                {
                    collidingHazards.push_back(hazardPosition);

                    // If so generate a new path point to go around it
                    inBetweenPathPoint = hazardPosition + ((directionFromHazard / distanceToHazard) * hazardRangeOffset);

                    // Check if the point is valid
                    WorldPosition inBetweenPathPosition(bot->GetMapId(), inBetweenPathPoint.getX(), inBetweenPathPoint.getY(), inBetweenPathPoint.getZ());
                    if (IsValidPosition(inBetweenPathPosition, previousPosition))
                    {
                        // Insert the new point to the path (before current point)
                        pathModified = true;
                        pointInserted = true;
                        movePath.insert(movePath.begin() + i, inBetweenPathPoint);
                        pointsInserted++;
                        continue;
                    }
                }
            }
        }

        if (pointInserted)
        {
            // Go back one step to validate the inserted point and move to next loop
            i--;
        }
        else
        {
            firstPoint = false;
            previousPosition.coord_x = pathPoint.getX();
            previousPosition.coord_y = pathPoint.getY();
            previousPosition.coord_z = pathPoint.getZ();
        }
    }

    if (pathModified && !movePath.empty())
    {
        if (ai->HasStrategy("debug move", BotState::BOT_STATE_COMBAT))
        {
            for (auto& pathPoint : movePath)
            {
                bot->SummonCreature(1, pathPoint.getX(), pathPoint.getY(), pathPoint.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
            }

            for (auto& hazards : collidingHazards)
            {
                bot->SummonCreature(15631, hazards.getX(), hazards.getY(), hazards.getZ(), 0.0f, TEMPSPAWN_TIMED_DESPAWN, 5000.0f);
            }
        }

        return true;
    }

    return false;
}

bool FleeAction::Execute(Event& event)
{
    return Flee(AI_VALUE(Unit*, "current target"));
}

bool FleeWithPetAction::Execute(Event& event)
{
    Pet* pet = bot->GetPet();
    if (pet)
    {
        UnitAI* creatureAI = ((Creature*)pet)->AI();
        if (creatureAI)
        {
            creatureAI->SetReactState(REACT_PASSIVE);
            pet->AttackStop();
        }
    }

    return Flee(AI_VALUE(Unit*, "current target"));
}

bool RunAwayAction::Execute(Event& event)
{
    return Flee(AI_VALUE(Unit*, "master target"));
}

namespace
{
// twow-repo#703 item 3 (AiPlayerbot.Loot.MoveGiveUp, LootGiveUpPolicy.h): one try of a roster bot on its own at its loot target.
// No progress (>= 1 yd nearer than its best) for 30 s of continuous trying with >= 5 tries: the loot target is reset, the
// object leaves the bot's loot list for 600 s (LootObjectStack::GiveUp), one [LootGiveUp] line; returns true then.
bool LootMoveGiveUp(PlayerbotAI* ai, Player* bot, LootObject const& loot, WorldObject* wo)
{
    if (!ai::cohort::Applies(sPlayerbotAIConfig.lootMoveGiveUp, bot->GetGUIDLow()) || !IsRosterBotOnItsOwn(ai))
        return false;
    namespace lg = ai::loot_giveup;
    LootObjectStack* stack = ai->GetAiObjectContext()->GetValue<LootObjectStack*>("available loot")->Get();
    lg::Try& state = stack->MoveTry();
    int64 const now = int64(time(nullptr));
    if (lg::Next(state, loot.guid.GetRawValue(), bot->GetDistance(wo), now) != lg::Step::GiveUp)
        return false;
    sLog.outBasic("[LootGiveUp] bot=%u guid=%llu entry=%u dist_start=%.1f dist_best=%.1f tries=%u waited_s=%lld mode=%u",
        bot->GetGUIDLow(), (unsigned long long)loot.guid.GetRawValue(), wo->GetEntry(), state.distStart, state.distBest,
        state.tries, (long long)(now - state.begun), sPlayerbotAIConfig.lootMoveGiveUp);
    ai->GetAiObjectContext()->GetValue<LootObject>("loot target")->Set(LootObject());
    stack->GiveUp(loot.guid, now);
    state = lg::Try();
    return true;
}
}

bool MoveToLootAction::Execute(Event& event)
{
    LootObject loot = AI_VALUE(LootObject, "loot target");
    // twow-repo#333 T28b (AiPlayerbot.Gathering.PaceReach): this follows the loot target without a distance cap - a far pick
    // not opened 20 s after its pick, or with a strong hostile near its node, ends here while the bot is beyond the loot
    // distance (loot target reset, the node on the miss list).
    if (sPlayerbotAIConfig.gatheringPaceReach && GatheringPaceTimeout(ai, loot))
        return false;
    if (!loot.IsLootPossible(bot))
    {
        sLog.outDebug("[BOT LOOT] %s: MoveToLoot abort guid=%lu (IsLootPossible=false)",
            bot->GetName(), loot.guid.GetRawValue());
        if (ai->HasStrategy("debug loot", BotState::BOT_STATE_NON_COMBAT))
        {
            WorldObject* wo = loot.GetWorldObject(bot);

            if (!wo)
            {
                ai->TellPlayerNoFacing(GetMaster(), "Can not move to loot " + std::to_string(loot.guid) +  " because it no longer exists.");
            }
            else
            {
                ai->TellPlayerNoFacing(GetMaster(), "Can not move to loot " + ChatHelper::formatWorldobject(wo) + " because it is not possible to loot.");
            }
        }

        return false;
    }

    WorldObject *wo = loot.GetWorldObject(bot);

    // twow-repo#703 item 3 (AiPlayerbot.Loot.MoveGiveUp): after the hold / abort checks above, before the move - a loot target
    // the bot comes no nearer to is given up (no endless move-to-loot loop). Key 0 (default): no state, as before.
    if (sPlayerbotAIConfig.lootMoveGiveUp && wo && LootMoveGiveUp(ai, bot, loot, wo))
        return false;

    if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT) || ai->HasStrategy("debug loot", BotState::BOT_STATE_NON_COMBAT))
    {
        std::ostringstream out;
        out << "Moving to loot " << ChatHelper::formatWorldobject(wo);
        ai->TellPlayerNoFacing(GetMaster(), out);
    }

    bool los = sServerFacade.IsWithinLOSInMap(bot, wo);
    float dist = sServerFacade.GetDistance2d(bot, wo);
    bool moved = los ? MoveNear(wo, sPlayerbotAIConfig.contactDistance) : MoveTo(WorldPosition(wo));
    sLog.outDebug("[BOT LOOT] %s: MoveToLoot guid=%lu dist=%.1f los=%d via=%s result=%d",
        bot->GetName(), loot.guid.GetRawValue(), dist, los ? 1 : 0, los ? "MoveNear" : "MoveTo", moved ? 1 : 0);
    return moved;
}

bool MoveOutOfEnemyContactAction::Execute(Event& event)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    return MoveTo(target, sPlayerbotAIConfig.contactDistance);
}

bool MoveOutOfEnemyContactAction::isUseful()
{
    return MovementAction::isUseful() && AI_VALUE2(bool, "inside target", "current target");
}

bool SetFacingTargetAction::Execute(Event& event)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    if (bot->IsTaxiFlying())
        return true;

    sServerFacade.SetFacingTo(bot, target);
    //SetDuration(sPlayerbotAIConfig.globalCoolDown);
    return true;
}

bool SetFacingTargetAction::isUseful()
{
    return !AI_VALUE2(bool, "facing", "current target");
}

bool SetFacingTargetAction::isPossible()
{
    if (sServerFacade.IsFrozen(bot) || bot->IsPolymorphed() ||
        (sServerFacade.UnitIsDead(bot) && !bot->HasFlag(PLAYER_FLAGS, PLAYER_FLAGS_GHOST)) ||
        bot->IsBeingTeleported() ||
        bot->HasAuraType(SPELL_AURA_MOD_CONFUSE) || sServerFacade.IsCharmed(bot) ||
        bot->HasAuraType(SPELL_AURA_MOD_STUN) || bot->IsTaxiFlying() ||
        bot->hasUnitState(UNIT_STAT_CAN_NOT_REACT_OR_LOST_CONTROL))
        return false;

    return true;
}

bool SetBehindTargetAction::Execute(Event& event)
{
    Unit* target = AI_VALUE(Unit*, "current target");
    if (!target)
        return false;

    float angle = GetFollowAngle() / 3 + target->GetOrientation() + M_PI / 2.0f;

    float distance = bot->GetCombinedCombatReach(target, true) * 0.8f;
    float x = target->GetPositionX() + cos(target->GetOrientation()) * -1.0f * distance,
        y = target->GetPositionY() + sin(target->GetOrientation()) * -1.0f * distance,
        z = target->GetPositionZ();
    bot->UpdateGroundPositionZ(x, y, z);

    // prevent going into terrain
    float ox, oy, oz;
    target->GetPosition(ox, oy, oz);
#ifdef MANGOSBOT_TWO
    target->GetMap()->GetHitPosition(ox, oy, oz + bot->GetCollisionHeight(), x, y, z, bot->GetPhaseMask(), -0.5f);
#else
    target->GetMap()->GetHitPosition(ox, oy, oz + bot->GetCollisionHeight(), x, y, z, -0.5f);
#endif

    const bool isLos = target->IsWithinLOS(x, y, z + bot->GetCollisionHeight(), true);
    bool moved = MoveTo(bot->GetMapId(), x, y, z);
    if (!moved && !isLos)
    {
        distance = sPlayerbotAIConfig.contactDistance;
        x = target->GetPositionX() + cos(angle) * distance;
        y = target->GetPositionY() + sin(angle) * distance;
        z = target->GetPositionZ();
        bot->UpdateGroundPositionZ(x, y, z);
        moved = MoveTo(bot->GetMapId(), x, y, z);
    }

    return moved;
}

bool SetBehindTargetAction::isUseful()
{
    if(!MovementAction::isUseful())
        return false;

    Unit* target = AI_VALUE(Unit*, "current target");
    if (target && !bot->IsFacingTargetsBack(target))
    {
        // Don't move behind if the target is too far away
        const float distance = bot->GetDistance(target, false);
        return distance <= 15.0f;
    }

    return false;
}

bool SetBehindTargetAction::isPossible()
{
    if(MovementAction::isPossible())
    {
        // Check if the target is targeting the bot
        Unit* target = AI_VALUE(Unit*, "current target");
        if (target)
        {
            // If the target is a player
            Player* playerTarget = dynamic_cast<Player*>(target);
            if(playerTarget)
            {
                return bot->GetObjectGuid() != playerTarget->GetSelectionGuid();
            }
            // If the target is a NPC
            else 
            {
                return !(target->GetVictim() && (target->GetVictim()->GetObjectGuid() == bot->GetObjectGuid()));
            }
        }
    }

    return false;
}

bool MoveOutOfCollisionAction::Execute(Event& event)
{
    WorldPosition botPos(bot);
    float gx, gy, gz;
    gx = botPos.getX();
    gy = botPos.getY();
    gz = botPos.getZ();

    uint32 tries = 1;
    for (; tries < 10; ++tries)
    {
        gx = botPos.getX();
        gy = botPos.getY();
        gz = botPos.getZ();
#ifndef MANGOSBOT_TWO  
        if (bot->GetMap()->GetReachableRandomPointOnGround(gx, gy, gz, ai->GetRange("follow")))
#else
        if (bot->GetMap()->GetReachableRandomPointOnGround(bot->GetPhaseMask(), gx, gy, gz, ai->GetRange("follow")))
#endif
        {
            return MoveTo(bot->GetMapId(), gx, gy, gz);
        }
    }

    // old style
    float angle = M_PI * 2000 / (float)urand(1, 1000);
    float distance = ai->GetRange("follow");
    return MoveTo(bot->GetMapId(), bot->GetPositionX() + cos(angle) * distance, bot->GetPositionY() + sin(angle) * distance, bot->GetPositionZ());
}

bool MoveOutOfCollisionAction::isUseful()
{
    if(!MovementAction::isUseful())
        return false;

#ifdef MANGOSBOT_TWO
    // do not avoid collision on vehicle
    if (ai->IsInVehicle())
        return false;
#endif

    return AI_VALUE2(bool, "collision", "self target") && ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid> >("nearest friendly players")->Get().size() < 15 &&
        ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid> >("nearest non bot players")->Get().size() > 0;
}

bool MoveRandomAction::Execute(Event& event)
{
    //uint32 randnum = bot->GetGUIDLow();                            //Semi-random but fixed number for each bot.
    //uint32 cycle = floor(WorldTimer::getMSTime() / (1000*60));     //Semi-random number adds 1 each minute.

    //randnum = ((randnum + cycle) % 1000) + 1;

    uint32 randnum = urand(1, 2000);

    float angle = M_PI  * (float)randnum / 1000; //urand(1, 1000);
    float distance = urand(20,200);

    return MoveTo(bot->GetMapId(), bot->GetPositionX() + cos(angle) * distance, bot->GetPositionY() + sin(angle) * distance, bot->GetPositionZ());
}

bool MoveRandomAction::isUseful()
{    
    return !ai->HasRealPlayerMaster() && ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid> >("nearest friendly players")->Get().size() > urand(25, 100);
}

bool MoveToAction::Execute(Event& event)
{
    std::list<GuidPosition> guidList = AI_VALUE_SAFE(std::list<GuidPosition>, getQualifier());

    if (guidList.empty())
        return false;

    GuidPosition guid = guidList.front();

    return MoveTo(guid.getMapId(), guid.getX(), guid.getY(), guid.getZ());
}

bool JumpAction::isUseful()
{
    return bot->IsInWorld() && ai->HasPlayerNearby() && !ai->IsJumping();
}

bool JumpAction::Execute(ai::Event &event)
{
    // don't jump while casting without real player command
    if (!event.getOwner() && bot->IsNonMeleeSpellCasted(false, false, true))
        return false;

    std::string param = event.getParam();
    std::string qualify = getQualifier();
    std::string options = !param.empty() ? param : !qualify.empty() ? qualify : "";
    bool jumpInPlace = false;
    bool jumpBackward = false;
    bool showLanding = false;
    bool isRtsc = false;
    bool toPosition = false;

    // only show landing
    if (options.find("show") != std::string::npos && options.size() > 5)
    {
        options = options.substr(5);
        showLanding = true;
    }
    // to position
    if (options.find("position") != std::string::npos && options.size() > 9)
    {
        options = options.substr(9);
        toPosition = true;
    }
    // rtsc stuff
    if (options == "rtsc")
    {
        isRtsc = true;
    }
    // handle options
    if (options.empty() || options == "i" || options == "inplace")
    {
        jumpInPlace = true;
    }
    if (options == "r" || options == "random")
    {
        jumpInPlace = frand(0.0f, 1.0f) < sPlayerbotAIConfig.jumpInPlaceChance;
        jumpBackward = frand(0.0f, 1.0f) < sPlayerbotAIConfig.jumpBackwardChance;
        if (sServerFacade.isMoving(bot) || bot->IsMounted())
        {
            jumpInPlace = false;
        }
        if (jumpInPlace)
            jumpBackward = false;
    }
    if (options == "b" || options == "back")
    {
        jumpBackward = true;
        jumpInPlace = false;
    }
    if (options == "f" || options == "forward")
    {
        jumpInPlace = false;
        jumpBackward = false;
    }
    if (ai->HasStrategy("stay", ai->GetState()))
    {
        if (!jumpInPlace && !showLanding)
            return false;
    }

    // find jump position
    if (options == "tome" || options == "follow" || options == "chase" || isRtsc || toPosition)
    {
        if (options == "follow" && !(ai->HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) || ai->HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)))
            return false;

        WorldPosition const src = WorldPosition(bot);
        WorldPosition dest = WorldPosition();
        WorldPosition jumpPoint = WorldPosition();
        WorldPosition possibleLanding = WorldPosition();
        float requiredSpeed = 0.f;
        float distanceTo = 30.f;
        float distanceFrom = 30.f;

        if (options == "tome")
        {
            if (!event.getOwner())
                return false;

            dest = WorldPosition(event.getOwner());
        }

        if (isRtsc)
        {
            WorldPosition spellPosition = AI_VALUE2(WorldPosition, "RTSC saved location", "jump");
            if(!spellPosition)
            {
                RESET_AI_VALUE2(WorldPosition, "RTSC saved location", "jump");
                RESET_AI_VALUE2(WorldPosition, "RTSC saved location", "jump point");
                ai->ChangeStrategy("-rtsc jump", BotState::BOT_STATE_NON_COMBAT);
                return false;
            }

            // already have point - movement handled by rtsc jump command
            WorldPosition jumpPosition = AI_VALUE2(WorldPosition, "RTSC saved location", "jump point");
            if (jumpPosition)
            {
                jumpPoint = jumpPosition;
                requiredSpeed = jumpPosition.getO();
                jumpPoint.orientation = dest.getO();
            }

            dest = spellPosition;
            distanceTo = sPlayerbotAIConfig.sightDistance;
            distanceFrom = 10.f;
        }

        if (options == "follow")
        {
            if (!ai->HasRealPlayerMaster())
                return false;

            Unit* followTarget = AI_VALUE(Unit*, "follow target");
            if (!followTarget || !ai->IsSafe(followTarget))
                return false;

            if ((bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == FOLLOW_MOTION_TYPE ||
            bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE) &&
            (bot->GetMotionMaster()->GetCurrent()->GetCurrentTarget() != followTarget ||
            /*bot->InBattleGround() ||*/
            bot->GetTransport()))
                return false;

            // do not try if very close
            Formation* formation = AI_VALUE(Formation*, "formation");
            if (formation)
            {
                WorldLocation loc = formation->GetLocation();
                if (!Formation::IsNullLocation(loc) && loc.mapid != -1)
                {
                    if (sServerFacade.GetDistance2d(bot, loc.coord_x, loc.coord_y) < ai->GetRange("follow") && fabs(src.getZ() - loc.coord_z) < ai->GetRange("follow"))
                        return false;
                }
            }

            dest = WorldPosition(followTarget);
            distanceTo = 30.f;
            distanceFrom = 40.f;
        }

        if (options == "chase")
        {
            Unit* chaseTarget = AI_VALUE(Unit*, "current target");
            if (!chaseTarget || !ai->IsSafe(chaseTarget))
                return false;

            if ((bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE ||
            bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE) &&
            (bot->GetMotionMaster()->GetCurrent()->GetCurrentTarget() != chaseTarget ||
            /*bot->InBattleGround() ||*/
            bot->GetTransport()))
                return false;

            dest = WorldPosition(chaseTarget);
            distanceTo = 30.f;
            distanceFrom = sPlayerbotAIConfig.sightDistance;
        }

        if (toPosition)
        {
            ai::PositionMap& posMap = context->GetValue<ai::PositionMap&>("position")->Get();
            ai::PositionEntry pos = context->GetValue<ai::PositionMap&>("position")->Get()[options];
            if (!pos.isSet())
                return false;

            dest = WorldPosition(pos.Get());
            distanceTo = 50.0f;
            distanceFrom = 50.0f;
        }

        // try nearby random points
        if (!jumpPoint && ai->AllowActivity())
            jumpPoint = GetPossibleJumpStartForInRange(src, dest, possibleLanding, bot, requiredSpeed, distanceTo, distanceFrom);
        // try with pathfinder
        if (!jumpPoint)
            jumpPoint = GetPossibleJumpStartFor(src, dest, possibleLanding, bot, requiredSpeed, distanceTo, distanceFrom);
        if (jumpPoint && requiredSpeed > 0.f)
        {
            // check if jumping is much faster
            if (options == "follow" || options == "chase" || toPosition)
            {
                if (!IsJumpFasterThanWalking(src, dest, possibleLanding, bot))
                    return false;
            }
            sLog.outDebug("%s: GetPossibleJumpStartFor success! Jump speed: %f", bot->GetName(), requiredSpeed);

            // move to jump point
            if (src != jumpPoint && src.distance(jumpPoint) > sPlayerbotAIConfig.contactDistance)
            {
                if (ai->HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT))
                {
                    std::string text = "Moving to jumping position!";
                    bot->Say(text, (bot->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                }

                // see spell action will handle the movement
                if (isRtsc)
                {
                    WorldPosition jumpPosition = AI_VALUE2(WorldPosition, "RTSC saved location", "jump point");
                    if (!jumpPosition)
                    {
                        jumpPoint.orientation = requiredSpeed;
                        SET_AI_VALUE2(WorldPosition, "RTSC saved location", "jump point", jumpPoint);
                        return true;
                    }
                }

                if (showLanding)
                {
                    Creature* wpCreature = bot->SummonCreature(2334, jumpPoint.getX(), jumpPoint.getY(), jumpPoint.getZ() - 1, bot->GetOrientation(), TEMPSPAWN_TIMED_DESPAWN, 3000);
                    PlayerbotAI::AddAura(wpCreature, 246);

                    float pointAngle = src.getAngleTo(jumpPoint);
                    sServerFacade.SetFacingTo(bot, pointAngle, true);
                    bot->HandleEmoteCommand(EMOTE_ONESHOT_POINT);
                    SetDuration(sPlayerbotAIConfig.reactDelay);
                    return true;
                }

                return MoveTo(jumpPoint.getMapId(), jumpPoint.getX(), jumpPoint.getY(), jumpPoint.getZ());
            }
            else // jump from current position
            {
                if (ai->HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT))
                {
                    std::string text = "Jumping to you!";
                    bot->Say(text, (bot->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
                }

                if (showLanding)
                {
                    Creature* wpCreature = bot->SummonCreature(2334, possibleLanding.getX(), possibleLanding.getY(), possibleLanding.getZ() - 1, bot->GetOrientation(), TEMPSPAWN_TIMED_DESPAWN, 3000);
                    PlayerbotAI::AddAura(wpCreature, 246);

                    float pointAngle = src.getAngleTo(possibleLanding);
                    sServerFacade.SetFacingTo(bot, pointAngle, true);
                    bot->HandleEmoteCommand(EMOTE_ONESHOT_POINT);
                    SetDuration(sPlayerbotAIConfig.reactDelay);
                    return true;
                }

                float pointAngle = jumpPoint.getAngleTo(possibleLanding ? possibleLanding : dest);
                sServerFacade.SetFacingTo(bot, pointAngle, true);
                bool success = JumpTowards(jumpPoint, possibleLanding ? possibleLanding : dest, bot, requiredSpeed, possibleLanding);

                if (isRtsc)
                {
                    RESET_AI_VALUE2(WorldPosition, "RTSC saved location", "jump");
                    RESET_AI_VALUE2(WorldPosition, "RTSC saved location", "jump point");
                    ai->ChangeStrategy("-rtsc jump", BotState::BOT_STATE_NON_COMBAT);
                }
                return success;
            }
        }
        return false;
    }

    float angle = bot->GetOrientation();
    if (jumpBackward)
        angle += M_PI_F;

    float jumpSpeed;
    if (jumpInPlace)
        jumpSpeed = 0.f;
    else
    {
        jumpSpeed = jumpBackward ? bot->GetSpeed(MOVE_WALK) : bot->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed;

        if (options == "r" || options == "random")
        {
            // slow jump
            if (urand(0, 1))
                jumpSpeed = bot->GetSpeed(MOVE_WALK);
        }
    }

    float timeToLand, distToLand, maxHeight;
    bool goodLanding = true;
    std::vector<WorldPosition> path;
    WorldPosition jumpLanding = JumpAction::CalculateJumpParameters(WorldPosition(bot), bot, angle, sPlayerbotAIConfig.jumpVSpeed, jumpSpeed, timeToLand, distToLand, maxHeight, goodLanding, path);
    if (jumpLanding)
    {
        // not jump randomly in the water
        if ((options == "r" || options == "random") && !event.getOwner() && (jumpLanding.isInWater() || jumpLanding.isUnderWater()))
        {
            sLog.outDetail("%s: Jump random fail: landing in water!", bot->GetName());
            return false;
        }

        // only show landing
        if (showLanding || ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
        {
            Creature* wpCreature = bot->SummonCreature(2334, jumpLanding.getX(), jumpLanding.getY(), jumpLanding.getZ() - 1, bot->GetOrientation(), TEMPSPAWN_TIMED_DESPAWN, 3000);
            PlayerbotAI::AddAura(wpCreature, 246);
            if (showLanding)
            {
                WorldPosition botPos = WorldPosition(bot);
                float pointAngle = botPos.getAngleTo(jumpLanding);
                sServerFacade.SetFacingTo(bot, pointAngle, true);
                bot->HandleEmoteCommand(EMOTE_ONESHOT_POINT);
                SetDuration(sPlayerbotAIConfig.reactDelay);
                return true;
            }
        }

        // set highest jump point to relocate
        WorldPosition highestPoint = jumpLanding;
        for (auto& point : path)
        {
            if (point.getZ() > highestPoint.getZ())
                highestPoint = point;
        }

        return DoJump(jumpLanding, highestPoint, angle, sPlayerbotAIConfig.jumpVSpeed, jumpSpeed, timeToLand, distToLand, maxHeight, goodLanding, jumpInPlace, jumpBackward, showLanding);
    }
    return false;
}

WorldPosition JumpAction::CalculateJumpParameters(const WorldPosition& src, Unit* jumper, float angle, float vSpeed, float hSpeed, float &timeToLand, float &distanceToLand, float &maxHeight, bool &goodLanding, std::vector<WorldPosition>& path, float maxJumpHeight)
{
    if (!jumper)
        return WorldPosition();

    // static data
    float const m_gravity = 19.2911f;
    float const timeForMaxHeight = vSpeed / m_gravity;
    float velocity = sqrt(vSpeed * vSpeed + hSpeed * hSpeed);
    double jumpVerticalAngle = 48.f * M_PI / 180; // approximate
    maxHeight = vSpeed * timeForMaxHeight - m_gravity * timeForMaxHeight * timeForMaxHeight / 2;   

    // jump in place
    if (hSpeed == 0.f)
    {
        timeToLand = timeForMaxHeight * 2;
        distanceToLand = 0.f;

        // calculate collision up
        float ox, oy, oz;
        ox = src.getX();
        oy = src.getY();
        oz = src.getZ() + 0.5f;
        float fx = ox;
        float fy = oy;
        float fz = oz + maxHeight + jumper->GetCollisionHeight();
#ifdef MANGOSBOT_TWO
        if (jumper->GetMap()->GetHitPosition(ox, oy, oz, fx, fy, fz, jumper->GetPhaseMask(), -0.5f))
#else
        if (jumper->GetMap()->GetHitPosition(ox, oy, oz, fx, fy, fz, -0.5f))
#endif
        {
            // hit object above
            goodLanding = false;
            timeToLand = JumpAction::CalculateJumpTime(fz - oz, vSpeed, true);
            maxHeight = fz;
            return WorldPosition(src.getMapId(), fx, fy, fz - CONTACT_DISTANCE - jumper->GetCollisionHeight());
        }
        else
        {
            // can jump full height and back
            goodLanding = true;
            maxHeight = fz;
            return src;
        }
    }

    float vsin = sin(angle);
    float vcos = cos(angle);

    // calculate approximate distance on ideal surface
    float rough_distance = 2 * timeForMaxHeight * hSpeed;

    // calculate collision
    float const path_part = rough_distance / 10.0f;
    float check_dist = path_part;
    float ox, oy, oz;
    ox = src.getX();
    oy = src.getY();
    oz = src.getZ() + 0.5f;
    bool foundCollision = false;
    for (auto i = 1; i <= 30; i++)
    {
        // not found - calculate very far
        if (i >= 25 && check_dist > (rough_distance + path_part))
        {
            sLog.outDetail("%s: Jump checks too many, possible no collision!", jumper->GetName());
            check_dist += rough_distance;
        }

        float fx = src.getX() + check_dist * vcos;
        float fy = src.getY() + check_dist * vsin;
        float fz = src.getZ() + 0.5f + float((check_dist * tan(jumpVerticalAngle)) - (m_gravity * check_dist * check_dist)/(2 * velocity * velocity * cos(jumpVerticalAngle) * cos(jumpVerticalAngle)));

        // add collision height while ascending
        bool ascending = fz > src.getZ() && check_dist < (rough_distance / 2);
        if (ascending)
            fz += jumper->GetCollisionHeight();

        // add some collision distances
        fx += jumper->GetCollisionWidth() * vcos;
        fy += jumper->GetCollisionWidth() * vsin;

#ifdef MANGOSBOT_TWO
        foundCollision = jumper->GetMap()->GetHitPosition(ox, oy, oz, fx, fy, fz, jumper->GetPhaseMask(), -0.5f);
#else
        foundCollision = jumper->GetMap()->GetHitPosition(ox, oy, oz, fx, fy, fz, -0.5f);
#endif

        if (!foundCollision)
        {
            // check distanct collision
            if (ascending)
                fz += jumper->GetCollisionHeight();

            fx += jumper->GetCollisionWidth() * vcos;
            fy += jumper->GetCollisionWidth() * vsin;

#ifdef MANGOSBOT_TWO
            foundCollision = jumper->GetMap()->GetHitPosition(ox, oy, oz, fx, fy, fz, jumper->GetPhaseMask(), -0.5f);
#else
            foundCollision = jumper->GetMap()->GetHitPosition(ox, oy, oz + 0.5f, fx, fy, fz, -0.5f);
#endif

            if (!foundCollision)
            {
                fx -= jumper->GetCollisionWidth() * vcos;
                fy -= jumper->GetCollisionWidth() * vsin;
                if (ascending)
                    fz -= jumper->GetCollisionHeight();
            }
        }

        path.push_back(WorldPosition(src.getMapId(), fx, fy, fz));

        // vmaps collision not found - check maps (terrain or water)
        if (!foundCollision && !ascending)
        {
            // check ground below current previous point
            float prevGroundZ = oz;
            float nextGroundZ = fz;
            jumper->UpdateAllowedPositionZ(ox, oy, prevGroundZ);
            jumper->UpdateAllowedPositionZ(fx, fy, nextGroundZ);
            // calculated point is lower than terrain - land on terrain
            if (fz < nextGroundZ && oz > prevGroundZ)
            {
                foundCollision = true;
                fx = ox;
                fy = oy;
                fz = prevGroundZ;
            }
        }

        if (maxJumpHeight > 0.f && fabs(src.getZ() - fz) > maxJumpHeight)
            return WorldPosition();

        // vmaps collision found
        if (foundCollision)
        {
            // hit something while ascending
            if (ascending)
            {
                goodLanding = false;
                // reduce landing height by collision height
                float fz_mod = fz - CONTACT_DISTANCE - jumper->GetCollisionHeight();
#ifdef MANGOSBOT_TWO
                jumper->GetMap()->GetHitPosition(fx, fy, fz, fx, fy, fz_mod, jumper->GetPhaseMask(), -0.5f);
#else
                jumper->GetMap()->GetHitPosition(fx, fy, fz, fx, fy, fz_mod, -0.5f);
#endif
                fz = fz_mod;
                //fz = fz - CONTACT_DISTANCE - jumper->GetCollisionHeight();
            }

            WorldPosition destination = WorldPosition(src.getMapId(), fx, fy ,fz);
            if (!IsJumpSafe(src, destination, jumper))
                return WorldPosition();

            distanceToLand = sqrtf(src.sqDistance2d(destination));
            timeToLand = CalculateJumpTime(fz - (src.getZ() + 0.5f), vSpeed, ascending);

            // some error in time calculations - cancel the jump
            if (timeToLand == 0.f)
                return WorldPosition();

            // maybe hit a wall while descending
            if (goodLanding)
            {
                float groundZ = destination.getZ() + 0.5f;
                if (!destination.isInWater())
                    jumper->UpdateAllowedPositionZ(destination.getX(), destination.getY(), groundZ);
                // set to fall after land if not at the ground
                if (groundZ < destination.getZ() && fabs(oz - destination.getZ()) > 5.0f)
                {
                    goodLanding = false;
                }
            }

            maxHeight = fz;
            return destination;
        }

        ox = fx;
        oy = fy;
        oz = fz/* + 0.5f*/;

        check_dist += path_part;
    }

    sLog.outDetail("%s: Jump collision fail to calculate!", jumper->GetName());
    timeToLand = 0.f;
    distanceToLand = 0.f;
    return WorldPosition();
}

float JumpAction::CalculateJumpTime(float srcZ, float destZ, float vSpeed, float hSpeed, float distance)
{
    double jumpVerticalAngle = 48.6717 * M_PI / 180;
    float m_gravity = 19.2911f;
    float timeForMaxHeight = vSpeed / m_gravity;
    float rough_distance = 2 * timeForMaxHeight * hSpeed;
    bool ascending = destZ > srcZ && distance < (rough_distance / 2);
    float jumpTime = 0.f;
    float sqroot = vSpeed * vSpeed - (m_gravity * 2 * (destZ - srcZ));
    // some collision error allowing jump above max height
    if (sqroot < 0.f)
    {
        sLog.outDetail("Jump above max height! srcZ: %f, destZ: %f, distance: %f", srcZ, destZ, distance);
        return 0.f;
    }

    if (ascending)
    {
        jumpTime = (vSpeed - sqrtf(sqroot)) / m_gravity;
    }
    else
        jumpTime = (vSpeed + sqrtf(sqroot)) / m_gravity;

    return jumpTime;
}

float JumpAction::CalculateJumpTime(float z_diff, float vSpeed, bool ascending)
{
    float m_gravity = 19.2911f;
    float jumpTime = 0.f;
    float sqroot = vSpeed * vSpeed - (m_gravity * 2 * (z_diff));
    // some collision error allowing jump above max height
    if (sqroot < 0.f)
    {
        sLog.outDetail("Jump above max height!");
        return 0.f;
    }

    if (ascending)
    {
        jumpTime = (vSpeed - sqrtf(sqroot)) / m_gravity;
    }
    else
        jumpTime = (vSpeed + sqrtf(sqroot)) / m_gravity;

    return jumpTime;
}

bool JumpAction::IsJumpSafe(const WorldPosition &src, const WorldPosition &dest, Unit* jumper)
{
    return CanLand(dest, jumper) && IsNotMagmaSlime(dest, jumper);
}

bool JumpAction::CanWalkTo(const WorldPosition &src, const WorldPosition &dest, Unit* jumper, float maxDistance)
{
    if (!src || !dest)
        return false;

    if (src.getMapId() != dest.getMapId())
        return false;

    if (src.fDist(dest) > sPlayerbotAIConfig.sightDistance)
        return false;

    std::vector<WorldPosition> path = dest.getPathStepFrom(src, jumper, true);
    if (path.empty())
    {
        sLog.outDetail("%s: Jump CanWalkTo Fail! No Path!", jumper->GetName());
        return false;
    }

    float pathLength = src.getPathLength(path);
    // todo add config
    if (pathLength > maxDistance)
    {
        sLog.outDetail("%s: Jump CanWalkTo Fail! Path is too big! Max Distance: %f, Path Distance %f", jumper->GetName(), maxDistance, pathLength);
        return false;
    }

    return true;
}

bool JumpAction::IsJumpFasterThanWalking(const WorldPosition& src, const WorldPosition& dest, const WorldPosition& jumpLanding, Unit* jumper, float maxDistance)
{
    if (!src || !dest || !jumpLanding)
        return false;

    if (src.getMapId() != dest.getMapId() || src.getMapId() != jumpLanding.getMapId())
        return false;

    // landing too far from destination
    if (dest.fDist(jumpLanding) > maxDistance)
        return false;

    std::vector<WorldPosition> pathWalk = dest.getPathStepFrom(src, jumper, true);
    std::vector<WorldPosition> pathJump = dest.getPathStepFrom(jumpLanding, jumper, true);
    if (pathJump.empty())
        return false;
    if (pathWalk.empty())
        return true;

    float pathLengthWalk = src.getPathLength(pathWalk);
    float pathLengthJump = jumpLanding.getPathLength(pathJump);

    if (pathLengthWalk > 20.f && pathLengthWalk > (pathLengthJump * 2))
    {
        sLog.outDebug("%s: Jump IsJumpFasterThanWalking Jumping is faster than walking! Walk Distance: %f, Jump Distance: %f", jumper->GetName(), pathLengthWalk, pathLengthJump);
        return true;
    }

    sLog.outDebug("%s: Jump IsJumpFasterThanWalking Jumping is slower than walking! Walk Distance: %f, Jump Distance: %f", jumper->GetName(), pathLengthWalk, pathLengthJump);
    return false;
}

bool JumpAction::CanLand(const ai::WorldPosition &dest, Unit *jumper)
{
    // do not let jump to abyss
#ifdef MANGOSBOT_TWO
    float mapHeightCheck = jumper->GetMap()->GetHeight(jumper->GetPhaseMask(), dest.getX(), dest.getY(), dest.getZ() + 0.5f);
#else
    float mapHeightCheck = jumper->GetMap()->GetHeight(dest.getX(), dest.getY(), dest.getZ() + 0.5f);
#endif
    if (mapHeightCheck <= INVALID_HEIGHT)
    {
        sLog.outDetail("%s: Jump Fail! Invalid landing height: %f", jumper->GetName(), mapHeightCheck);
        return false;
    }
    return true;
}

bool JumpAction::IsNotMagmaSlime(const WorldPosition &dest, Unit *jumper)
{
    if (const TerrainInfo* terrain = dest.getTerrain())
    {
        if (!terrain->CanCheckLiquidLevel(dest.getX(), dest.getY()))
            return true;

        GridMapLiquidData data;
        if (terrain->getLiquidStatus(dest.getX(), dest.getY(), dest.getZ(), MAP_ALL_LIQUIDS, &data) == LIQUID_MAP_NO_WATER)
            return true;

        switch (data.type_flags)
        {
            case MAP_LIQUID_TYPE_MAGMA:
            case MAP_LIQUID_TYPE_SLIME:
            {
                sLog.outDetail("%s: Jump Fail! Landing is Magma or Slime!", jumper->GetName());
                return false;
            }
        }
    }

    return true;
}

bool JumpAction::CanJumpTo(const WorldPosition& src, const WorldPosition& dest, WorldPosition& possiblelanding, float& jumpAngle, Unit* jumper, float jumpSpeed, float maxDistance)
{
    if (!src || !dest)
        return false;

    if (src.getMapId() != dest.getMapId())
        return false;

    if (src.fDist(dest) > sPlayerbotAIConfig.sightDistance)
        return false;

    // some preparation
    static float m_gravity = 19.2911f;
    float timeForMaxHeight = sPlayerbotAIConfig.jumpVSpeed / m_gravity;
    float maxHeight = sPlayerbotAIConfig.jumpVSpeed * timeForMaxHeight - m_gravity * timeForMaxHeight * timeForMaxHeight / 2;

    // can't jump too high
    if ((src.getZ() + maxHeight) < dest.getZ())
        return false;

    float destAngle = src.getAngleTo(dest);
    for (float angle = destAngle; angle <= destAngle + 2 * M_PI; angle += M_PI_F / 4.0f)
    {
        float timeToLand, distToLand;
        bool goodLanding = true;
        std::vector<WorldPosition> path;
        WorldPosition jumpLanding = JumpAction::CalculateJumpParameters(src, jumper, angle, sPlayerbotAIConfig.jumpVSpeed, jumpSpeed, timeToLand, distToLand, maxHeight, goodLanding, path);
        if (jumpLanding && CanWalkTo(jumpLanding, dest, jumper, maxDistance))
        {
            jumpAngle = angle;
            possiblelanding = jumpLanding;
            return true;
        }
    }

    return false;
}

bool JumpAction::JumpTowards(const ai::WorldPosition &src, const ai::WorldPosition &dest, Unit* jumper, float jumpSpeed, bool preSetLanding)
{
    if (src.getMapId() != dest.getMapId())
        return false;

    if (src.fDist(dest) > sPlayerbotAIConfig.sightDistance)
        return false;

    bool jumpInPlace = false;
    bool jumpBackward = false;

    float angle = src.getAngleTo(dest);

    float timeToLand, distToLand, maxHeight;
    bool goodLanding = true;
    std::vector<WorldPosition> path;
    WorldPosition jumpLanding = JumpAction::CalculateJumpParameters(src, jumper, angle, sPlayerbotAIConfig.jumpVSpeed, jumpSpeed, timeToLand, distToLand, maxHeight, goodLanding, path);
    sLog.outDebug("%s: JumpTowards attempt! Jump speed: %f", bot->GetName(), jumpSpeed);
    if (jumpLanding && goodLanding)
    {
        // set highest jump point to relocate
        WorldPosition highestPoint = dest;
        for (auto& point : path)
        {
            if (point.getZ() > highestPoint.getZ())
                highestPoint = point;
        }

        return DoJump((preSetLanding ? dest : jumpLanding), highestPoint, angle, sPlayerbotAIConfig.jumpVSpeed, jumpSpeed, timeToLand, distToLand, maxHeight, goodLanding, jumpInPlace, jumpBackward, false);
    }

    sLog.outDetail("%s: Jump ForwardTo Fail!", jumper->GetName());
    return false;
}

bool JumpAction::DoJump(const WorldPosition &dest, const WorldPosition& highestPoint, float angle, float vSpeed, float hSpeed, float timeToLand, float distanceToLand, float maxHeight, bool goodLanding, bool jumpInPlace, bool jumpBackward, bool showOnly)
{
    if (!dest)
        return false;

    WorldPosition landing = dest;

    // fix height
    if (goodLanding && !dest.isInWater())
    {
        float ox = dest.getX();
        float oy = dest.getY();
        float oz = dest.getZ() + 0.5f;
        bot->UpdateAllowedPositionZ(ox, oy, oz);
        landing = WorldPosition(dest.getMapId(), ox, oy, oz);
    }

    if (!goodLanding)
        ai->SetFallAfterJump();

    ai->InterruptSpell(false);
    ai->StopMoving();
    ai->SetJumpDestination(landing);
    bot->SetFallInformation(0, maxHeight);

    bool slowJump = false;// !jumpBackward && hSpeed == bot->GetSpeed(MOVE_WALK);
    // TODO calculate slow jump (jump + move forward)

    // send move packet before jump
    if (!jumpInPlace && !slowJump)
    {
        bot->m_movementInfo.AddMovementFlag(jumpBackward ? MOVEFLAG_BACKWARD : MOVEFLAG_FORWARD);
        WorldPacket move(jumpBackward ? MSG_MOVE_START_BACKWARD : MSG_MOVE_START_FORWARD);
// write packet info
#ifdef MANGOSBOT_TWO
        move << bot->GetObjectGuid().WriteAsPacked();
#endif
        move << bot->m_movementInfo;
        ai->QueuePacket(move);
    }

    float vsin = jumpInPlace ? 0 : sin(angle);
    float vcos = jumpInPlace ? 1 : cos(angle);

    // write jump info
    uint32 curTime = sWorld.GetCurrentMSTime();
    uint32 jumpTime = curTime + sWorld.GetAverageDiff() * 2 + uint32(timeToLand * static_cast<float>(IN_MILLISECONDS));
    ai->SetJumpTime(jumpTime);
    bot->m_movementInfo.jump.zspeed = -vSpeed;
    bot->m_movementInfo.jump.cosAngle = vcos;
    bot->m_movementInfo.jump.sinAngle = vsin;
    bot->m_movementInfo.jump.xyspeed = slowJump ? 0.f : hSpeed;

    sLog.outDetail("%s: Jump x: %f, y: %f, z: %f, time: %f, dist: %f, inPlace: %u, landTime: %u, curTime: %u", bot->GetName(), landing.getX(), landing.getY(), landing.getZ(), timeToLand, distanceToLand, jumpInPlace, jumpTime, curTime);

    // send jump packet
#ifdef MANGOSBOT_ZERO
    bot->m_movementInfo.AddMovementFlag(MOVEFLAG_JUMPING);
#else
    bot->m_movementInfo.AddMovementFlag(MOVEFLAG_FALLING);
#endif
    
    // client doesn't seem to show proper bigger jump with faster than real speeds
    if (vSpeed > (7.96f * 1.3f) || hSpeed > (bot->GetSpeed(MOVE_RUN) * 1.3f))
    {
        WorldPacket data(MSG_MOVE_KNOCK_BACK);
        data << bot->GetMover()->GetPackGUID();
        data << bot->m_movementInfo;
        data << bot->m_movementInfo.jump.cosAngle;
        data << bot->m_movementInfo.jump.sinAngle;
        data << bot->m_movementInfo.jump.xyspeed;
        data << bot->m_movementInfo.jump.zspeed;
        bot->GetMover()->SendMessageToSetExcept(data, bot);
    }
    else
    {
        WorldPacket jump(MSG_MOVE_JUMP);
        // write packet info
#ifdef MANGOSBOT_TWO
        jump << bot->GetObjectGuid().WriteAsPacked();
#endif
        jump << bot->m_movementInfo;
        ai->QueuePacket(jump);
    }

    // send move packet after jump
    if (!jumpInPlace && slowJump)
    {
        bot->m_movementInfo.AddMovementFlag(jumpBackward ? MOVEFLAG_BACKWARD : MOVEFLAG_FORWARD);
        bot->m_movementInfo.jump.xyspeed = hSpeed;
        WorldPacket move(jumpBackward ? MSG_MOVE_START_BACKWARD : MSG_MOVE_START_FORWARD);
        // write packet info
#ifdef MANGOSBOT_TWO
        move << bot->GetObjectGuid().WriteAsPacked();
#endif
        move << bot->m_movementInfo;
        ai->QueuePacket(move);
    }

    // change position to highest position
    // todo add in between points to avoid mobs instant aggro before landing
    bot->Relocate(highestPoint.getX(), highestPoint.getY(), highestPoint.getZ());

    if (ai->HasStrategy("debug", BotState::BOT_STATE_NON_COMBAT))
    {
        std::string text = "Jump: cos: " + std::to_string(vcos) + " sin: " + std::to_string(vsin) + " distance: " + std::to_string(distanceToLand) + " speed: " + std::to_string(hSpeed);
        bot->Say(text, (bot->GetTeam() == ALLIANCE ? LANG_COMMON : LANG_ORCISH));
    }

    return true;
}

WorldPosition JumpAction::GetPossibleJumpStartFor(const WorldPosition& src, const WorldPosition& dest, WorldPosition& possibleLanding, Unit* jumper, float &requiredSpeed, float distanceTo, float distanceFrom)
{
    if (!src || !dest)
        return WorldPosition();

    if (src.getMapId() != dest.getMapId())
        return WorldPosition();

    if (src.fDist(dest) > sPlayerbotAIConfig.sightDistance)
        return WorldPosition();

    float jumpAngle;
    // try jump from where at
    if (CanJumpTo(src, dest, possibleLanding, jumpAngle, jumper, bot->GetSpeed(MOVE_WALK), distanceFrom))
    {
        requiredSpeed = bot->GetSpeed(MOVE_WALK);
        return src;
    }
    else
    {
        // try slow jump
        if (CanJumpTo(src, dest, possibleLanding, jumpAngle, jumper, jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed, distanceFrom))
        {
            requiredSpeed = jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed;
            return src;
        }
    }

    // try find a closer point
    std::vector<WorldPosition> path = dest.getPathStepFrom(src, jumper);

    // no path found closer to it...
    if (path.empty() || path.size() == 2)
    {
        sLog.outDetail("%s: Jump Fail! Can't pathfind closer!", jumper->GetName());
        return WorldPosition();
    }

    float pathLength = src.getPathLength(path);
    for (auto& p : path)
    {
        if (p.fDist(src) > distanceTo)
            break;

        // try slow jump
        if (CanJumpTo(p, dest, possibleLanding, jumpAngle, jumper, bot->GetSpeed(MOVE_WALK), distanceFrom))
        {
            requiredSpeed = bot->GetSpeed(MOVE_WALK);
            return p;
        }
        else
        {
            // try fast jump
            if (CanJumpTo(p, dest, possibleLanding, jumpAngle, jumper, jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed, distanceFrom))
            {
                requiredSpeed = jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed;
                return p;
            }
            else
                continue;
        }
    }

    sLog.outDetail("%s: GetPossibleJumpStartFor Failed to find jump point!", jumper->GetName());
    return WorldPosition();
}

WorldPosition JumpAction::GetPossibleJumpStartForInRange(const WorldPosition& src, const WorldPosition& dest, WorldPosition& possibleLanding, Unit* jumper, float& requiredSpeed, float distanceTo, float distanceFrom)
{
    if (!src || !dest)
        return WorldPosition();

    if (src.getMapId() != dest.getMapId())
        return WorldPosition();

    if (src.fDist(dest) > sPlayerbotAIConfig.sightDistance)
        return WorldPosition();

    float jumpAngle;
    // try jump from where at
    if (CanJumpTo(src, dest, possibleLanding, jumpAngle, jumper, jumper->GetSpeed(MOVE_WALK), distanceFrom))
    {
        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
        {
            jumper->SummonCreature(VISUAL_WAYPOINT, src.getX(), src.getY(), src.getZ(), 0, TEMPSPAWN_TIMED_DESPAWN, 10000);
        }
        requiredSpeed = jumper->GetSpeed(MOVE_WALK);
        return src;
    }
    else
    {
        // try slow jump
        if (CanJumpTo(src, dest, possibleLanding, jumpAngle, jumper, jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed, distanceFrom))
        {
            if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
            {
                jumper->SummonCreature(VISUAL_WAYPOINT, src.getX(), src.getY(), src.getZ(), 0, TEMPSPAWN_TIMED_DESPAWN, 10000);
            }
            requiredSpeed = jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed;
            return src;
        }
    }

    // try find a point in range to jump from

    // some limitations
    /*if (range > 40.0f)
        range = 40.0f;
    if (range < 0.1f)
        range = 5.0f;*/

    std::vector<WorldPosition> jumpPoints;

    float gx, gy, gz;
    gx = src.getX();
    gy = src.getY();
    gz = src.getZ();

    uint32 tries = 1;
    uint32 successes = 0;
    uint32 attempts = 0;
    uint32 startTime = WorldTimer::getMSTime();
    for (; tries < 500; ++tries)
    {
        gx = src.getX();
        gy = src.getY();
        gz = src.getZ();
#ifndef MANGOSBOT_TWO  
        if (jumper->GetMap()->GetReachableRandomPointOnGround(gx, gy, gz, distanceTo))
#else
        if (jumper->GetMap()->GetReachableRandomPointOnGround(bot->GetPhaseMask(), gx, gy, gz, distanceTo))
#endif
        {
            WorldPosition p(jumper->GetMapId(), gx, gy, gz);
            ++attempts;
            if (attempts >= 100)
                break;

            // point is not reachable
            if (!CanWalkTo(src, p, jumper))
                continue;

            if (CanJumpTo(p, dest, possibleLanding, jumpAngle, jumper, jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed, distanceFrom))
            {
                requiredSpeed = jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed;
                jumpPoints.push_back(p);
            }
            else
                continue;

            if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
            {
                jumper->SummonCreature(VISUAL_WAYPOINT, gx, gy, gz, 0, TEMPSPAWN_TIMED_DESPAWN, 10000);
            }
            ++successes;
            if (successes >= 10)
                break;
        }
    }

    if (!jumpPoints.empty())
    {
        WorldPosition closest = src.closestSq(jumpPoints);
        if (ai->HasStrategy("debug move", BotState::BOT_STATE_NON_COMBAT))
        {
            Creature* wpCreature = bot->SummonCreature(15631, closest.getX(), closest.getY(), closest.getZ(), closest.getO(), TEMPSPAWN_TIMED_DESPAWN, 2000.0f);
            wpCreature->SetObjectScale(0.2f);
        }

        // recalculate to get landing and angle
        CanJumpTo(closest, dest, possibleLanding, jumpAngle, jumper, jumper->GetSpeedRate(MOVE_RUN) * sPlayerbotAIConfig.jumpHSpeed, distanceFrom);
        return closest;
    }

    sLog.outDetail("%s: GetPossibleJumpStartFor Failed to find jump point!", jumper->GetName());
    return WorldPosition();
}


// See the declaration. Horizontal speed and arc height are the values
// JumpAction uses for its own hops, so a ported jump travels like a native one.
bool MovementAction::JumpTo(uint32 /*mapId*/, float x, float y, float z, MovementPriority /*priority*/)
{
    if (!bot)
        return false;

    bot->GetMotionMaster()->MoveJump(x, y, z, 10.0f, 5.0f);
    return true;
}

// See the declaration. The target-less form asks only whether this bot is in a
// state that permits movement at all, so it is answered against the bot's own
// position - the parts of the check that need a destination are skipped.
bool MovementAction::IsMovingAllowed()
{
    if (!bot)
        return false;

    return IsMovingAllowed(bot->GetMapId(), bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ());
}
