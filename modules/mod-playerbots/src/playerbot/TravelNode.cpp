// botpch.h supplied the boost headers; the module build has no precompiled
// header, so the one use here names its own.
#include <boost/filesystem.hpp>

#include "TravelNode.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/StallGuardPolicy.h"
#include "playerbot/StartZonePolicy.h"
#include "playerbot/RoutePrecheckPolicy.h"
#include "playerbot/RouteTimePolicy.h"
#include "playerbot/BotUpdateTrace.h"
#include "playerbot/PathUnitlessBotPolicy.h"
#include "playerbot/TransportBoardPolicy.h"   // twow-repo#342 (S3b-1): Path.TransportBoardFix (D2 dock-hop entry)

#include <chrono>
#include <iomanip>
#include <regex>

#include "ObjectMgr.h"
#include "PlayerbotAI.h"
#include "Maps/MoveMapSharedDefines.h"
#include "Maps/PathFinder.h"
#include "Transports/Transport.h"
#include "strategy/values/BudgetValues.h"
#include "strategy/values/LastMovementValue.h"
#include "playerbot/ServerFacade.h"
#include "Maps/MoveMap.h"
#include "strategy/values/HazardsValue.h"

using namespace ai;
using namespace MaNGOS;

// Penqle's Singleton<> requires an explicit instantiation in a .cpp file.
INSTANTIATE_SINGLETON_1(ai::TravelNodeMap);

namespace
{
// twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteTimeTrace): times one getFullPath build. With the switch the build's
// times become the thread's active ones (getRoute and WorldPosition::getPathFromPath add their phases); on every
// return the build goes into the [RouteTime] counters and, when the caller asked for a detail, into detail->times.
// Off: no clock read, no thread_local write, the detail stays untouched.
class RouteTimeScope
{
public:
    RouteTimeScope(bool on, ai::path_fail::RouteFailDetail* outDetail) : detail(outDetail)
    {
        if (!on)
            return;
        times.on = true;
        previous = ai::route_time::Active();
        ai::route_time::Active() = &times;
        pfStart = PathFinderStats::builds;
        startUs = ai::bot_update::NowUs();
    }

    ~RouteTimeScope()
    {
        if (!times.on)
            return;
        times.totalUs = ai::bot_update::SinceUs(startUs);
        times.pf = PathFinderStats::builds - pfStart;
        ai::route_time::Active() = previous;
        ai::route_time::Global().AddBuild(times);
        if (detail)
            detail->times = times;
    }

    RouteTimeScope(RouteTimeScope const&) = delete;
    RouteTimeScope& operator=(RouteTimeScope const&) = delete;

    // The build's times while the switch is on, null otherwise.
    ai::route_time::RouteTimes* Times() { return times.on ? &times : nullptr; }

private:
    ai::route_time::RouteTimes times;
    ai::route_time::RouteTimes* previous = nullptr;
    ai::path_fail::RouteFailDetail* const detail;
    uint32 pfStart = 0;
    uint64 startUs = 0;
};

// twow-repo#592 (PATH-02, AiPlayerbot.Perf.RoutePrecheck): the Detour side of the end point pre-check
// (RoutePrecheckPolicy.h). The thread's own query of the map, as in PathInfo and WorldPosition::ClosestCorrectPoint;
// nothing is loaded and no lock is taken.
class PrecheckMesh
{
public:
    explicit PrecheckMesh(uint32 mapId)
        : query(MMAP::MMapFactory::createOrGetMMapManager()->GetNavMeshQuery(mapId)), mesh(query ? query->getAttachedNavMesh() : nullptr)
    {
    }

    bool Valid() const { return query && mesh; }

    // PathInfo::HaveTiles: the tile under the point is loaded (without it PathInfo builds a shortcut).
    bool TileLoaded(float x, float y, float z) const
    {
        float const point[VERTEX_SIZE] = { y, z, x };
        int tx = 0, ty = 0;
        mesh->calcTileLoc(point, &tx, &ty);
        return mesh->getTileAt(tx, ty, 0) != nullptr;
    }

    bool TileLoaded(WorldPosition const& p) const { return TileLoaded(p.getX(), p.getY(), p.getZ()); }

    // Every tile under [p +- halfXY] is loaded (a box narrower than a tile lies on at most 2 x 2 tiles), so no polygon
    // of the box can turn up later from a tile that another map thread loads. Tiles are never unloaded (MMapTileUnload 0).
    bool BoxTilesLoaded(WorldPosition const& p, float halfXY) const
    {
        return TileLoaded(p.getX() - halfXY, p.getY() - halfXY, p.getZ()) && TileLoaded(p.getX() + halfXY, p.getY() - halfXY, p.getZ()) &&
            TileLoaded(p.getX() - halfXY, p.getY() + halfXY, p.getZ()) && TileLoaded(p.getX() + halfXY, p.getY() + halfXY, p.getZ());
    }

    // A polygon of any flag (a superset of every bot filter) lies in the box. A failed query answers "maybe".
    bool PolyNear(WorldPosition const& p, float halfXY, float halfZ) const
    {
        float const center[VERTEX_SIZE] = { p.getY(), p.getZ(), p.getX() };
        float const extents[VERTEX_SIZE] = { halfXY, halfZ, halfXY };
        dtQueryFilter filter;
        filter.setIncludeFlags(0xFFFF);
        filter.setExcludeFlags(0);
        dtPolyRef ref = INVALID_POLYREF;
        float nearest[VERTEX_SIZE];
        dtStatus const status = query->findNearestPoly(center, extents, &filter, &ref, nearest);
        return !dtStatusSucceed(status) || ref != INVALID_POLYREF;
    }

private:
    dtNavMeshQuery const* const query;
    dtNavMesh const* const mesh;
};

// The point can be swum to or lies in / under water: PathInfo may build a swim or underwater path there, and getRoute
// retries the legs at the water surface. No terrain: answer yes (no skip). Asked only after the polygon query found
// nothing, at every level (shadow too, so its counts are level 2's): the terrain query may load the GridMap under p on
// this map thread. Start and target are read by the direct attempt of the same build anyway (PathInfo::BuildPolyPath
// asks IsSwimmable at both ends); only node positions can be read earlier than the search itself would. TerrainInfo
// has no "grid loaded" query to answer "unknown" without loading.
bool PrecheckWater(WorldPosition const& p)
{
    TerrainInfo const* terrain = p.getTerrain();
    return !terrain || terrain->IsSwimmable(p.getX(), p.getY(), p.getZ()) || terrain->IsInWater(p.getX(), p.getY(), p.getZ()) ||
        terrain->IsUnderWater(p.getX(), p.getY(), p.getZ());
}

// Every case in which PathInfo or getPathStepFrom ends a path off the navmesh, or the search is not the plain bot case.
bool PrecheckExempt(Player* bot, WorldPosition const& startPos, WorldPosition const& endPos)
{
    if (!bot || !bot->IsAlive() || bot->GetTransport() || bot->CanFly() || bot->HasUnitState(UNIT_STAT_IGNORE_PATHFINDING))
        return true;
    if (bot->GetMapId() != startPos.getMapId() || startPos.getMapId() != endPos.getMapId())
        return true;
    if (bot->GetMapId() == route_precheck::TelAbimMapId && bot->GetZoneId() == route_precheck::TelAbimZoneId)
        return true;
    return sTravelNodeMap.gethasToGen() || sPlayerbotAIConfig.hasLog("deadzone.csv");
}

// Target check: can a target leg from one of the end nodes end within 1 yd / 2 yd of the target?
route_precheck::Result PrecheckEnd(Player* bot, WorldPosition const& startPos, WorldPosition const& endPos, std::vector<TravelNode*> const& endNodes)
{
    if (PrecheckExempt(bot, startPos, endPos))
        return route_precheck::Result::ExemptOther;
    // A target leg starts at its node: a node this close may count as arrived without any path.
    float const nodeReach = route_precheck::EndHalfXY;
    for (TravelNode* node : endNodes)
        if (node->getPosition()->sqDistance2d(endPos) <= nodeReach * nodeReach)
            return route_precheck::Result::ExemptOther;

    PrecheckMesh const mesh(endPos.getMapId());
    return route_precheck::Decide(false,
        [&]() {
            if (!mesh.Valid() || !mesh.BoxTilesLoaded(endPos, route_precheck::EndHalfXY))
                return false;
            for (TravelNode* node : endNodes)
                if (!mesh.TileLoaded(*node->getPosition()))
                    return false;
            return true;
        },
        [&]() { return mesh.PolyNear(endPos, route_precheck::EndHalfXY, route_precheck::EndHalfZ); },
        [&]() {
            if (PrecheckWater(endPos))
                return true;
            for (TravelNode* node : endNodes)
                if (PrecheckWater(*node->getPosition()))
                    return true;
            return false;
        });
}

// Start check: can a start leg reach any start node? Not without a polygon around the start (PathInfo::FindWalkPoly).
route_precheck::Result PrecheckStart(Player* bot, WorldPosition const& startPos, WorldPosition const& endPos,
    std::vector<WorldPosition> const& startPath, std::vector<TravelNode*> const& startNodes)
{
    if (PrecheckExempt(bot, startPos, endPos))
        return route_precheck::Result::ExemptOther;
    // Start legs are first cropped from the direct path: only when that path never left the start is it known.
    if (startPath.size() != 1)
        return route_precheck::Result::ExemptOther;
    for (TravelNode* node : startNodes)
    {
        float const reach = (node->isTransport() ? route_precheck::TransportStartNodeReach : route_precheck::StartNodeReach) + route_precheck::BoxMargin;
        if (node->getPosition()->sqDistance2d(startPos) <= reach * reach)
            return route_precheck::Result::ExemptOther;
    }

    PrecheckMesh const mesh(startPos.getMapId());
    return route_precheck::Decide(false,
        [&]() {
            if (!mesh.Valid() || !mesh.BoxTilesLoaded(startPos, route_precheck::StartHalfXY))
                return false;
            for (TravelNode* node : startNodes)
                if (!mesh.TileLoaded(*node->getPosition()))
                    return false;
            return true;
        },
        [&]() { return mesh.PolyNear(startPos, route_precheck::StartHalfXY, route_precheck::StartHalfZ); },
        [&]() {
            if (PrecheckWater(startPos))
                return true;
            for (TravelNode* node : startNodes)
                if (PrecheckWater(*node->getPosition()))
                    return true;
            return false;
        });
}

// Direct check: can the direct attempt end within spell distance (2D) and 2 yd (Z) of the target?
route_precheck::Result PrecheckDirect(Player* bot, WorldPosition const& startPos, WorldPosition const& endPos)
{
    if (PrecheckExempt(bot, startPos, endPos))
        return route_precheck::Result::ExemptOther;
    float const reach = sPlayerbotAIConfig.spellDistance + route_precheck::BoxMargin;
    // The direct path starts at the start: a start within reach may count as arrived.
    if (startPos.sqDistance2d(endPos) <= reach * reach)
        return route_precheck::Result::ExemptOther;

    PrecheckMesh const mesh(endPos.getMapId());
    return route_precheck::Decide(false,
        [&]() { return mesh.Valid() && mesh.TileLoaded(startPos) && mesh.BoxTilesLoaded(endPos, reach); },
        [&]() { return mesh.PolyNear(endPos, reach, route_precheck::DirectHalfZ); },
        [&]() { return PrecheckWater(startPos) || PrecheckWater(endPos); });
}

// The hearthstone fallback after the pair loop builds its path with the target leg of the loop; a skipped start check
// would leave that leg empty, so the start check skips only while the fallback cannot run. Unknown: it may.
bool PrecheckHearthstoneUseful(Player* bot)
{
    PlayerbotAI* const botAi = bot ? GetBotAI(bot) : nullptr;
    if (!botAi)
        return true;
    AiObjectContext* context = botAi->GetAiObjectContext();
    return AI_VALUE2(bool, "action useful", "hearthstone");
}

// The target and start checks of the getRoute(position) call of a getFullPath build, and the deferred direct attempt
// once the pair loop has to run after all. True = that late direct attempt reached spell distance (never by the
// proof); getFullPath then answers with it, as it always did.
bool RunRoutePrecheck(route_precheck::BuildContext& build, Player* bot, Unit* unit, WorldPosition const& startPos,
    WorldPosition const& endPos, std::vector<WorldPosition>& startPath, std::vector<TravelNode*> const& startNodes,
    std::vector<TravelNode*> const& endNodes)
{
    route_precheck::Counters& counters = route_precheck::Global();
    build.end = PrecheckEnd(bot, startPos, endPos, endNodes);
    counters.Count(route_precheck::Kind::End, build.end, build.gap);
    if (route_precheck::Skips(build.level, route_precheck::Kind::End, build.end))
        build.skipped = route_precheck::Kind::End;
    else
    {
        build.start = PrecheckStart(bot, startPos, endPos, startPath, startNodes);
        counters.Count(route_precheck::Kind::Start, build.start, build.gap);
        if (route_precheck::Skips(build.level, route_precheck::Kind::Start, build.start) && !PrecheckHearthstoneUseful(bot))
            build.skipped = route_precheck::Kind::Start;
    }

    if (build.directDeferred && build.skipped == route_precheck::Kind::None)
    {
        // The pair loop runs and crops its start legs from the direct path: run the attempt now.
        build.directLate = true;
        ai::route_time::RouteTimes* const routeTimes = ai::route_time::Active();
        uint32 const stepsBefore = routeTimes ? routeTimes->steps : 0;
        {
            ai::route_time::PhaseTimer const lateTimer(routeTimes, ai::route_time::Phase::Direct);
            startPath = endPos.getPathFromPath({ startPos }, unit, 40);
        }
        if (routeTimes)
            routeTimes->directSteps = routeTimes->steps - stepsBefore;
        build.lateGap = startPath.empty() ? -1.0f : startPath.back().distance(endPos);
        if (endPos.isPathTo(startPath, sPlayerbotAIConfig.spellDistance))
        {
            build.directLateOk = true;
            counters.Wrong(route_precheck::Kind::Direct);
            return true;
        }
    }

    if (build.skipped != route_precheck::Kind::None)
        counters.Skipped(build.skipped);
    return false;
}

// A route came back from the pair loop: wrong for each check that had called it impossible.
void CountPrecheckRoute(route_precheck::BuildContext const& build)
{
    if (build.end == route_precheck::Result::NoPoly)
        route_precheck::Global().Wrong(route_precheck::Kind::End);
    if (build.start == route_precheck::Result::NoPoly)
        route_precheck::Global().Wrong(route_precheck::Kind::Start);
}

// One getFullPath build with the pre-check on: the thread's active build for its scope; on every return the deferred
// direct attempt that never ran counts as skipped and the caller's detail gets what the checks saw. Off: nothing.
class PrecheckScope
{
public:
    PrecheckScope(uint32 level, WorldPosition const& startPos, WorldPosition const& endPos, ai::path_fail::RouteFailDetail* outDetail)
        : detail(outDetail)
    {
        if (!level)
            return;
        build.level = level;
        build.mapId = startPos.getMapId();
        build.sx = startPos.getX();
        build.sy = startPos.getY();
        build.sz = startPos.getZ();
        build.endMapId = endPos.getMapId();
        build.ex = endPos.getX();
        build.ey = endPos.getY();
        build.ez = endPos.getZ();
        previous = route_precheck::ActiveBuild();
        route_precheck::ActiveBuild() = &build;
    }

    ~PrecheckScope()
    {
        if (!build.level)
            return;
        route_precheck::ActiveBuild() = previous;
        if (build.directDeferred && !build.directLate)
            route_precheck::Global().Skipped(route_precheck::Kind::Direct);
        if (detail)
        {
            detail->precheck = build;
            if (build.directDeferred)
                detail->directGap = build.directLate ? build.lateGap : -2.0f;   // -2 = direct attempt left out
        }
    }

    PrecheckScope(PrecheckScope const&) = delete;
    PrecheckScope& operator=(PrecheckScope const&) = delete;

    // The build while the switch is on, null otherwise.
    route_precheck::BuildContext* Build() { return build.level ? &build : nullptr; }

private:
    route_precheck::BuildContext build;
    route_precheck::BuildContext* previous = nullptr;
    ai::path_fail::RouteFailDetail* const detail;
};
}

//TravelNodePath(float distance = 0.1f, float extraCost = 0, TravelNodePathType pathType = TravelNodePathType::walk, uint64 pathObject = 0, bool calculated = false, std::vector<uint8> maxLevelCreature = { 0,0,0 }, float swimDistance = 0)
std::string TravelNodePath::print()
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(1);
    out << distance << "f,";
    out << extraCost << "f,";
    out << std::to_string(uint8(pathType)) << ",";
    out << pathObject << ",";
    out << (calculated ? "true" : "false") << ",";
    out << std::to_string(maxLevelCreature[0]) << "," << std::to_string(maxLevelCreature[1]) << "," << std::to_string(maxLevelCreature[2]) << ",";
    out << swimDistance << "f";

    return out.str().c_str();
}

//Gets the extra information needed to properly calculate the cost.
void TravelNodePath::calculateCost(bool distanceOnly)
{
    std::unordered_map<FactionTemplateEntry const*, bool> aReact, hReact;

    bool aFriend, hFriend;

    if (calculated)
        return;

    try
    {

        distance = 0.1f;
        maxLevelCreature = { 0,0,0 };
        swimDistance = 0;

        WorldPosition lastPoint = WorldPosition();
        for (auto& point : path)
        {
            if (!distanceOnly)
                for (auto& creaturePair : point.getCreaturesNear(50)) //Agro radius + 5
                {
                    CreatureData const cData = creaturePair->second;
                    CreatureInfo const* cInfo = sObjectMgr.GetCreatureTemplate(cData.creature_id[0]);

                    if (cInfo)
                    {
                        FactionTemplateEntry const* factionEntry = sFactionTemplateStore.LookupEntry(cInfo->Faction);

                        if (aReact.find(factionEntry) == aReact.end())
                            aReact.insert(std::make_pair(factionEntry, PlayerbotAI::friendToAlliance(factionEntry)));
                        aFriend = aReact.find(factionEntry)->second;

                        if (hReact.find(factionEntry) == hReact.end())
                            hReact.insert(std::make_pair(factionEntry, PlayerbotAI::friendToHorde(factionEntry)));
                        hFriend = hReact.find(factionEntry)->second;

                        if (maxLevelCreature[0] < cInfo->MaxLevel && !aFriend && !hFriend)
                            maxLevelCreature[0] = cInfo->MaxLevel;
                        if (maxLevelCreature[1] < cInfo->MaxLevel && aFriend && !hFriend)
                            maxLevelCreature[1] = cInfo->MaxLevel;
                        if (maxLevelCreature[2] < cInfo->MaxLevel && !aFriend && hFriend)
                            maxLevelCreature[2] = cInfo->MaxLevel;
                    }
                }

            if (lastPoint && point.getMapId() == lastPoint.getMapId())
            {
                if (!distanceOnly && (point.isVmapLoaded() && point.isInWater()) || (lastPoint.isVmapLoaded() && lastPoint.isInWater()))
                    swimDistance += point.distance(lastPoint);

                distance += point.distance(lastPoint);
            }

            lastPoint = point;
        }

        if (!distanceOnly)
            calculated = true;
    }
    catch (...)
    {
    }
}

//The cost to travel this path. 
float TravelNodePath::getCost(Unit* unit, uint32 cGold)
{
    float modifier = 1.0f; //Global modifier
    float timeCost = 0.1f;
    float runDistance = distance - swimDistance;
    float speed = 8.0f; //default run speed
    float swimSpeed = 4.0f; //default swim speed.

    Player* bot = dynamic_cast<Player*>(unit);
    if (bot)
    {
        if (path.size() && path.back().getMapId() == 530 && bot->GetLevel() < 58) //Outland
            return -1;

        if (path.size() && path.back().getMapId() == 571 && bot->GetLevel() < 68) //Northrend
            return -1;

        //Check if we can use this area trigger.
        if (getPathType() == TravelNodePathType::areaTrigger && pathObject)
        {
            uint32 triggerId = getPathObject();
            AreaTriggerEntry const* atEntry = sAreaTriggerStore.LookupEntry(pathObject);
            AreaTrigger const* at = sObjectMgr.GetAreaTrigger(pathObject);
            if (atEntry && at && atEntry->mapid == bot->GetMapId())
            {
                Map* map = WorldPosition(atEntry->mapid, atEntry->box_x, atEntry->box_y, atEntry->box_z).getMap(bot->GetInstanceId());
                if (map)
                    if (at && at->conditionId && !sObjectMgr.IsConditionSatisfied(at->conditionId, bot, map, nullptr, (ConditionSource)CONDITION_FROM_AREATRIGGER_TELEPORT))
                        return -1;
            }
        }

        if (getPathType() == TravelNodePathType::staticPortal && pathObject)
        {
            uint32 goEntry = getPathObject();

            auto data = sGOStorage.LookupEntry<GameObjectInfo>(goEntry);

            if (!data)
                return -1;

            FactionTemplateEntry const* factionEntry = sFactionTemplateStore.LookupEntry(data->faction);

            if(factionEntry)
                if (PlayerbotAI::GetFactionReaction(factionEntry, bot->GetFactionTemplateEntry()) < REP_NEUTRAL)
                    return -1;
        }

        // twow-repo#575 (PATH-01 E8, AiPlayerbot.CustomRaceStartZones): below level 20 no walk link leads out of the
        // Thalassian Highlands / Alah'Thalas into the Plaguelands (the high-elf exit is the ship to Auberdine).
        if (getPathType() == TravelNodePathType::walk && path.size() &&
            ai::start_zone::WalkOutGated(sPlayerbotAIConfig.customRaceStartZones, bot->GetLevel(), path.front().getMapId(),
                path.front().getX(), path.front().getY(), path.back().getMapId(), path.back().getX(), path.back().getY()))
            return -1;

        if (getPathType() == TravelNodePathType::flightPath && pathObject)
        {
            if (!bot->IsAlive())
                return -1;

            // PATH-01 E8: the Alah'Thalas flight 303 / 304 lands in Light's Hope (L53-60), closed below level 50.
            if (ai::start_zone::FlightGated(sPlayerbotAIConfig.customRaceStartZones, pathObject, bot->GetLevel()))
                return -1;

            TaxiPathEntry const* taxiPath = sTaxiPathStore.LookupEntry(pathObject);

            if (taxiPath)
            {

                if (!bot->isTaxiCheater() && taxiPath->price > cGold)
                    return -1;

                // PATH-01 E7: the goblin flying machines (311 / 322) need no known taxi node, as for a player.
                if (!bot->isTaxiCheater() && !bot->m_taxi.IsTaximaskNodeKnown(taxiPath->to) &&
                    !(sPlayerbotAIConfig.customRaceStartZones && ai::start_zone::IsScriptedTaxi(pathObject)))
                    return -1;

                TaxiNodesEntry const* startTaxiNode = sTaxiNodesStore.LookupEntry(taxiPath->from);
                TaxiNodesEntry const* endTaxiNode = sTaxiNodesStore.LookupEntry(taxiPath->to);

                if (!startTaxiNode || !endTaxiNode || !startTaxiNode->MountCreatureID[bot->GetTeam() == ALLIANCE ? 1 : 0] || !endTaxiNode->MountCreatureID[bot->GetTeam() == ALLIANCE ? 1 : 0])
                    return -1;
            }
            else
            {
                if (!PlayerbotAI::CanSpellClick(bot, pathObject)) //Click Spell flightpath.
                    return -1;
            }
        }

        speed = bot->GetSpeed(MOVE_RUN);
        swimSpeed = bot->GetSpeed(MOVE_SWIM);

        if (bot->HasSpell(1066))
            swimSpeed *= 1.5;

        uint32 level = bot->GetLevel();
        bool isAlliance = PlayerbotAI::friendToAlliance(bot->GetFactionTemplateEntry());

        int factionAnnoyance = 0;

        if (maxLevelCreature.size() > 0)
        {
            int mobAnnoyance = (maxLevelCreature[0] - level) - 10; //Mobs 10 levels below do not bother us.

            if (isAlliance)
                factionAnnoyance = (maxLevelCreature[2] - level) - 10;              //Opposite faction below 10 do not bother us.
            else if (!isAlliance)
                factionAnnoyance = (maxLevelCreature[1] - level) - 10;

            if (mobAnnoyance > 0)
                modifier += 0.1 * mobAnnoyance;     //For each level the whole path takes 10% longer.
            if (factionAnnoyance > 0)
                modifier += 0.3 * factionAnnoyance; //For each level the whole path takes 30% longer.
        }
    }
    else if (getPathType() == TravelNodePathType::flightPath)
        return -1;


    if (getPathType() != TravelNodePathType::walk)
        timeCost = extraCost * modifier;
    else
        timeCost = (runDistance / speed + swimDistance / swimSpeed) * modifier;

    return timeCost;
}

uint32 TravelNodePath::getPrice()
{
    if (getPathType() != TravelNodePathType::flightPath)
        return 0;

    if (!pathObject)
        return 0;

    TaxiPathEntry const* taxiPath = sTaxiPathStore.LookupEntry(pathObject);

    if (!taxiPath)
        return 0;

    return taxiPath->price;
}


uint32 TravelNode::getAreaTriggerId()
{
    for (auto link : *getLinks())
    {
        if (link.second->getPathType() != TravelNodePathType::areaTrigger)
            continue;

        AreaTriggerEntry const* atEntry = sAreaTriggerStore.LookupEntry(link.second->getPathObject());
        if (!atEntry)
            continue;

        WorldPosition inPos = WorldPosition(atEntry->mapid, atEntry->x, atEntry->y, atEntry->z - 4.0f, 0);

        if (*getPosition() == inPos)
            return link.second->getPathObject();
    }

    return 0;
}

bool TravelNode::isAreaTriggerTarget(uint32 areaTriggerId)
{
    for (uint32 i = 0; i < sAreaTriggerStore.GetNumRows(); i++)
    {
        if (areaTriggerId && areaTriggerId != i)
            continue;

        AreaTriggerEntry const* atEntry = sAreaTriggerStore.LookupEntry(i);
        if (!atEntry)
            continue;

        AreaTrigger const* at = sObjectMgr.GetAreaTrigger(i);
        if (!at)
            continue;

        WorldPosition outPos = WorldPosition(at->target_mapId, at->target_X, at->target_Y, at->target_Z, at->target_Orientation);

        if (*getPosition() == outPos)
            return true;
    }

    return false;
}

//Creates or appends the path from one node to another. Returns if the path.
TravelNodePath* TravelNode::buildPath(TravelNode* endNode, Unit* bot, bool postProcess)
{
    if (getMapId() != endNode->getMapId())
        return nullptr;

    TravelNodePath* returnNodePath;

    returnNodePath = getPathTo(endNode);                    

    if (returnNodePath->getComplete())                      
        return returnNodePath;

    std::vector<WorldPosition> path = returnNodePath->getPath();

    WorldPosition startPos = *getPosition();     
    WorldPosition endPos = *endNode->getPosition();

    if (path.empty())
        path = { startPos };                      

    path = endPos.getPathFromPath(path, bot);     
    bool canPath = endPos.isPathTo(path);         

    //Cheat a little for walk -> portal/transport.
    if (!canPath && !isTransport() && !getAreaTriggerId() && (endNode->getAreaTriggerId() || endNode->isTransport()))
    {
        if (endPos.isPathTo(path, 20.0f))
        {
            if(path.back().distance(endPos) > 1.0f)
                path.push_back((endPos+path.back())*0.5f);
            path.push_back(endPos);
            canPath = true;
        }
    }

    if (canPath && path.size() == 2 && this->getDistance(endNode) > 5.0f) //Very small path probably bad pathfinder or flying. Stop using it.
        canPath = false;

    if (canPath && path.size() > 2) //Do not allow the path to slope too much at the end (pathfinder cheating)
    {
        WorldPosition firstPos = path.front();
        WorldPosition secondPos = path[1];

        float vDist = fabs(firstPos.getZ() - secondPos.getZ());
        float hDist = firstPos.fDist(secondPos);

        if (vDist > 10 && (hDist == 0 || vDist / hDist > 2))
            canPath = false;
        else
        {
            WorldPosition firstPos = path.back();
            WorldPosition secondPos = path[path.size() - 2];

            float vDist = fabs(firstPos.getZ() - secondPos.getZ());
            float hDist = firstPos.fDist(secondPos);

            if (vDist > 10 && (hDist == 0 || vDist / hDist > 2))
                canPath = false;
        }
    }

    returnNodePath->setPath(path);
    returnNodePath->setComplete(canPath);

    TravelNodePath* backNodePath; //Get/Build the reverse path.

    if (!endNode->hasPathTo(this))
        backNodePath = endNode->buildPath(this, bot, postProcess);
    else
        backNodePath = endNode->getPathTo(this);

    if (!canPath)
    {
        std::vector<WorldPosition> backPath = backNodePath->getPath();

        if (backPath.size())
        {
            if (backNodePath->getComplete()) //Reverse works so use that.
            {
                //MANGOS_ASSERT(startPos.isPathTo(backPath));
                std::reverse(backPath.begin(), backPath.end());
                path = backPath;
                canPath = backNodePath->getComplete();
            }
            else  if (path.back().distance(backPath.back()) < 5.0f) //Both paths are nearly touching. Make a jump.
            {
                std::reverse(backPath.begin(), backPath.end());
                path.insert(path.end(), backPath.begin(), backPath.end());
                canPath = true;
            }
        }
    }
   
    returnNodePath->setPath(path);
    returnNodePath->setComplete(canPath);

    if (canPath && !hasLinkTo(endNode))
        setLinkTo(endNode);

    if (!returnNodePath->getCalculated())
    {
        returnNodePath->calculateCost(!postProcess);
    }

    return returnNodePath;
}


//Generic routine to remove references to nodes. 
void TravelNode::removeLinkTo(TravelNode* node, bool removePaths) {

    if (node) //Unlink this specific node
    {
        if (removePaths)
            paths.erase(node);

        links.erase(node);
        routes.erase(node);
    }
    else { //Remove all references to this node.        
        for (auto& node : sTravelNodeMap.getNodes())
        {
            if (node->hasPathTo(this))
                node->removeLinkTo(this, removePaths);
        }
        links.clear();
        paths.clear();
        routes.clear();
    }
}

std::vector<TravelNode*> TravelNode::getNodeMap(bool importantOnly, std::vector<TravelNode*> ignoreNodes, bool mapOnly)
{
    std::vector<TravelNode*> openList;
    std::vector<TravelNode*> closeList;

    openList.push_back(this);

    uint32 i = 0;

    while (i < openList.size())
    {
        TravelNode* currentNode = openList[i];

        i++;

        if (!importantOnly || currentNode->isImportant())
            closeList.push_back(currentNode);

        for (auto& nextPath : *currentNode->getLinks())
        {
            TravelNode* nextNode = nextPath.first;

            if (mapOnly && nextNode->getMapId() != getMapId())
                continue;

            if (std::find(openList.begin(), openList.end(), nextNode) != openList.end())
                continue;

            if (!ignoreNodes.empty() && std::find(ignoreNodes.begin(), ignoreNodes.end(), nextNode) != ignoreNodes.end())
                continue;

            openList.push_back(nextNode);
        }
    }

    return closeList;
}

bool TravelNode::isUselessLink(TravelNode* farNode)
{
    if (getPathTo(farNode)->getPathType() != TravelNodePathType::walk)
        return false;

    float farLength;
    TravelNodePath* farPath = nullptr;
    if (hasLinkTo(farNode))
    {
        farPath = getPathTo(farNode);
        farLength = farPath->getDistance();

        if (uint32 areaTriggerId = getAreaTriggerId()) //If area triggers are linked to a nearby exit remove all other links.
        {
            bool farIsTarget = farNode->isAreaTriggerTarget();

            for (auto& link : *getLinks())
            {
                TravelNode* nearNode = link.first;

                if (farNode == nearNode)
                    continue;

                if (farNode->getMapId() != nearNode->getMapId())
                    continue;

                WorldPosition nearPos = *nearNode->getPosition();
                float nearLength = link.second->getDistance();

                if (!farIsTarget && nearNode->isAreaTriggerTarget() && nearLength < 20.0f)
                    return true;
            }
        }
    }
    else
        farLength = getDistance(farNode);

    for (auto& link : *getLinks())
    {
        TravelNode* nearNode = link.first;
        WorldPosition nearPos = *nearNode->getPosition();
        float nearLength = link.second->getDistance();

        if (farNode == nearNode)
            continue;

        if (farNode->hasLinkTo(this) && !nearNode->hasLinkTo(this))
            continue;

        if (nearNode->getAreaTriggerId()) //This node might get removed later, can not use it as a faster route.
            continue;

        if (nearNode->hasLinkTo(farNode))
        {
            //Is it quicker to go past second node to reach first node instead of going directly?
            if (nearLength + nearNode->linkDistanceTo(farNode) < farLength * 1.1)
                return true;

            //Does the path come across the nearby node.
            if (farPath)
                if (nearPos.closestSq(farPath->getPath()).distance(nearPos) < INTERACTION_DISTANCE)
                    return true;
        }
        else
        {
            if (!nearNode->hasRouteTo(farNode, true))
                continue;

            if (nearNode->getAreaTriggerId()) //This node might get removed later, can not use it as a faster route.
                continue;

            TravelNodeRoute route = sTravelNodeMap.getRoute(nearNode, farNode, nullptr);

            if (route.isEmpty())
                continue;

            if (route.hasNode(this))
                continue;

            //Is it quicker to go past second (and multiple) nodes to reach the first node instead of going directly?
            if (nearLength + route.getTotalDistance() < farLength * 1.1)
                return true;
        }
    }

    return false;
}

bool TravelNode::cropUselessLinks()
{
    bool hasRemoved = false;

    for (auto& firstLink : *getPaths())
    {
        TravelNode* farNode = firstLink.first;
        if (this->hasLinkTo(farNode) && this->isUselessLink(farNode))
        {
            this->removeLinkTo(farNode, false);
            farNode->removeLinkTo(this, false);
            hasRemoved = true;

            if (sPlayerbotAIConfig.hasLog("crop.csv"))
            {
                std::ostringstream out;
                out << getName() << ",";
                out << farNode->getName() << ",";
                WorldPosition().printWKT({ *getPosition(),*farNode->getPosition() },out,1);
                out << std::fixed;

                sPlayerbotAIConfig.log("crop.csv", out.str().c_str());
            }
        }
        if (farNode->hasLinkTo(this) && farNode->isUselessLink(this))
        {
            farNode->removeLinkTo(this, false);
            this->removeLinkTo(farNode, false);
            hasRemoved = true;

            if (sPlayerbotAIConfig.hasLog("crop.csv"))
            {
                std::ostringstream out;
                out << getName() << ",";
                out << farNode->getName() << ",";
                WorldPosition().printWKT({ *getPosition(),*farNode->getPosition() }, out,1);
                out << std::fixed;

                sPlayerbotAIConfig.log("crop.csv", out.str().c_str());
            }
        }
    }

    return hasRemoved;

    /*

    //vector<std::pair<TravelNode*, TravelNode*>> toRemove;
    for (auto& firstLink : getLinks())
    {


        TravelNode* firstNode = firstLink.first;
        float firstLength = firstLink.second.getDistance();
        for (auto& secondLink : getLinks())
        {
            TravelNode* secondNode = secondLink.first;
            float secondLength = secondLink.second.getDistance();

            if (firstNode == secondNode)
                continue;

            if (std::find(toRemove.begin(), toRemove.end(), [firstNode, secondNode](std::pair<TravelNode*, TravelNode*> pair) {return pair.first == firstNode || pair.first == secondNode;}) != toRemove.end())
                continue;

            if (firstNode->hasLinkTo(secondNode))
            {
                //Is it quicker to go past first node to reach second node instead of going directly?
                if (firstLength + firstNode->linkLengthTo(secondNode) < secondLength * 1.1)
                {
                    if (secondNode->hasLinkTo(this) && !firstNode->hasLinkTo(this))
                        continue;

                    toRemove.push_back(make_pair(this, secondNode));
                }
            }
            else
            {
                TravelNodeRoute route = sTravelNodeMap.getRoute(firstNode, secondNode, false);

                if (route.isEmpty())
                    continue;

                if (route.hasNode(this))
                    continue;

                //Is it quicker to go past first (and multiple) nodes to reach the second node instead of going directly?
                if (firstLength + route.getLength() < secondLength * 1.1)
                {
                    if (secondNode->hasLinkTo(this) && !firstNode->hasLinkTo(this))
                        continue;

                    toRemove.push_back(make_pair(this, secondNode));
                }
            }
        }

        //Reverse cleanup. This is needed when we add a node in an existing map.
        if (firstNode->hasLinkTo(this))
        {
            firstLength = firstNode->getPathTo(this)->getDistance();

            for (auto& secondLink : firstNode->getLinks())
            {
                TravelNode* secondNode = secondLink.first;
                float secondLength = secondLink.second.getDistance();

                if (this == secondNode)
                    continue;

                if (std::find(toRemove.begin(), toRemove.end(), [firstNode, secondNode](std::pair<TravelNode*, TravelNode*> pair) {return pair.first == firstNode || pair.first == secondNode; }) != toRemove.end())
                    continue;

                if (firstNode->hasLinkTo(secondNode))
                {
                    //Is it quicker to go past first node to reach second node instead of going directly?
                    if (firstLength + firstNode->linkLengthTo(secondNode) < secondLength * 1.1)
                    {
                        if (secondNode->hasLinkTo(this) && !firstNode->hasLinkTo(this))
                            continue;

                        toRemove.push_back(make_pair(this, secondNode));
                    }
                }
                else
                {
                    TravelNodeRoute route = sTravelNodeMap.getRoute(firstNode, secondNode, false);

                    if (route.isEmpty())
                        continue;

                    if (route.hasNode(this))
                        continue;

                    //Is it quicker to go past first (and multiple) nodes to reach the second node instead of going directly?
                    if (firstLength + route.getLength() < secondLength * 1.1)
                    {
                        if (secondNode->hasLinkTo(this) && !firstNode->hasLinkTo(this))
                            continue;

                        toRemove.push_back(make_pair(this, secondNode));
                    }
                }
            }
        }

    }

    for (auto& nodePair : toRemove)
        nodePair.first->unlinkNode(nodePair.second, false);
        */
}

bool TravelNode::isEqual(TravelNode* compareNode)
{
    if (!hasLinkTo(compareNode))
        return false;

    if (!compareNode->hasLinkTo(this))
        return false;

    for (auto& node : sTravelNodeMap.getNodes())
    {
        if (node == this || node == compareNode)
            continue;

        if (node->hasLinkTo(this) != node->hasLinkTo(compareNode))
            return false;

        if (hasLinkTo(node) != compareNode->hasLinkTo(node))
            return false;
    }

    return true;
}

void TravelNode::print(bool printFailed)
{
    WorldPosition* startPosition = getPosition();

    uint32 mapSize = getNodeMap(true).size();

    std::ostringstream out;
    std::string name = getName();
    name.erase(remove(name.begin(), name.end(), '\"'), name.end());
    out << name.c_str() << ",";
    out << std::fixed << std::setprecision(2);
    point.printWKT(out);
    out << getZ() << ",";
    out << getO() << ",";
    out << (isImportant() ? 1 : 0) << ",";
    out << mapSize;

    sPlayerbotAIConfig.log("travelNodes.csv", out.str().c_str());

    std::vector<WorldPosition> ppath;

    for (auto& endNode : sTravelNodeMap.getNodes())
    {
        if (endNode == this)
            continue;

        if (!hasPathTo(endNode))
            continue;

        TravelNodePath* path = getPathTo(endNode);

        if (!hasLinkTo(endNode) && urand(0, 20) && !printFailed)
            continue;

        ppath = path->getPath();

        if (ppath.size() < 2 && hasLinkTo(endNode))
        {
            ppath.push_back(point);
            ppath.push_back(*endNode->getPosition());
        }

        if (ppath.size() > 1)
        {
            std::ostringstream out;

            uint32 pathType = 1;
            if (!hasLinkTo(endNode) && !path->getComplete())
                pathType = 0;
            else if (path->getPathType() == TravelNodePathType::transport)
                pathType = 2;
            else if (path->getPathType() == TravelNodePathType::areaTrigger && getMapId() == endNode->getMapId())
                pathType = 3;
            else if (path->getPathType() == TravelNodePathType::areaTrigger)
                pathType = 4;
            else if (path->getPathType() == TravelNodePathType::flightPath)
                pathType = 5;
            else if (!hasLinkTo(endNode))
                pathType = 6;
            else if (path->getPathType() == TravelNodePathType::staticPortal)
                pathType = 7;

            out << pathType << ",";
            out << std::fixed << std::setprecision(2);
            point.printWKT(ppath, out, 1);
            out << path->getPathObject() << ",";
            out << path->getDistance() << ",";
            out << path->getCost() << ",";
            out << (path->getComplete() ? 0 : 1) << ",";
            out << std::to_string(path->getMaxLevelCreature()[0])<< ",";
            out << std::to_string(path->getMaxLevelCreature()[1]) << ",";
            out << std::to_string(path->getMaxLevelCreature()[2]) << ",";

            name = getName();
            name.erase(remove(name.begin(), name.end(), '\"'), name.end());
            out << name.c_str() << ",";

            name = endNode->getName();
            name.erase(remove(name.begin(), name.end(), '\"'), name.end());
            out << name.c_str();

            sPlayerbotAIConfig.log("travelPaths.csv", out.str().c_str());
        }
    }
}

bool TravelPath::cutTo(PathNodePoint point, bool including)
{
    auto it = std::find(fullPath.begin(), fullPath.end(), point);

    if (it != fullPath.end())
    {
        auto cutIt = including ? std::next(it) : it;

        if (cutIt != fullPath.begin())
            if (std::prev(cutIt)->type == PathNodeType::NODE_FLIGHTPATH)
                MANGOS_ASSERT(cutIt->type != PathNodeType::NODE_FLIGHTPATH || cutIt->entry != std::prev(cutIt)->entry);
                

        fullPath.erase(fullPath.begin(), cutIt);
        return true;
    }
    
    return false;
}

//Attempts to move ahead of the path.
void TravelPath::makeShortCut(WorldPosition startPos, float maxDist, Unit* bot)
{
    if (getPath().empty())
        return;

    float maxDistSq = maxDist * maxDist;
    float minDist = -1;
    float totalDist = fullPath.begin()->point.sqDistance(startPos);
    std::vector<PathNodePoint> newPath;
    WorldPosition firstNode;

    for (auto& p : fullPath) //cycle over the full path
    {
        //if (p.point.getMapId() != startPos.getMapId())
        //    continue;

        if (p.point.getMapId() == startPos.getMapId() && p.isWalkable())
        {
            float curDist = p.point.sqDistance(startPos);

            if (&p != &fullPath.front())
                totalDist += p.point.sqDistance(std::prev(&p)->point);

            if (curDist < sPlayerbotAIConfig.tooCloseDistance * sPlayerbotAIConfig.tooCloseDistance) //We are on the path. This is a good starting point
            {
                minDist = curDist;
                totalDist = curDist;
                newPath.clear();
            }

            if (p.type != PathNodeType::NODE_PREPATH) //Only look at the part after the first node and in the same map.
            {
                if (!firstNode)
                    firstNode = p.point;

                if (minDist == -1 || curDist < minDist || (curDist < maxDistSq && curDist < totalDist / 2)) //Start building from the last closest point or a point that is close but far on the path.
                {
                    minDist = curDist;
                    totalDist = curDist;
                    newPath.clear();
                }
            }
        }

        newPath.push_back(p);
    }

    if (newPath.empty() || minDist > maxDistSq || newPath.front().point.getMapId() != startPos.getMapId())
    {
        clear();
        return;
    }

    WorldPosition beginPos = newPath.begin()->point;

    //The old path seems to be the best.
    if (newPath.front() == fullPath.front() || beginPos.distance(firstNode) < sPlayerbotAIConfig.tooCloseDistance)
        return;

    //We are (nearly) on the new path. Just follow the rest.
    if (beginPos.distance(startPos) < sPlayerbotAIConfig.tooCloseDistance)
    {
        fullPath = newPath;
        return;
    }

    std::vector<WorldPosition> toPath = startPos.getPathTo(beginPos, bot);

    //We can not reach the new begin position. Follow the complete path.
    if (!beginPos.isPathTo(toPath))
        return;

    //Move to the new path and continue.
    fullPath.clear();
    addPath(toPath);
    addPath(newPath);

    return;
}

bool TravelPath::shouldMoveToNextPoint(WorldPosition startPos, std::vector<PathNodePoint>::iterator beg, std::vector<PathNodePoint>::iterator ed, std::vector<PathNodePoint>::iterator p, float& moveDist, float maxDist)
{
    if (p == ed) //We are the end. Stop now.
        return false;

    auto nextP = std::next(p);

    // Fix assertion fail due to nextP to be invalidate
    if (nextP == ed) //We are the end. Stop now.
        return false;

    //We are moving to a area trigger node and want to move to the next teleport node.
    if (p->type == PathNodeType::NODE_AREA_TRIGGER && nextP->type == PathNodeType::NODE_AREA_TRIGGER && p->entry == nextP->entry)
    {
        return false; //Move to teleport and activate area trigger.
    }

    //We are moving to a area trigger node and want to move to the next teleport node.
    if (p->type == PathNodeType::NODE_STATIC_PORTAL && nextP->type == PathNodeType::NODE_STATIC_PORTAL && p->entry == nextP->entry)
    {
        return false; //Move to teleport and activate area trigger.
    }

    //We are using a hearthstone.
    if (p->type == PathNodeType::NODE_TELEPORT && nextP->type == PathNodeType::NODE_TELEPORT && p->entry == nextP->entry)
    {
        return false; //Use the teleport
    }

    //We are almost at a transport node. Move to the node before this.   
    if (nextP->type == PathNodeType::NODE_TRANSPORT && nextP->entry)
    {
        return false;
    }
    
    //We are moving to a transport node.
    if (p->type == PathNodeType::NODE_TRANSPORT && p->entry)
    {
        if (nextP->type != PathNodeType::NODE_TRANSPORT && p != beg && std::prev(p)->type != PathNodeType::NODE_TRANSPORT) //We are not using the transport. Skip it.
            return true;

        return false; //Teleport to exit of transport.
    }

    //We are moving to a flightpath and want to fly.
    if (p->type == PathNodeType::NODE_FLIGHTPATH && nextP->type == PathNodeType::NODE_FLIGHTPATH)
    {
        return false;
    }

    float nextMove = p->point.distance(nextP->point);

    if (p->point.getMapId() != startPos.getMapId() || ((moveDist + nextMove > maxDist || startPos.distance(nextP->point) > maxDist) && moveDist > 0))
    {
        return false;
    }

    moveDist += nextMove;

    return true;
}

//Next position to move to
std::vector<PathNodePoint>::iterator TravelPath::getNextPoint(WorldPosition startPos, float maxDist, bool onTransport)
{
    float minDist = FLT_MAX;
    auto startP = fullPath.begin();

    if (!onTransport)
    {
        //Get the closest point on the path to start from.
        for (auto p = startP; p != fullPath.end(); p++)
        {
            if (p->point.getMapId() != startPos.getMapId())
                continue;

            float curDist = p->point.distance(startPos);

            if (!p->isWalkable())
                continue;

            if (curDist <= minDist)
            {
                minDist = curDist;
                startP = p;
            }
        }
    }

    if (startP == fullPath.end())
        return startP;

    float moveDist = startP->point.distance(startPos);

    //Move as far as we are allowed
    for (auto p = startP; p != fullPath.end(); p++)
    {
        if (shouldMoveToNextPoint(startPos, fullPath.begin(), fullPath.end(), p, moveDist, maxDist))
            continue;

        startP = p;

        break;
    }

    if (startP == fullPath.end() || !startP->isWalkable())
        return startP;

    auto nextP = std::next(startP);

    if (nextP == fullPath.end())
        return startP;

    //If startPos is between startP and nextP we want to move to NextP instead.
    float project = startPos.projectOnSegment(startP->point, nextP->point);
    if (project > 0.0f && project < 1.0f)
        return nextP;

    return startP;
}

// twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix, review 18.10.): off the vessel, a walking bot is handed to
// HandleSpecialMovement at a run's first transport point (the dock, after a walk point) only within BoardFromDockYards
// (2D, same map) of it; farther away UpcommingSpecialMovement answers false and the walk goes on (ClipPath keeps the dock
// as the walk's last point), so the board gate (FixBoardOpen, same radius) never boards a bot from up to ReactDistance away.
static bool WalkerAtDock(WorldPosition const& bot, WorldPosition const& dock)
{
    return ai::transport_board::WalkerNearDock(ai::transport_board::PointOf(bot.getMapId(), bot.getX(), bot.getY(), bot.getZ()),
        ai::transport_board::PointOf(dock.getMapId(), dock.getX(), dock.getY(), dock.getZ()));
}

bool TravelPath::UpcommingSpecialMovement(WorldPosition startPos, float maxDist, bool onTransport)
{
    if (getPath().empty())
        return false;

    auto startP = getNextPoint(startPos, maxDist, onTransport);

    auto prevP = startP, nextP = startP;
    if (startP != fullPath.begin())
        prevP = std::prev(prevP);
    if (std::next(nextP) != fullPath.end())
        nextP = std::next(nextP);

    //We are moving towards a teleport. Move to portal an activate area trigger
    if (startP->type == PathNodeType::NODE_AREA_TRIGGER)
    {
        if (startP->entry) //For area triggers we need to be close enough to trigger it's activation.
        {
            AreaTriggerEntry const* atEntry = sAreaTriggerStore.LookupEntry(startP->entry);
            if (!atEntry)
                return false;

            AreaTrigger const* at = sObjectMgr.GetAreaTrigger(startP->entry);
            if (!at)
                return false;

            if(!IsPointInAreaTriggerZone(atEntry, startPos.getMapId(), startPos.getX(), startPos.getY(), startPos.getZ(), 0.5f))
                return false;
        }

        cutTo(*startP, false);

        return true;
    }

    //We are moving towards a static portal. Move to portal and use it.
    if (startP->type == PathNodeType::NODE_STATIC_PORTAL && startPos.distance(startP->point) < INTERACTION_DISTANCE)
    {
        cutTo(*startP, false);

        return true;
    }

    //We are using a hearthstone
    if (nextP->type == PathNodeType::NODE_TELEPORT)
    {
        cutTo(*nextP, false);
        return true;
    }

    //We are moving towards a flight path. Move to flight master and activate flight path.
    if (startP->type == PathNodeType::NODE_FLIGHTPATH && startPos.distance(startP->point) < INTERACTION_DISTANCE)
    {
        cutTo(*startP, false);
        return true;
    }

    // twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix): type < 2 with a filled dock hop, the walk stops at W (startP
    // walkable, nextP the dock with an entry); keep W as the front so HandleSpecialMovement boards (the type < 2 branch below
    // needs a transport startP and never fires at W). Off: no change.
    if (sPlayerbotAIConfig.pathTransportBoardFix && sPlayerbotAIConfig.transportTeleportType < 2 && !onTransport &&
        startP->isWalkable() && nextP != startP && nextP->type == PathNodeType::NODE_TRANSPORT && nextP->entry)
    {
        if (!WalkerAtDock(startPos, nextP->point))   // farther from the dock: walk on (review 18.10.)
            return false;
        cutTo(*startP, false);
        return true;
    }

    //Walk on / teleport to transport.
    if (sPlayerbotAIConfig.transportTeleportType < 2 && startP->type == PathNodeType::NODE_TRANSPORT)
    {
        uint32 entry = nextP->entry;

        if (!onTransport) 
        {
            // twow-repo#342 (S3b-1, review 18.10.): with the fix a walker after a walk point farther from the dock walks on.
            if (sPlayerbotAIConfig.pathTransportBoardFix && prevP != startP && prevP->isWalkable() &&
                !WalkerAtDock(startPos, startP->point))
                return false;
            cutTo(*prevP, false); //Previous point = dock, startP = where transport will stop.
            return true;
        }

        for (auto p = startP; p != fullPath.end(); p++) //Move along the transport path to the end of the boat ride.
        {
            if (p->type != PathNodeType::NODE_TRANSPORT || (p->entry && p->entry != entry))
            {
                cutTo(*p, false); //PrevP = where transport will stop, startP = dock where we want to walk to.
                return true;
            }

            prevP = p;
        }
    }
        
    //Teleport to end of transport.
    if (sPlayerbotAIConfig.transportTeleportType == 2 && nextP->type == PathNodeType::NODE_TRANSPORT)
    {
        for (auto p = startP + 1; p != fullPath.end(); p++) //Move along the transport path to the end of the boat ride. 
        {
            if (p->type != PathNodeType::NODE_TRANSPORT)
            {
                // twow-repo#342 (S3b-1, AiPlayerbot.Path.TransportBoardFix): with a filled dock hop the walk stops at W, the last
                // walk point (shouldMoveToNextPoint); keep W so the front is W and the next point the dock (the boarding branch of
                // HandleSpecialMovement). Off: prevP as before. Off the vessel after a walk point and farther than
                // BoardFromDockYards from the dock (W's next point, else startP) the walk goes on (review 18.10.).
                if (sPlayerbotAIConfig.pathTransportBoardFix && !onTransport &&
                    (startP->isWalkable() || (prevP != startP && prevP->isWalkable())) &&
                    !WalkerAtDock(startPos, startP->isWalkable() ? nextP->point : startP->point))
                    return false;
                cutTo(sPlayerbotAIConfig.pathTransportBoardFix && startP->isWalkable() ? *startP : *prevP, false); //PrevP = where transport will stop, startP = dock where we want to walk to.
                return true;
            }
        }
    }    

    return false;
}

void TravelPath::ClipPath(PlayerbotAI* ai, Unit* mover, bool ignoreEnemyTargets)
{
    auto startP = getNextPoint(mover, 0.0f, false);

    cutTo(*startP, false);

    if (startP == fullPath.end())
        return;

    AiObjectContext* context = ai->GetAiObjectContext();
    std::list<ObjectGuid> targets;
    if (!ai->IsStateActive(BotState::BOT_STATE_COMBAT) && !ai->GetBot()->IsDead() && !ignoreEnemyTargets)
        targets = AI_VALUE_LAZY(std::list<ObjectGuid>, "possible attack targets");

    std::list<HazardPosition> hazards = AI_VALUE(std::list<HazardPosition>, "hazards");

    auto endP = fullPath.end();
    auto prevP = fullPath.begin();

    for (auto p = fullPath.begin(); p != fullPath.end(); p++)
    {
        for (auto& targetGuid : targets)
        {
            if (!targetGuid.IsCreature())
                continue;

            Unit* unit = ai->GetUnit(targetGuid);
            if (!unit || unit->IsDead())
                continue;

            if (unit->GetLevel() > mover->GetLevel() + 5)
                continue;

            float range = unit->GetAttackDistance(mover);
            if (WorldPosition(unit).sqDistance(p->point) > range * range)
                continue;

            if (!unit->CanAttackOnSight(mover) || !unit->IsWithinLOSInMap(mover))
                continue;

            endP = p;
            break;
        }

        if (endP != fullPath.end())
            break;

        for (const HazardPosition& hazard : hazards)
        {
            const WorldPosition& hazardPosition = hazard.first;
            const float hazardRange = hazard.second;
            const float distance = p->point.sqDistance(hazardPosition);
            if (distance <= hazardRange * hazardRange)
            {

                endP = p;
                break;
            }
        }

        if (endP != fullPath.end())
            break;

        if (p->point.sqDistance(fullPath.begin()->point) > sPlayerbotAIConfig.reactDistance * sPlayerbotAIConfig.reactDistance)
            endP = p;
        else if (!p->isWalkable())
            endP = p;
        else if (p->point.sqDistance(prevP->point) > 125)
        {           
            endP = prevP;
        }


        if (endP != fullPath.end())
            break;



        prevP = p;
    }

    if (endP == fullPath.end())
        return;

    fullPath.erase(std::next(endP), fullPath.end());
}

std::ostringstream TravelPath::print()
{
    std::ostringstream out;

    out << sPlayerbotAIConfig.GetTimestampStr();
    out << "+00," << "1,";
    out << std::fixed;

    WorldPosition().printWKT(getPointPath(), out, 1);

    return out;
}

float TravelNodeRoute::getTotalDistance()
{
    float totalLength = 0;
    for (uint32 i = 0; i < nodes.size() - 2; i++)
    {
        totalLength += nodes[i]->linkDistanceTo(nodes[i + 1]);
    }

    return totalLength;
}

// twow-repo#342 (S3b-1 D2): the GO entry of the ride leg from -> to when it is a transport link with a non-zero object of an
// MO transport (ship / zeppelin); 0 otherwise (walk link, lift, unknown). hasPathTo first: getPathTo inserts (TravelNode.h).
static uint32 RideObjectOf(TravelNode* from, TravelNode* to)
{
    if (!from->hasPathTo(to))
        return 0;
    TravelNodePath* const path = from->getPathTo(to);
    uint32 const object = uint32(path->getPathObject());
    if (path->getPathType() != TravelNodePathType::transport || !object)
        return 0;
    GameObjectInfo const* info = sGOStorage.LookupEntry<GameObjectInfo>(object);
    return info && info->type == GAMEOBJECT_TYPE_MO_TRANSPORT ? object : 0;
}

// twow-repo#342 (S3b-1 D2, AiPlayerbot.Path.TransportBoardFix): the entry the points of route link nodes[i-1] -> nodes[i]
// carry: its own object, else the ride leg next to it in this route (next link first, previous second, none when they
// differ). Route-local, no name rule, no graph write; getTransportId() and the stored links are unchanged. Off: the object.
static uint32 RouteTransportEntry(std::vector<TravelNode*> const& nodes, std::size_t i, uint32 object)
{
    if (object || !sPlayerbotAIConfig.pathTransportBoardFix)
        return object;
    uint32 const next = i + 1 < nodes.size() ? RideObjectOf(nodes[i], nodes[i + 1]) : 0;
    uint32 const prev = i >= 2 ? RideObjectOf(nodes[i - 2], nodes[i - 1]) : 0;
    return ai::transport_board::InheritEntry(object, next, prev);
}

// twow-repo#342 (S3b-1 D2, review 18.10.): the route link from -> to is a transport link (a ride, a hop or a lift, any object).
static bool TransportLinkOf(TravelNode* from, TravelNode* to)
{
    return from->hasPathTo(to) && from->getPathTo(to)->getPathType() == TravelNodePathType::transport;
}

// twow-repo#342 (S3b-1 D2, AiPlayerbot.Path.TransportBoardFix, review 18.10.): route link nodes[i-1] -> nodes[i] is a
// 0-object dock hop with no transport link next to it in this route (the route starts or ends at a stop node, or walk links
// on both sides): no ride to board, so its points are walked instead of waited on as a run of entry 0. Off: never.
static bool RouteWalkHop(std::vector<TravelNode*> const& nodes, std::size_t i, uint32 object)
{
    if (object || !sPlayerbotAIConfig.pathTransportBoardFix)
        return false;
    bool const next = i + 1 < nodes.size() && TransportLinkOf(nodes[i], nodes[i + 1]);
    bool const prev = i >= 2 && TransportLinkOf(nodes[i - 2], nodes[i - 1]);
    return ai::transport_board::WalkHop(object, next, prev);
}

TravelPath TravelNodeRoute::buildPath(std::vector<WorldPosition> pathToStart, std::vector<WorldPosition> pathToEnd, Unit* bot)
{
    TravelPath travelPath;

    Unit* botForPath = bot;

    // twow-repo#592 (PATH-02): an incomplete step is only rebuilt while the startup generator or fish search runs
    // (isGeneratorRunning, not hasToGen: the GM debug node commands set that at runtime). At runtime this route comes
    // from getFullPath, without a bot, under the shared m_nMapMtx: rebuilding would write the node graph
    // (TravelNode::buildPath) from a map thread through a unitless PathInfo. An existing complete reverse path is used
    // read only instead (what the reverse build gave for it before: TravelNode::buildPath returns a complete path at
    // once); without one the step takes the existing "move to the node" branch, counted as route_incomplete
    // ([PathUnitlessBot]). With today's data every walk link is complete, so both rest.
    bool const mayBuild = sTravelNodeMap.isGeneratorRunning();

    if (!pathToStart.empty()) //From start position to start of path.
    {
        travelPath.addPath(pathToStart, PathNodeType::NODE_PREPATH);
    }

    TravelNode* prevNode = nullptr;
    for (auto& node : nodes)
    {
        if (prevNode)
        {
            TravelNodePath* nodePath = nullptr;
            if (prevNode->hasPathTo(node))  //Get the path to the next node if it exists.
                nodePath = prevNode->getPathTo(node);

            if ((!nodePath || !nodePath->getComplete()) && mayBuild) //Build the path to the next node if it doesn't exist.
            {
                if (!prevNode->isTransport())
                    nodePath = prevNode->buildPath(node, botForPath);
                else //For transports we have no proper path since the node is in air/water. Instead we build a reverse path and follow that.
                {
                    node->buildPath(prevNode, botForPath); //Reverse build to get proper path.
                    nodePath = prevNode->getPathTo(node);
                }
            }

            TravelNodePath returnNodePath;

            if ((!nodePath || !nodePath->getComplete()) && mayBuild) //It looks like we can't properly path to our node. Make a temporary reverse path and see if that works instead.
            {
                returnNodePath = *node->buildPath(prevNode, botForPath); //Build reverse path and save it to a temporary variable.
                std::vector<WorldPosition> path = returnNodePath.getPath();
                reverse(path.begin(), path.end()); //Reverse the path 
                returnNodePath.setPath(path);
                nodePath = &returnNodePath;
            }
            else if ((!nodePath || !nodePath->getComplete()) && !mayBuild && node->hasCompletePathTo(prevNode)) // twow-repo#592: read only
            {
                returnNodePath = *node->getPathTo(prevNode); //Copy of the complete reverse path, no build, no graph write.
                std::vector<WorldPosition> path = returnNodePath.getPath();
                reverse(path.begin(), path.end()); //Reverse the path
                returnNodePath.setPath(path);
                nodePath = &returnNodePath;
            }

            if (!nodePath || !nodePath->getComplete()) //If we can not build a path just try to move to the node.
            {
                if (!mayBuild)  // twow-repo#592: not rebuilt at runtime
                    ai::path_unitless_bot::routeIncomplete.fetch_add(1, std::memory_order_relaxed);
                travelPath.addPoint(*prevNode->getPosition(), PathNodeType::NODE_NODE);
            }
            else if (nodePath->getPathType() == TravelNodePathType::areaTrigger) //Teleport to next node.
            {
                travelPath.addPoint(*prevNode->getPosition(), PathNodeType::NODE_AREA_TRIGGER, nodePath->getPathObject()); //Entry point
                travelPath.addPoint(*node->getPosition(), PathNodeType::NODE_AREA_TRIGGER, nodePath->getPathObject());     //Exit point
            }
            else if (nodePath->getPathType() == TravelNodePathType::staticPortal) //Teleport to next node.
            {
                travelPath.addPoint(*prevNode->getPosition(), PathNodeType::NODE_STATIC_PORTAL, nodePath->getPathObject()); //Entry point
                travelPath.addPoint(*node->getPosition(), PathNodeType::NODE_STATIC_PORTAL, nodePath->getPathObject());     //Exit point
            }
            else if (nodePath->getPathType() == TravelNodePathType::transport &&
                RouteWalkHop(nodes, std::size_t(&node - nodes.data()), uint32(nodePath->getPathObject())))
            {
                // twow-repo#342 (S3b-1 D2, review 18.10.): a lone dock hop (no ride next to it) is walked (off: never here).
                travelPath.addPath(nodePath->getPath(), PathNodeType::NODE_PATH);
            }
            else if (nodePath->getPathType() == TravelNodePathType::transport) //Move onto transport
            {
                // twow-repo#342 (S3b-1 D2): an unfilled dock hop takes the adjacent ride's entry (off: the stored object).
                travelPath.addPath(nodePath->getPath(), PathNodeType::NODE_TRANSPORT,
                    RouteTransportEntry(nodes, std::size_t(&node - nodes.data()), uint32(nodePath->getPathObject())));
                //travelPath.addPoint(*prevNode->getPosition(), PathNodeType::NODE_TRANSPORT, nodePath->getPathObject()); //Departure point
                //travelPath.addPoint(*node->getPosition(), PathNodeType::NODE_TRANSPORT, nodePath->getPathObject());     //Arrival point        
            }
            else if (nodePath->getPathType() == TravelNodePathType::flightPath) //Use the flightpath
            {
                travelPath.addPath(nodePath->getPath(), PathNodeType::NODE_FLIGHTPATH, nodePath->getPathObject());
                //travelPath.addPoint(*prevNode->getPosition(), PathNodeType::NODE_FLIGHTPATH, nodePath->getPathObject()); //Departure point
                //travelPath.addPoint(*node->getPosition(), PathNodeType::NODE_FLIGHTPATH, nodePath->getPathObject());     //Arrival point        
            }
            else if (nodePath->getPathType() == TravelNodePathType::teleportSpell)
            {
                travelPath.addPoint(*prevNode->getPosition(), PathNodeType::NODE_TELEPORT, nodePath->getPathObject());
                travelPath.addPoint(*node->getPosition(), PathNodeType::NODE_TELEPORT, nodePath->getPathObject());
            }
            else
            {
                std::vector<WorldPosition> path = nodePath->getPath();

                if (path.size() > 1 && node != nodes.back()) //Remove the last point since that will also be the start of the next path.
                    path.pop_back();

                if (path.size() > 1 && prevNode->isPortal() && nodePath->getPathType() != TravelNodePathType::areaTrigger) //Do not move to the area trigger if we don't plan to take the portal.
                    path.erase(path.begin());

                if (path.size() > 1 && prevNode->isTransport() && nodePath->getPathType() != TravelNodePathType::transport) //Do not move to the transport if we aren't going to take it.
                    path.erase(path.begin());

                travelPath.addPath(path, PathNodeType::NODE_PATH);
            }
        }
        prevNode = node;
    }

    if (!pathToEnd.empty())
    {
        travelPath.addPath(pathToEnd, PathNodeType::NODE_PATH);
    }

    return travelPath;
}

std::ostringstream TravelNodeRoute::print()
{
    std::ostringstream out;

    out << sPlayerbotAIConfig.GetTimestampStr();
    out << "+00" << ",0," << "\"LINESTRING(";

    for (auto& node : nodes)
    {
        out << std::fixed << node->getPosition()->getDisplayX() << " " << node->getPosition()->getDisplayY() << ",";
    }

    out << ")\"";

    return out;
}

TravelNodeMap::TravelNodeMap(TravelNodeMap* baseMap)
{
    TravelNode* newNode;

    baseMap->m_nMapMtx.lock_shared();

    for (auto& node : baseMap->getNodes())
    {
        addNode(*node->getPosition(), node->getName(), node->isImportant(), true, node->isTransport(), node->getTransportId());
    }

    for (auto& node : baseMap->getNodes())
    {
        newNode = getNode(node);

        for (auto& path : *node->getPaths())
        {
            TravelNode* endNode = getNode(path.first);

            newNode->setPathTo(endNode, path.second);
        }
    }

    baseMap->m_nMapMtx.unlock_shared();
}

TravelNode* TravelNodeMap::addNode(WorldPosition pos, std::string preferedName, bool isImportant, bool checkDuplicate, bool transport, uint32 transportId)
{
    TravelNode* newNode;

    if (checkDuplicate)
    {
        newNode = getNode(pos, nullptr, 5.0f);
        if (newNode)
            return newNode;
    }

    std::string finalName = preferedName;

    if (!isImportant)
    {
        std::regex last_num("[[:digit:]]+$");
        finalName = std::regex_replace(finalName, last_num, "");
        uint32 nameCount = 1;

        for (auto& node : getNodes(pos))
        {
            if (node->getName().find(preferedName + std::to_string(nameCount)) != std::string::npos)
                nameCount++;
        }

        if(nameCount)
            finalName += std::to_string(nameCount);
    }

    newNode = new TravelNode(pos, finalName, isImportant);

    m_nodes.push_back(newNode);
    m_map_nodes[pos.getMapId()].push_back(newNode);

    return newNode;
}

void TravelNodeMap::removeNode(TravelNode* node)
{
    node->removeLinkTo(NULL, true);

    uint32 mapId = node->getMapId();

    for (auto& tnode : m_map_nodes[mapId])
    {
        if (tnode == node)
        {
            delete tnode;
            tnode = nullptr;
        }
    }

    for (auto& tnode : m_nodes)
    {
        if (tnode == node)
        {
            tnode = nullptr;
        }
    }

    m_nodes.erase(std::remove(m_nodes.begin(), m_nodes.end(), nullptr), m_nodes.end());
    m_map_nodes[mapId].erase(std::remove(m_map_nodes[mapId].begin(), m_map_nodes[mapId].end(), nullptr), m_map_nodes[mapId].end());
}

void TravelNodeMap::fullLinkNode(TravelNode* startNode, Unit* bot)
{
    WorldPosition* startPosition = startNode->getPosition();
    std::vector<TravelNode*> linkNodes = getNodes(*startPosition);

    for (auto& endNode : linkNodes)
    {
        if (endNode == startNode)
            continue;

        if (startNode->hasLinkTo(endNode))
            continue;

        startNode->buildPath(endNode, bot);
        endNode->buildPath(startNode, bot);
    }

    startNode->setLinked(true);
}

std::vector<TravelNode*> TravelNodeMap::getNodes(WorldPosition pos, float range, uint32 transportEntry)
{
    std::vector<TravelNode*> retVec;
    // twow-repo#592 (PATH-02): find() instead of operator[]. getRoute(position) calls this under the shared m_nMapMtx,
    // and operator[] inserted an empty vector for a map without nodes (OB-30: map 451) - a write into the hash table
    // while other map threads read it. Same answer as before: no nodes for such a map.
    auto const mapNodes = m_map_nodes.find(pos.getMapId());
    if (mapNodes == m_map_nodes.end())
        return retVec;

    for (auto& node : mapNodes->second)
    {
        if (range >= 0 && node->getDistance(pos) > range)
            continue;

        if (transportEntry && node->getTransportId() != transportEntry)
            continue;

        retVec.push_back(node);
    }

    std::sort(retVec.begin(), retVec.end(), [pos](TravelNode* i, TravelNode* j) { return i->getPosition()->distance(pos) < j->getPosition()->distance(pos); });

    return retVec;
}

TravelNode* TravelNodeMap::getNode(WorldPosition pos, std::vector<WorldPosition>& ppath, Unit* bot, float range)
{
    if (bot && !bot->IsInWorld())
        return NULL;

    uint32 c = 0;

    std::vector<TravelNode*> nodes = sTravelNodeMap.getNodes(pos, range);
    for (auto& node : nodes)
    {
        if (!bot || pos.canPathTo(*node->getPosition(), bot))
            return node;

        c++;

        if (c > 5) //Max 5 attempts
            break;
    }

    return NULL;
}

// twow-repo#575 F4-2 (upstream d5fd5877, AiPlayerbot.Path.HearthFromBotNode): may a portal stub (hearthstone, mage teleport)
// leave the bot node "start" for "target" on the way to "goal"? The gate is path_fail::CheckBotNodeStub; the trace counts why.
static bool BotNodeStubAllowed(ai::path_fail::HearthTrace& trace, TravelNode* start, TravelNode* target, TravelNode* goal, float unitSpeed)
{
    WorldPosition const* const from = start->getPosition();
    WorldPosition const* const to = target->getPosition();
    WorldPosition const* const end = goal->getPosition();
    bool const botGoalSameMap = from->getMapId() == end->getMapId();
    bool const stubGoalSameMap = to->getMapId() == end->getMapId();
    ai::path_fail::HearthGate const gate = ai::path_fail::CheckBotNodeStub(target == goal || target->hasRouteTo(goal), botGoalSameMap,
        botGoalSameMap ? from->distance(*end) : 0.0f, stubGoalSameMap, stubGoalSameMap ? to->distance(*end) : 0.0f, unitSpeed);
    trace.Note(gate);
    return gate == ai::path_fail::HearthGate::Allow;
}

// twow-repo#575 F4-2: the end leg of a fallback route, built like the pair loop's (navmesh path end node -> target within 1 yd,
// else at the water surface; another map: the two points). False = no end leg, the end path stays empty.
static bool HearthEndLeg(WorldPosition endNodePosition, WorldPosition endPos, Unit* unit, std::vector<WorldPosition>& endPath)
{
    endPath.clear();
    if (endNodePosition.getMapId() != endPos.getMapId())
    {
        endPath = {endNodePosition, endPos};
        return true;
    }

    endPath = endNodePosition.getPathTo(endPos, unit);
    bool hasPath = endPos.isPathTo(endPath, 1.0f);
    if (!hasPath)
    {
        WorldPosition surfaceNode = endNodePosition;
        WorldPosition surfaceEnd = endPos;
        if (surfaceNode.setAtWaterSurface() || surfaceEnd.setAtWaterSurface())
        {
            endPath = surfaceNode.getPathTo(surfaceEnd, unit);
            hasPath = surfaceEnd.isPathTo(endPath, 1.0f);
        }
    }
    if (!hasPath)
        endPath.clear();
    return hasPath;
}

// twow-repo#575 F4-2 follow-up: the fallback's wall time so far, in microseconds (for the [HearthRoute] summary).
static uint64 HearthElapsedUs(std::chrono::steady_clock::time_point start)
{
    auto const us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    return us > 0 ? uint64(us) : 0;
}

// twow-repo#575 F4-2: one [HearthRoute] line per fallback within the minute's budget (30), a summary of the previous minute.
// route = the found route (null: none). via= the first stub's spell (8690 hearthstone, else a mage teleport), land_* where it
// lands, transport_legs= ship / zeppelin legs after it - a map change by hearthstone and one by transport stay apart.
static void LogHearthRoute(Player* bot, WorldPosition const& from, WorldPosition const& to, TravelNodeRoute* route,
    ai::path_fail::HearthTrace const& trace)
{
    ai::path_fail::Counters& counters = ai::path_fail::HearthCounters();
    ai::path_fail::HearthCost& cost = ai::path_fail::HearthCosts();
    uint32 fallbacks = 0, logged = 0, unused = 0;
    if (counters.Roll(uint64(time(nullptr)), fallbacks, logged, unused))
        sLog.outBasic("[HearthRoute] summary%s", ai::path_fail::FormatHearthSummary(fallbacks, logged, cost.Take()).c_str());
    // twow-repo#575 F4-2 follow-up: every fallback's cost counts, also beyond the line budget.
    cost.Add(trace);
    if (!counters.Take(ai::path_fail::DefaultLinesPerMinute))
        return;

    uint32 spell = 0, transportLegs = 0, landMap = 0;
    float landDist = -1.0f;
    if (route)
    {
        std::vector<TravelNode*> const nodes = route->getNodes();
        for (size_t i = 0; i + 1 < nodes.size(); ++i)
        {
            auto const link = nodes[i]->getLinks()->find(nodes[i + 1]);
            if (link == nodes[i]->getLinks()->end())
                continue;
            TravelNodePathType const type = link->second->getPathType();
            if (type == TravelNodePathType::teleportSpell && !spell)
            {
                spell = uint32(link->second->getPathObject());
                WorldPosition const* const land = nodes[i + 1]->getPosition();
                landMap = land->getMapId();
                landDist = landMap == to.getMapId() ? land->distance(to) : -1.0f;
            }
            else if (type == TravelNodePathType::transport)
                ++transportLegs;
        }
    }

    sLog.outBasic("[HearthRoute] bot=%u level=%u result=%s via=%s spell=%u map=%u to_map=%u dist=%.0f land_map=%u land_dist=%.0f "
        "transport_legs=%u%s",
        bot->GetGUIDLow(), uint32(bot->GetLevel()), route ? "route" : "no_route", !route ? "-" : spell == 8690 ? "hearth" : "teleport", spell,
        from.getMapId(), to.getMapId(), from.getMapId() == to.getMapId() ? from.distance(to) : -1.0f, landMap, landDist, transportLegs,
        ai::path_fail::FormatHearthTrace(trace).c_str());
}

TravelNodeRoute TravelNodeMap::getRoute(TravelNode* start, TravelNode* goal, Unit* unit, ai::path_fail::HearthTrace* botNode)
{
    float unitSpeed = unit ? unit->GetSpeed(MOVE_RUN) : 7.0f;

    if (start == goal)
        return TravelNodeRoute();

    // twow-repo#575 F4-2: the bot node of the hearthstone fallback has no links and so never a precomputed reach; with
    // AiPlayerbot.Path.HearthFromBotNode (botNode set) it goes on to its portal stubs, each behind the gate. Else as before.
    if(!botNode && !start->hasRouteTo(goal))
        return TravelNodeRoute();

    //Basic A* algoritm
    std::unordered_map<TravelNode*, TravelNodeStub> m_stubs;

    TravelNodeStub* startStub = &m_stubs.insert(std::make_pair(start, TravelNodeStub(start))).first->second;

    TravelNodeStub* currentNode, * childNode;

    float f, g, h;

    std::vector<TravelNodeStub*> open, closed;

    std::vector<TravelNode*> portNodes;

    Player* bot = dynamic_cast<Player*>(unit);
    if (bot)
    {
        PlayerbotAI* ai = GetBotAI(bot);
        if (ai)
        {
            AiObjectContext* context = ai->GetAiObjectContext();

            if (ai->HasCheat(BotCheatMask::gold))
                startStub->currentGold = 10000000;
            else {
                startStub->currentGold = 9999999;
                for (ObjectGuid guid : AI_VALUE(std::list<ObjectGuid>, "group members"))
                {
                    Player* player = sObjectMgr.GetPlayer(guid);

                    if (!player)
                        continue;

                    if (!ai->IsGroupLeader() && player != bot)
                        continue;

                    if (!ai->IsSafe(player))
                    {
                        startStub->currentGold = 0;
                        continue;
                    }

                    if (!GetBotAI(player))
                        continue;

                    startStub->currentGold = std::min(startStub->currentGold, PAI_VALUE2(uint32, "free money for", (uint32)NeedMoneyFor::travel));
                }
            }

            if (AI_VALUE2(bool, "action useful", "hearthstone") && bot->IsAlive())
            {
                TravelNode* homeNode = sTravelNodeMap.getNode(AI_VALUE(WorldPosition, "home bind"), nullptr, 50.0f);
                if (homeNode && (!botNode || BotNodeStubAllowed(*botNode, start, homeNode, goal, unitSpeed)))
                {
                    PortalNode* portNode = new PortalNode(start);
                    portNode->SetPortal(start, homeNode, 8690);

                    childNode = &m_stubs.insert(std::make_pair(portNode, TravelNodeStub(portNode))).first->second;

                    childNode->m_g = ai::path_fail::UpstreamHearthStubSeconds(AI_VALUE(uint32, "death count")); //If we can walk there in 10 minutes, walk instead.
                    childNode->m_h = childNode->dataNode->fDist(goal) / unitSpeed;
                    childNode->m_f = childNode->m_g + childNode->m_h;

                    open.push_back(childNode);
                    std::push_heap(open.begin(), open.end(), [](TravelNodeStub* i, TravelNodeStub* j) {return i->m_f < j->m_f; });
                    childNode->open = true;
                    portNodes.push_back(portNode);
                }
            }
        }
        else
            startStub->currentGold = bot->GetMoney();       

        std::vector<uint32> teleSpells = { 3561,3562,3563,3565,3566,3567,18960 };

        for (auto spellId : teleSpells)
        {
            if (!bot->IsAlive())
                continue;

            if (bot->IsInCombat())
                continue;

            if (!bot->HasSpell(spellId))
                continue;

            if (!sServerFacade.IsSpellReady(bot, spellId))
                continue;

            if (!sSpellMgr.GetSpellTargetPosition(spellId))
                continue;

            if (ai)
            {
                AiObjectContext* context = ai->GetAiObjectContext();
                if (AI_VALUE2(uint32, "has reagents for", spellId) == 0)
                    continue;
            }

            WorldPosition telePos(sSpellMgr.GetSpellTargetPosition(spellId));

            TravelNode* homeNode = sTravelNodeMap.getNode(telePos, nullptr, 10.0f);

            if (!homeNode)
                continue;

            if (botNode && !BotNodeStubAllowed(*botNode, start, homeNode, goal, unitSpeed))   // twow-repo#575 F4-2: same gate
                continue;

            PortalNode* portNode = new PortalNode(start);
            portNode->SetPortal(start, homeNode, spellId);

            childNode = &m_stubs.insert(std::make_pair(portNode, TravelNodeStub(portNode))).first->second;

            childNode->m_g = MINUTE; //If we can walk there in a minute. Walk instead.
            childNode->m_h = childNode->dataNode->fDist(goal) / unitSpeed;
            childNode->m_f = childNode->m_g + childNode->m_h;

            open.push_back(childNode);
            std::push_heap(open.begin(), open.end(), [](TravelNodeStub* i, TravelNodeStub* j) {return i->m_f < j->m_f; });
            childNode->open = true;
            portNodes.push_back(portNode);
        }
    }

    if (open.size() == 0 && !start->hasRouteTo(goal))
    {
        for (auto node : portNodes) delete node;
        return TravelNodeRoute();
    }

    std::make_heap(open.begin(), open.end(), [](TravelNodeStub* i, TravelNodeStub* j) {return i->m_f < j->m_f; });

    open.push_back(startStub);
    std::push_heap(open.begin(), open.end(), [](TravelNodeStub* i, TravelNodeStub* j) {return i->m_f < j->m_f; });
    startStub->open = true;

    while (!open.empty())
    {
        std::sort(open.begin(), open.end(), [](TravelNodeStub* i, TravelNodeStub* j) {return i->m_f < j->m_f; });

        currentNode = open.front(); // pop n node from open for which f is minimal

        std::pop_heap(open.begin(), open.end(), [](TravelNodeStub* i, TravelNodeStub* j) {return i->m_f < j->m_f; });
        open.pop_back();
        currentNode->open = false;

        currentNode->close = true;
        closed.push_back(currentNode);

        if (currentNode->dataNode == goal)
        {
            TravelNodeStub* parent = currentNode->parent;

            std::vector<TravelNode*> path;

            path.push_back(currentNode->dataNode);

            while (parent != nullptr)
            {
                path.push_back(parent->dataNode);
                parent = parent->parent;
            }

            std::reverse(path.begin(), path.end());

            return TravelNodeRoute(path, portNodes);
        }

        for (const auto& link : *currentNode->dataNode->getLinks())// for each successor n' of n
        {
            TravelNode* linkNode = link.first;

            float linkCost = link.second->getCost(unit, currentNode->currentGold);

            if (linkCost <= 0)
                continue;

            childNode = &m_stubs.insert(std::make_pair(linkNode, TravelNodeStub(linkNode))).first->second;

            g = currentNode->m_g + linkCost; // stance from start + distance between the two nodes
            if ((childNode->open || childNode->close) && childNode->m_g <= g) // n' is already in opend or closed with a lower cost g(n')
                continue; // consider next successor
            float distance = childNode->dataNode->fDist(goal);

            if (distance == FLT_MAX)
                continue;

            h = distance / unitSpeed;
            f = g + h; // compute f(n')
            childNode->m_f = f;
            childNode->m_g = g;
            childNode->m_h = h;
            childNode->parent = currentNode;

            if (bot && !bot->isTaxiCheater())
                childNode->currentGold = currentNode->currentGold - link.second->getPrice();

            if (childNode->close)
                childNode->close = false;
            if (!childNode->open)
            {
                open.push_back(childNode);
                std::push_heap(open.begin(), open.end(), [](TravelNodeStub* i, TravelNodeStub* j) {return i->m_f < j->m_f; });
                childNode->open = true;
            }
        }
    }

    for (auto node : portNodes) delete node;

    return TravelNodeRoute();
}

TravelNodeRoute TravelNodeMap::getRoute(WorldPosition startPos, WorldPosition endPos, std::vector<WorldPosition>& startPath, std::vector<WorldPosition>& endPath, Unit* unit, ai::path_fail::RouteFailDetail* outDetail)
{
    if (m_nodes.empty())
        return TravelNodeRoute();

    uint32 transportEntry = 0;

    if (unit && unit->GetTransport())
        transportEntry = unit->GetTransport()->GetEntry();

    std::vector<WorldPosition> newStartPath;
    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteFailEarlySkip): start, exact target and direct gap of this search,
    // kept with a route-fail cooldown set below. Only getFullPath hands in a direct path (it starts at startPos); the
    // other callers pass an empty start path, so their cooldowns stay without origin and never allow an early skip.
    ai::stall_guard::RouteFailOrigin failOrigin;
    if (sPlayerbotAIConfig.perfRouteFailEarlySkip && !startPath.empty())
        failOrigin = ai::stall_guard::MakeRouteFailOrigin(startPos.getMapId(), startPos.getX(), startPos.getY(), startPos.getZ(),
            endPos.getX(), endPos.getY(), endPos.getZ(), startPath.back().distance(endPos));
    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteTimeTrace): the phases of a getFullPath build; null otherwise (no clock).
    ai::route_time::RouteTimes* const routeTimes = ai::route_time::Active();
    std::uint64_t const nodesStartUs = routeTimes ? ai::bot_update::NowUs() : 0;
    std::vector<TravelNode*> startNodes = getNodes(startPos, -1, transportEntry), endNodes = getNodes(endPos);
    if (routeTimes)
        routeTimes->Add(ai::route_time::Phase::Nodes, ai::bot_update::SinceUs(nodesStartUs));

    if (startNodes.empty() || endNodes.empty())
    {
        if (outDetail)   // twow-repo#575 (PATH-01 #1)
            outDetail->noNodes = true;
        return TravelNodeRoute();
    }

    // #416: time budget for this search (up to 5 x 5 node pairs, each an A* plus
    // mmap path searches). A bot whose search for a target cell ran over budget
    // gets no new search for that cell for a while (no retry storm).
    Player* const routeBot = unit ? dynamic_cast<Player*>(unit) : nullptr;
    uint32 const routeNow = uint32(time(nullptr));
    uint64 const routeKey = routeBot ? ai::stall_guard::RouteCooldownStore::Key(routeBot->GetGUIDLow(), endPos.getMapId(), endPos.getX(), endPos.getY()) : 0;
    if (routeBot && ai::stall_guard::RouteCooldowns().IsBlocked(routeKey, routeNow))
    {
        if (sPlayerbotAIConfig.perfRouteFailCooldownSeconds)   // twow-repo#541 (L1b): [RouteFail] skips
            ai::stall_guard::routeCooldownSkips.fetch_add(1, std::memory_order_relaxed);
        if (outDetail)   // twow-repo#575 (PATH-01 #1)
            outDetail->cooldownSkip = true;
        return TravelNodeRoute();
    }
    uint32 const routeStart = WorldTimer::getMSTime();
    uint32 routePairs = 0;

    uint32 startNr = std::min(5, (int)startNodes.size());
    uint32 endNr = std::min(5, (int)endNodes.size());

    //Partial sort to get the closest 5 nodes at the begin of the array.        
    std::partial_sort(startNodes.begin(), startNodes.begin() + startNr, startNodes.end(), [startPos](TravelNode* i, TravelNode* j) {return i->getPosition()->sqDistance(startPos) < j->getPosition()->sqDistance(startPos); });
    startNodes.resize(startNr);
    std::partial_sort(endNodes.begin(), endNodes.begin() + endNr, endNodes.end(), [endPos](TravelNode* i, TravelNode* j) {return i->getPosition()->sqDistance(endPos) < j->getPosition()->sqDistance(endPos); });
    endNodes.resize(endNr);

    // twow-repo#575 (PATH-01 #1): the candidates this search works with, for [RouteFailDetail].
    if (outDetail)
    {
        outDetail->startNodes = startNr;
        outDetail->endNodes = endNr;
        outDetail->startNode = startNodes.front()->getName();
        outDetail->endNode = endNodes.front()->getName();
        outDetail->startNodeDist = startNodes.front()->getPosition()->distance(startPos);
        outDetail->endNodeDist = endNodes.front()->getPosition()->distance(endPos);
    }

    uint64 uid = urand(0, UINT32_MAX) * urand(0, UINT32_MAX);

    std::vector<TravelNode*> badStartNodes, badEndNodes;

    // twow-repo#575 (live pin 3s, 04.12.2026): why the pairs fail, for [RouteFailDetail]. Counted only with a detail (trace on),
    // written with the other loop results after the loop; the search itself is unchanged.
    bool const failDiag = outDetail != nullptr;
    uint32 astarSame = 0, astarNoRoute = 0, astarExhausted = 0, endLegBestPts = 0;
    float endLegBestGap = -1.0f, endLegBestDz = 0.0f, startLegBestGap = -1.0f;

    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RoutePrecheck): the target and start checks of this getFullPath build
    // (RoutePrecheckPolicy.h; other callers of getRoute run as before). Level 1 only counts and compares with the
    // result below. From level 2 a check that proves no pair can give a route marks every start node bad: the loop then
    // runs no A* and no leg and ends without a route - the same result, earlier; the hearthstone fallback and the
    // route-fail cooldown after the loop run as before. Off: precheckOn stays false.
    route_precheck::BuildContext* const precheck = route_precheck::ActiveBuild();
    bool const precheckOn = precheck && precheck->Matches(startPos.getMapId(), startPos.getX(), startPos.getY(), startPos.getZ(),
        endPos.getMapId(), endPos.getX(), endPos.getY(), endPos.getZ());
    if (precheckOn && RunRoutePrecheck(*precheck, routeBot, unit, startPos, endPos, startPath, startNodes, endNodes))
        return TravelNodeRoute();
    if (precheckOn && precheck->skipped != route_precheck::Kind::None)
    {
        badStartNodes = startNodes;
        if (precheck->skipped == route_precheck::Kind::End)
            badEndNodes = endNodes;
    }
    // #592: with the direct attempt deferred (level 4) the start path is { startPos } and its gap is no attempt's. Run late,
    // its gap is the real one; never run (target / start check skip), the gap is unknown and the cooldown keeps no origin
    // (fail closed: the pre-check proves nothing for a target up to 1 yd away).
    if (precheckOn && precheck->directDeferred && failOrigin.known)
    {
        if (precheck->directLate)
            failOrigin.directGap = precheck->lateGap;
        else
            failOrigin.known = false;
    }

    //Cycle over the combinations of these 5 nodes.
    for (auto& endNode : endNodes)
    {
        endPath.clear();
        for (auto& startNode : startNodes)
        {
            if (std::find(badStartNodes.begin(), badStartNodes.end(), startNode) != badStartNodes.end())
                continue;

            WorldPosition startNodePosition = *startNode->getPosition();
            WorldPosition endNodePosition = *endNode->getPosition();

            float maxStartDistance = startNode->isTransport() ? 20.0f : 1.0f;

            uint32 const routeElapsed = WorldTimer::getMSTimeDiffToNow(routeStart);
            if (ai::stall_guard::BudgetExceeded(routeElapsed, ai::stall_guard::RouteBudgetMs))
            {
                if (routeBot)
                    ai::stall_guard::RouteCooldowns().Block(routeKey, routeNow + ai::stall_guard::RouteCooldownSeconds, routeNow);
                sLog.outBasic("[TravelRoute] state=budget_exceeded bot=%u ms=%u pairs=%u map=%u x=%.0f y=%.0f cooldown_seconds=%u",
                    routeBot ? routeBot->GetGUIDLow() : 0u, routeElapsed, routePairs, endPos.getMapId(), endPos.getX(), endPos.getY(),
                    routeBot ? ai::stall_guard::RouteCooldownSeconds : 0u);
                if (outDetail)   // twow-repo#575 (PATH-01 #1)
                {
                    outDetail->budgetStop = true;
                    outDetail->pairs = routePairs;
                }
                return TravelNodeRoute();
            }
            ++routePairs;
            if (outDetail)   // twow-repo#575 (PATH-01 #1): pairs on every path (also successes, for the #430 L0 trace)
                outDetail->pairs = routePairs;

            std::uint64_t const astarStartUs = routeTimes ? ai::bot_update::NowUs() : 0;
            TravelNodeRoute route = getRoute(startNode, endNode, unit);
            if (routeTimes)
                routeTimes->Add(ai::route_time::Phase::AStar, ai::bot_update::SinceUs(astarStartUs));

            if (transportEntry)
            {
                if (outDetail && route.isEmpty())   // twow-repo#575 (PATH-01 #1)
                {
                    outDetail->transportRoute = true;
                    outDetail->pairs = routePairs;
                }
                return route;
            }

            if (route.isEmpty())
            {
                // twow-repo#575: the node A* returns no route for one node, for nodes in separate graph parts (its own
                // hasRouteTo check, cached on the node), or when the link costs leave no path.
                if (failDiag)
                {
                    if (startNode == endNode)
                        ++astarSame;
                    else if (!startNode->hasRouteTo(endNode))
                        ++astarNoRoute;
                    else
                        ++astarExhausted;
                }
                continue;
            }

            if (endPath.empty())
            {
                ai::route_time::PhaseTimer const endLegTimer(routeTimes, ai::route_time::Phase::EndLeg);   // twow-repo#592
                if (endPos.mapid == startPos.mapid)
                {
                    endPath = endNodePosition.getPathTo(endPos, unit);

                    bool hasPath = endPos.isPathTo(endPath, 1.0f);

                    if (!hasPath)
                    {
                        WorldPosition surfaceNode = endNodePosition;
                        WorldPosition surfaceEnd = endPos;
                        if (surfaceNode.setAtWaterSurface() || surfaceEnd.setAtWaterSurface())
                        {
                            endPath = surfaceNode.getPathTo(surfaceEnd, unit);
                            hasPath = surfaceEnd.isPathTo(endPath, 1.0f);
                        }
                    }

                    if (!hasPath)
                    {
                        if (failDiag && !endPath.empty())   // twow-repo#575: how close the end leg came to the target
                            ai::path_fail::NoteLegGap(endPath.back().getX(), endPath.back().getY(), endPath.back().getZ(), endPath.size(),
                                endPos.getX(), endPos.getY(), endPos.getZ(), endLegBestGap, &endLegBestDz, &endLegBestPts);
                        endPath.clear();
                        badEndNodes.push_back(endNode);
                        // #452 (heap profile 01.10.): a discarded route frees its portal nodes.
                        route.cleanTempNodes();
                        break;
                    }
                }
                else
                    endPath = {*endNode->getPosition(), endPos};
            }

            //Check if the bot can actually walk to this start position.
            std::uint64_t const startLegStartUs = routeTimes ? ai::bot_update::NowUs() : 0;   // twow-repo#592
            newStartPath = startPath;

            bool hasPath = (startNodePosition.cropPathTo(newStartPath, maxStartDistance));

            if (!hasPath)
            {
                newStartPath = startPos.getPathTo(startNodePosition, unit);
                hasPath = startNodePosition.isPathTo(newStartPath, maxStartDistance);
            }

            if (!hasPath)
            {
                WorldPosition surfaceStart = startPos;
                WorldPosition surfaceNode = startNodePosition;
                if (surfaceStart.setAtWaterSurface() || surfaceNode.setAtWaterSurface())
                {
                    newStartPath = surfaceStart.getPathTo(surfaceNode, unit);
                    hasPath = surfaceNode.isPathTo(newStartPath, maxStartDistance);
                }
            }
            if (routeTimes)
                routeTimes->Add(ai::route_time::Phase::StartLeg, ai::bot_update::SinceUs(startLegStartUs));

            if (hasPath)
            {
                startPath = newStartPath;
                if (precheckOn)   // twow-repo#592: a route although a check had called it impossible ([RoutePrecheck] wrong=)
                    CountPrecheckRoute(*precheck);

                if (sPlayerbotAIConfig.hasLog("deadzone.csv"))
                {
                    PathFindResult fromResult = testPathToLoop(startPos, startNodePosition, unit, uid, {startPos, startNodePosition}, "start");

                    PathFindResult toResult = testPathToLoop(endNodePosition, endPos, unit, uid, {endNodePosition, endPos}, "end");                

                    std::vector<WorldPosition> routePoints;
                    for (auto& p : route.getNodes())
                        routePoints.push_back(*p->getPosition());
                    testPathToLoop(startPos, endPos, unit, uid, routePoints, "route");
                }

                return route;
            }           

            if (failDiag && !newStartPath.empty())   // twow-repo#575: how close the start leg came to its node
                ai::path_fail::NoteLegGap(newStartPath.back().getX(), newStartPath.back().getY(), newStartPath.back().getZ(),
                    newStartPath.size(), startNodePosition.getX(), startNodePosition.getY(), startNodePosition.getZ(), startLegBestGap,
                    nullptr, nullptr);
            badStartNodes.push_back(startNode);
            // #452: a discarded route frees its portal nodes (hearthstone, teleports).
            route.cleanTempNodes();
        }
    }

    // twow-repo#575 (PATH-01 #1): what the pair loop saw; the hearthstone try below does not change it.
    if (outDetail)
    {
        outDetail->pairs = routePairs;
        outDetail->badStart = uint32(badStartNodes.size());
        outDetail->badEnd = uint32(badEndNodes.size());
        outDetail->astarSame = astarSame;   // twow-repo#575 (live pin 3s, 04.12.2026): the causes counted in the loop
        outDetail->astarNoRoute = astarNoRoute;
        outDetail->astarExhausted = astarExhausted;
        outDetail->endLegBestGap = endLegBestGap;
        outDetail->endLegBestDz = endLegBestDz;
        outDetail->endLegBestPts = endLegBestPts;
        outDetail->startLegBestGap = startLegBestGap;
    }

    
    if (sPlayerbotAIConfig.hasLog("deadzone.csv"))
    {
        for (auto& startNode : badStartNodes)
        {
            PathFindResult result = testPathToLoop(startPos ,* startNode->getPosition(), unit, uid, {}, "start");
        }
        for (auto& endNode : badEndNodes)
        {
            PathFindResult result = testPathToLoop(*endNode->getPosition() , endPos, unit, uid, {}, "end");
        }
    }

    Player* bot = dynamic_cast<Player*>(unit);
    if (bot)
    {
        ai::route_time::PhaseTimer const hearthTimer(routeTimes, ai::route_time::Phase::Hearth);   // twow-repo#592
        PlayerbotAI* ai = GetBotAI(bot);
        AiObjectContext* context = ai->GetAiObjectContext();
        if (AI_VALUE2(bool, "action useful", "hearthstone"))
        {
            // twow-repo#575 F4-2 (upstream d5fd5877, AiPlayerbot.Path.HearthFromBotNode, default 0): with the switch the bot node
            // reaches the node A* (its portal stubs behind the gate), an end node whose end leg failed above is no goal, and a
            // found route gets its end leg like a pair route (else the next end node). This branch runs only after every node
            // pair - flight, ship and zeppelin links included - gave no route, and the bot node has no links of its own: a stub
            // never competes with a transport. One [HearthRoute] line per fallback. Off: the bot node stops at the reach check.
            bool const hearthFromBot = sPlayerbotAIConfig.pathHearthFromBotNode;
            ai::path_fail::HearthTrace hearthTrace;
            // twow-repo#575 F4-2 follow-up: the fallback's cost for the summary (clock and A* count only with the switch).
            std::chrono::steady_clock::time_point const hearthStart =
                hearthFromBot ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point();
            startPath.clear();
            TravelNode* botNode = new TravelNode(startPos, "Bot Pos", false);
            botNode->setPoint(startPos);

            for (auto& endNode : endNodes)
            {
                if (hearthFromBot && std::find(badEndNodes.begin(), badEndNodes.end(), endNode) != badEndNodes.end())
                {
                    ++hearthTrace.badEnd;
                    continue;
                }

                uint32 const gatedBefore = hearthTrace.Gated();
                TravelNodeRoute route = getRoute(botNode, endNode, bot, hearthFromBot ? &hearthTrace : nullptr);
                if (hearthFromBot)
                    hearthTrace.NoteAStar(gatedBefore);

                if (hearthFromBot && !route.isEmpty() && !HearthEndLeg(*endNode->getPosition(), endPos, unit, endPath))
                {
                    ++hearthTrace.badEnd;
                    route.cleanTempNodes();
                    continue;
                }

                if (!route.isEmpty())
                {
                    if (hearthFromBot)
                    {
                        hearthTrace.us = HearthElapsedUs(hearthStart);
                        LogHearthRoute(bot, startPos, endPos, &route, hearthTrace);
                    }
                    route.addTempNodes({botNode});
                    std::vector<WorldPosition> routePoints;
                    for (auto& p : route.getNodes())
                        routePoints.push_back(*p->getPosition());
                    testPathToLoop(startPos, endPos, unit, uid, routePoints, "route");
                    return route;
                }

                route.cleanTempNodes();
            }

            if (hearthFromBot)   // twow-repo#575 F4-2: the fallback ran and found nothing
            {
                hearthTrace.us = HearthElapsedUs(hearthStart);
                LogHearthRoute(bot, startPos, endPos, nullptr, hearthTrace);
                if (outDetail)
                    outDetail->hearth = 1;
            }

            // #452: the bot node belongs to no route.
            delete botNode;
        }
        else if (outDetail && sPlayerbotAIConfig.pathHearthFromBotNode)   // twow-repo#575 F4-2: hearthstone not usable, no fallback
            outDetail->hearth = 0;
    }

    // twow-repo#541 (L1b, AiPlayerbot.Perf.RouteFailCooldownSeconds, default 0): every node pair (and the hearthstone
    // route) was tried without a route. With the switch the same bot and target cell get no new search for that many
    // seconds, like after an exceeded budget above; until then the caller gets this same empty route at once.
    // Off: no cooldown, no counter - the next MoveTo searches again as before.
    if (routeBot && sPlayerbotAIConfig.perfRouteFailCooldownSeconds)
    {
        ai::stall_guard::RouteCooldowns().Block(routeKey, routeNow + sPlayerbotAIConfig.perfRouteFailCooldownSeconds, routeNow, failOrigin);
        ai::stall_guard::routeFailBlocks.fetch_add(1, std::memory_order_relaxed);
    }

    return TravelNodeRoute();
}

TravelPath TravelNodeMap::getFullPath(WorldPosition startPos, WorldPosition endPos, Unit* unit, ai::path_fail::RouteFailDetail* outDetail)
{
    TravelPath movePath;
    std::vector<WorldPosition> beginPath, endPath;

    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteFailEarlySkip, only with RouteFailCooldownSeconds > 0): a search that
    // repeats a stored route failure of the same bot (cooldown running, start and exact target each within 1 yd, its direct
    // attempt ended far from spell distance) would pay the direct attempt, the node map lock and getNodes only to be
    // skipped by that cooldown in getRoute. Shadow (1) only counts the match and, below, whether the direct attempt then
    // succeeded after all (early_wrong); active (2) answers with the cooldown's empty route right here. Off: no lookup.
    bool earlySkipMatch = false;
    if (sPlayerbotAIConfig.perfRouteFailEarlySkip && sPlayerbotAIConfig.perfRouteFailCooldownSeconds)
    {
        Player* const earlyBot = dynamic_cast<Player*>(unit);
        float storedGap = -1.0f;
        if (earlyBot && !earlyBot->GetTransport() && ai::stall_guard::RouteCooldowns().EarlySkip(
                ai::stall_guard::RouteCooldownStore::Key(earlyBot->GetGUIDLow(), endPos.getMapId(), endPos.getX(), endPos.getY()),
                uint32(time(nullptr)),
                ai::stall_guard::MakeRouteFailOrigin(startPos.getMapId(), startPos.getX(), startPos.getY(), startPos.getZ(),
                    endPos.getX(), endPos.getY(), endPos.getZ(), -1.0f),
                sPlayerbotAIConfig.spellDistance + ai::stall_guard::EarlySkipGapMargin, storedGap))
        {
            earlySkipMatch = true;
            ai::stall_guard::routeEarlySkips.fetch_add(1, std::memory_order_relaxed);
            if (sPlayerbotAIConfig.perfRouteFailEarlySkip >= 2)
            {
                ai::stall_guard::routeCooldownSkips.fetch_add(1, std::memory_order_relaxed);   // skips= keeps every skip
                if (outDetail)
                {
                    outDetail->cooldownSkip = true;
                    outDetail->earlySkip = true;
                    outDetail->directGap = storedGap;
                }
                return movePath;
            }
        }
    }

    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RouteTimeTrace): phase times of this build; on every return they go into
    // the [RouteTime] counters and the caller's detail. Off: routeTimes stays null, nothing is timed. After the early
    // skip above: a search answered there builds nothing and is no build in builds= / ms= / ge*.
    RouteTimeScope routeTimeScope(sPlayerbotAIConfig.perfRouteTimeTrace, outDetail);
    ai::route_time::RouteTimes* const routeTimes = routeTimeScope.Times();
    // PATH-02 diag: the level band of the unit the route is built for ([RouteTime] lv0..lv40).
    if (routeTimes && unit)
        routeTimes->band = ai::route_time::LevelBand(unit->GetLevel());

    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.RoutePrecheck): the end point pre-check of this build (RoutePrecheckPolicy.h).
    // The direct check runs here, the target and start checks in getRoute. Level 4 leaves the direct attempt out when no
    // polygon lies within spell distance of the target (it cannot reach it); getRoute runs it late if its pair loop has to
    // run. Below level 4 the direct check is only counted. Off: precheck stays null, nothing is checked.
    PrecheckScope precheckScope(sPlayerbotAIConfig.perfRoutePrecheck, startPos, endPos, outDetail);
    route_precheck::BuildContext* const precheck = precheckScope.Build();
    if (precheck)
    {
        precheck->direct = PrecheckDirect(dynamic_cast<Player*>(unit), startPos, endPos);
        route_precheck::Global().Count(route_precheck::Kind::Direct, precheck->direct, route_precheck::GapClass::Na);
        precheck->directDeferred = route_precheck::Skips(precheck->level, route_precheck::Kind::Direct, precheck->direct);
    }

    std::uint64_t const directStartUs = routeTimes ? ai::bot_update::NowUs() : 0;
    if (precheck && precheck->directDeferred)
        beginPath = { startPos };
    else
        beginPath = endPos.getPathFromPath({ startPos }, unit, 40);
    if (routeTimes)
    {
        routeTimes->Add(ai::route_time::Phase::Direct, ai::bot_update::SinceUs(directStartUs));
        routeTimes->directSteps = routeTimes->steps;
    }

    if (endPos.isPathTo(beginPath,sPlayerbotAIConfig.spellDistance)) //If we can get within spell distance a longer route won't help.
    {
        if (precheck && precheck->direct == route_precheck::Result::NoPoly)   // twow-repo#592: called impossible
            route_precheck::Global().Wrong(route_precheck::Kind::Direct);
        if (earlySkipMatch)   // twow-repo#592: a direct path the early skip would have lost (shadow)
            ai::stall_guard::routeEarlyWrong.fetch_add(1, std::memory_order_relaxed);
        if (routeTimes)
            routeTimes->directOk = routeTimes->found = true;
        return TravelPath(beginPath);
    }

    // twow-repo#575 (PATH-01 #1): how far the direct navmesh attempt got (-1 = no path at all).
    if (outDetail)
        outDetail->directGap = beginPath.empty() ? -1.0f : beginPath.back().distance(endPos);
    // twow-repo#592: the direct attempt's class for the target check counters ([RoutePrecheck] end_nopoly=).
    if (precheck)
        precheck->gap = route_precheck::GapClassOf(!precheck->directDeferred, beginPath.size(),
            beginPath.empty() ? -1.0f : beginPath.back().distance(endPos));

    //[[Node pathfinding system]]
                //We try to find nodes near the bot and near the end position that have a route between them.
                //Then bot has to move towards/along the route.
    // twow-repo#541 (CLI-541 tail analysis, 11.10.2026): the empty-route return below left this shared lock held -
    // one leaked reader per bot without a route, and from the first one on every writer (removeNodes, manageNodes)
    // waited in vain. Upstream code, in our tree since the module import. RAII releases it on every return path; the
    // scope (getRoute .. cleanTempNodes) is the same as before.
    std::uint64_t const lockStartUs = routeTimes ? ai::bot_update::NowUs() : 0;   // twow-repo#592
    std::shared_lock<std::shared_timed_mutex> nodeMapLock(sTravelNodeMap.m_nMapMtx);
    if (routeTimes)
        routeTimes->Add(ai::route_time::Phase::Lock, ai::bot_update::SinceUs(lockStartUs));

    //Find the route of nodes starting at a node closest to the start position and ending at a node closest to the endposition.
    //Also returns longPath: The path from the start position to the first node in the route.
    TravelNodeRoute route = sTravelNodeMap.getRoute(startPos, endPos, beginPath, endPath, unit, outDetail);

    // twow-repo#592: the late direct attempt (level 4) reached spell distance after all - the answer it always gave.
    if (precheck && precheck->directLateOk)
    {
        if (routeTimes)
            routeTimes->directOk = routeTimes->found = true;
        return TravelPath(beginPath);
    }

    if (route.isEmpty())
    {
        route.cleanTempNodes();
        return movePath;
    }

    std::uint64_t const buildStartUs = routeTimes ? ai::bot_update::NowUs() : 0;   // twow-repo#592
    movePath = route.buildPath(beginPath, endPath);
    if (routeTimes)
        routeTimes->Add(ai::route_time::Phase::Build, ai::bot_update::SinceUs(buildStartUs));

    route.cleanTempNodes();

    if (routeTimes)
        routeTimes->found = !movePath.empty();
    return movePath;
}

bool TravelNodeMap::cropUselessNode(TravelNode* startNode)
{
    if (!startNode->isLinked() || startNode->isImportant())
        return false;

    std::vector<TravelNode*> ignore = { startNode };

    for (auto& node : getNodes(*startNode->getPosition(), 5000))
    {
        if (startNode == node)
            continue;

        if (node->getNodeMap(true).size() > node->getNodeMap(true, ignore).size())
            return false;
    }

    removeNode(startNode);

    return true;
}

TravelNode* TravelNodeMap::addZoneLinkNode(TravelNode* startNode)
{
    for (auto& path : *startNode->getPaths())
    {


        TravelNode* endNode = path.first;

        std::string zoneName = startNode->getPosition()->getAreaName(true, true);
        for (auto& pos : path.second.getPath())
        {
            std::string newZoneName = pos.getAreaName(true, true);
            if (zoneName != newZoneName)
            {
                if (!getNode(pos, NULL, 100.0f))
                {
                    std::string nodeName = zoneName + " to " + newZoneName;
                    return sTravelNodeMap.addNode(pos, nodeName, false, true);
                }
                zoneName = newZoneName;
            }

        }
    }

    return NULL;
}

TravelNode* TravelNodeMap::addRandomExtNode(TravelNode* startNode)
{
    std::unordered_map<TravelNode*, TravelNodePath> paths = *startNode->getPaths();

    if (paths.empty())
        return NULL;

    for (uint32 i = 0; i < 20; i++)
    {
        auto random_it = std::next(std::begin(paths), urand(0, paths.size() - 1));

        TravelNode* endNode = random_it->first;
        std::vector<WorldPosition> path = random_it->second.getPath();

        if (path.empty())
            continue;

        //Prefer to skip complete links
        if (endNode->hasLinkTo(startNode) && startNode->hasLinkTo(endNode) && !urand(0, 20))
            continue;

        //Prefer to skip no links
        if (!startNode->hasLinkTo(endNode) && !urand(0, 20))
            continue;

        WorldPosition point = path[urand(0, path.size() - 1)];

        if (!getNode(point, NULL, 100.0f))
            return sTravelNodeMap.addNode(point, startNode->getName(), false, true);
    }

    return NULL;
}

void TravelNodeMap::manageNodes(Unit* bot, bool mapFull)
{
    bool rePrint = false;

    if (!bot->IsInWorld())
        return;

    if (m_nMapMtx.try_lock())
    {

        TravelNode* startNode;
        TravelNode* newNode;

        for (auto startNode : m_nodes)
        {
            cropUselessNode(startNode);
        }

        //Pick random Node
        for (uint32 i = 0; i < (mapFull ? (uint32)20 : (uint32)1); i++)
        {
            std::vector<TravelNode*> rnodes = getNodes(WorldPosition(bot));

            if (!rnodes.empty())
            {
                uint32 j = urand(0, rnodes.size() - 1);

                startNode = rnodes[j];
                newNode = NULL;

                bool nodeDone = false;

                if (!nodeDone)
                    nodeDone = cropUselessNode(startNode);

                if (!nodeDone && !urand(0, 20))
                    newNode = addZoneLinkNode(startNode);

                if (!nodeDone && !newNode && !urand(0, 20))
                    newNode = addRandomExtNode(startNode);

                rePrint = nodeDone || rePrint || newNode;
            }

        }

        if (rePrint && (mapFull || !urand(0, 20)))
            printMap();

        m_nMapMtx.unlock();
    }

    sTravelNodeMap.m_nMapMtx.lock_shared();

    if (!rePrint && mapFull)
        printMap();

    m_nMapMtx.unlock_shared();
}

void TravelNodeMap::LoadMaps()
{
    sLog.outError("Trying to load all maps and tiles for node generation. Please ignore any maps that could not be loaded.");
    for (uint32 i = 0; i < sMapStore.GetNumRows(); ++i)
    {
        if (!sMapStore.LookupEntry(i))
            continue;

        uint32 mapId = sMapStore.LookupEntry(i)->MapID;
        if (mapId == 0 || mapId == 1 || mapId == 530 || mapId == 571)
        {
#ifndef MANGOSBOT_TWO
            MMAP::MMapFactory::createOrGetMMapManager()->loadAllMapTiles(sWorld.GetDataPath(), mapId);
#else
            MMAP::MMapFactory::createOrGetMMapManager()->loadAllMapTiles(sWorld.GetDataPath(), mapId, 0);
#endif
        }
        else
        {
            MMAP::MMapFactory::createOrGetMMapManager()->loadMapInstance(sWorld.GetDataPath(), mapId, 0);
        }
    }

#ifndef MANGOSBOT_TWO
    for (uint32 i = 0; i < sMapStore.GetNumRows(); ++i)
    {
        if (!sMapStore.LookupEntry(i))
            continue;

        uint32 mapId = sMapStore.LookupEntry(i)->MapID;

        for (const auto& entry : boost::filesystem::directory_iterator(sWorld.GetDataPath() + "mmaps"))
        {
            if (entry.path().extension() == ".mmtile")
            {
                auto filename = entry.path().filename();
                auto fileNameString = filename.c_str();
                // trying to avoid string copy
                uint32 fileMapId = (fileNameString[0] - '0') * 100 + (fileNameString[1] - '0') * 10 + (fileNameString[2] - '0');
                if (fileMapId != mapId)
                    continue;

                uint32 x = (fileNameString[3] - '0') * 10 + (fileNameString[4] - '0');
                uint32 y = (fileNameString[5] - '0') * 10 + (fileNameString[6] - '0');

                if (!MMAP::MMapFactory::createOrGetMMapManager()->IsMMapIsLoaded(mapId, x, y))
                    MMAP::MMapFactory::createOrGetMMapManager()->loadMap(sWorld.GetDataPath(), mapId, x, y);
            }
        }
    }
#endif
}

void TravelNodeMap::generateNpcNodes()
{
    std::unordered_map<uint32, GuidPosition> bossMap;

    for (auto& creaturePair : WorldPosition().getCreaturesNear())
    {
        GuidPosition guidP(creaturePair);
        CreatureInfo const* cInfo = sObjectMgr.GetCreatureTemplate(guidP.GetEntry());

        if (!cInfo)
            continue;

        uint32 flagMask = UNIT_NPC_FLAG_INNKEEPER | UNIT_NPC_FLAG_FLIGHTMASTER | UNIT_NPC_FLAG_SPIRITHEALER | UNIT_NPC_FLAG_SPIRITGUIDE;

        if (cInfo->NpcFlags & flagMask)
        {
            std::string nodeName = guidP.getAreaName(false);

            if (cInfo->NpcFlags & UNIT_NPC_FLAG_INNKEEPER)
                nodeName += " innkeeper";
            else if (cInfo->NpcFlags & UNIT_NPC_FLAG_FLIGHTMASTER)
                nodeName += " flightMaster";
            else if (cInfo->NpcFlags & UNIT_NPC_FLAG_SPIRITHEALER)
                nodeName += " spirithealer";
            else if (cInfo->NpcFlags & UNIT_NPC_FLAG_SPIRITGUIDE)
                nodeName += " spiritguide";

            TravelNode* node = sTravelNodeMap.addNode(guidP, nodeName, true, true);
        }
        else if (cInfo->Rank == 3)
        {
            std::string nodeName = cInfo->name;

            sTravelNodeMap.addNode(guidP, nodeName, true, true);
        }
        else if (cInfo->Rank == 1 && !guidP.isOverworld())
        {
            if (bossMap.find(cInfo->Entry) == bossMap.end())
                bossMap[cInfo->Entry] = guidP;
            else if (bossMap[cInfo->Entry])
                bossMap[cInfo->Entry] = GuidPosition();
        }
    }

    for (auto boss : bossMap)
    {
        GuidPosition guidP = boss.second;

        if (!guidP)
            continue;

        CreatureInfo const* cInfo = sObjectMgr.GetCreatureTemplate(guidP.GetEntry());

        if (!cInfo)
            continue;

        std::string nodeName = cInfo->name;

        sTravelNodeMap.addNode(guidP, nodeName, true, true);
    }
}

void TravelNodeMap::generateStartNodes()
{
    std::map<uint8, std::string> startNames;
    startNames[RACE_HUMAN] = "Human";
    startNames[RACE_ORC] = "Orc and Troll";
    startNames[RACE_DWARF] = "Dwarf and Gnome";
    startNames[RACE_NIGHTELF] = "Night Elf";
    startNames[RACE_UNDEAD] = "Undead";
    startNames[RACE_TAUREN] = "Tauren";
    startNames[RACE_GNOME] = "Dwarf and Gnome";
    startNames[RACE_TROLL] = "Orc and Troll";
    startNames[RACE_GOBLIN] = "Goblin";
    startNames[RACE_HIGH_ELF] = "High Elf";
#ifndef MANGOSBOT_ZERO
    startNames[RACE_BLOODELF] = "Blood elf";
    startNames[RACE_DRAENEI] = "Draenei";
#endif

    for (uint32 i = 0; i < MAX_RACES; i++)
    {
        for (uint32 j = 0; j < MAX_CLASSES; j++)
        {
            PlayerInfo const* info = sObjectMgr.GetPlayerInfo(i, j);

            if (!info)
                continue;

             WorldPosition pos(info->mapId, info->positionX, info->positionY, info->positionZ, info->orientation);

            std::string nodeName = startNames[i] + " start";

            sTravelNodeMap.addNode(pos, nodeName, true, true);

            break;
        }
    }
}

void TravelNodeMap::generateAreaTriggerNodes()
{
    //Entrance nodes

    for (uint32 i = 0; i < sAreaTriggerStore.GetNumRows(); i++)
    {
        AreaTriggerEntry const* atEntry = sAreaTriggerStore.LookupEntry(i);
        if (!atEntry)
            continue;

        AreaTrigger const* at = sObjectMgr.GetAreaTrigger(i);
        if (!at)
            continue;

        WorldPosition inPos = WorldPosition(atEntry->mapid, atEntry->x, atEntry->y, atEntry->z - 4.0f, 0);

        WorldPosition outPos = WorldPosition(at->target_mapId, at->target_X, at->target_Y, at->target_Z, at->target_Orientation);

        std::string nodeName;

        if (!outPos.isOverworld())
            nodeName = outPos.getAreaName(false) + " entrance";
        else if (!inPos.isOverworld())
            nodeName = inPos.getAreaName(false) + " exit";
        else
            nodeName = inPos.getAreaName(false) + " portal";

        sTravelNodeMap.addNode(inPos, nodeName, true, true);
    }

    //Exit nodes

    for (uint32 i = 0; i < sAreaTriggerStore.GetNumRows(); i++)
    {
        AreaTriggerEntry const* atEntry = sAreaTriggerStore.LookupEntry(i);
        if (!atEntry)
            continue;

        AreaTrigger const* at = sObjectMgr.GetAreaTrigger(i);
        if (!at)
            continue;

        WorldPosition inPos = WorldPosition(atEntry->mapid, atEntry->x, atEntry->y, atEntry->z - 4.0f, 0);

        WorldPosition outPos = WorldPosition(at->target_mapId, at->target_X, at->target_Y, at->target_Z, at->target_Orientation);

        std::string nodeName;

        if (!outPos.isOverworld())
            nodeName = outPos.getAreaName(false) + " entrance";
        else if (!inPos.isOverworld())
            nodeName = inPos.getAreaName(false) + " exit";
        else
            nodeName = inPos.getAreaName(false) + " portal";

        TravelNode* outNode = sTravelNodeMap.addNode(outPos, nodeName, true, true); //Exit side, portal exit.

        TravelNode* inNode = sTravelNodeMap.getNode(inPos, nullptr, 5.0f); //Entry side, portal center.

        //Portal link from area trigger to area trigger destination.
        if (outNode && inNode)
        {
            TravelNodePath travelPath(0.1f, 3.0f, (uint8)TravelNodePathType::areaTrigger, i, true);
            travelPath.setPath({ *inNode->getPosition(), *outNode->getPosition() });
            inNode->setPathTo(outNode, travelPath);
        }
    }
}

void TravelNodeMap::generatePortalNodes()
{
    //Static portals.
    for (auto goData : WorldPosition().getGameObjectsNear(0, 0))
    {
        GuidPosition go(goData);

        auto data = sGOStorage.LookupEntry<GameObjectInfo>(go.GetEntry());

        if (!data)
            continue;

        if (data->type != GAMEOBJECT_TYPE_SPELLCASTER)
            continue;

        const SpellEntry* pSpellInfo = sServerFacade.LookupSpellInfo(data->spellcaster.spellId);

        if(pSpellInfo->EffectTriggerSpell[0])
            pSpellInfo = sServerFacade.LookupSpellInfo(pSpellInfo->EffectTriggerSpell[0]);

        if (pSpellInfo->Effect[0] != SPELL_EFFECT_TELEPORT_UNITS && pSpellInfo->Effect[1] != SPELL_EFFECT_TELEPORT_UNITS && pSpellInfo->Effect[2] != SPELL_EFFECT_TELEPORT_UNITS)
            continue;

        SpellTargetPosition const* pos = sSpellMgr.GetSpellTargetPosition(pSpellInfo->Id);

        if (!pos)
            continue;

        WorldPosition inPos(go);
        WorldPosition outPos(pos);

        TravelNode* inNode = sTravelNodeMap.addNode(inPos, data->name, true, true);
        TravelNode* outNode = sTravelNodeMap.addNode(outPos, data->name, true, true);

        TravelNodePath travelPath(0.1f, 3.0f, (uint8)TravelNodePathType::staticPortal, go.GetEntry(), true);
        travelPath.setPath({ *inNode->getPosition(), *outNode->getPosition() });
        inNode->setPathTo(outNode, travelPath); 
    }

    //Portal spell destinations.
    for (uint32 i = 0; i < GetSpellStore()->GetMaxEntry(); ++i)
    {
        const SpellEntry* pSpellInfo = GetSpellStore()->LookupEntry<SpellEntry>(i);

        if (!pSpellInfo)
            continue;

        if (pSpellInfo->EffectTriggerSpell[0])
            pSpellInfo = sServerFacade.LookupSpellInfo(pSpellInfo->EffectTriggerSpell[0]);

        if (!pSpellInfo)
            continue;

        if (pSpellInfo->Effect[0] != SPELL_EFFECT_TELEPORT_UNITS && pSpellInfo->Effect[1] != SPELL_EFFECT_TELEPORT_UNITS && pSpellInfo->Effect[2] != SPELL_EFFECT_TELEPORT_UNITS)
            continue;

        SpellTargetPosition const* pos = sSpellMgr.GetSpellTargetPosition(pSpellInfo->Id);

        if (!pos)
            continue;

        WorldPosition outPos(pos);

        if (outPos.isOverworld() && outPos.currentHeight() > 0.5f && outPos.currentHeight() < 50.0f)
        {
            sLog.outError("%s adjusting height down from %f", pSpellInfo->SpellName[0].c_str(), outPos.currentHeight());
            outPos.setZ(outPos.getZ() - outPos.currentHeight() + 0.5f);
        }

        TravelNode* destNode = sTravelNodeMap.addNode(outPos, pSpellInfo->SpellName[0], true, true);
    }
}

void TravelNodeMap::makeDockNode(TravelNode* node, WorldPosition pos, std::string dockName, uint32 transportEntry)
{
    pos.loadMapAndVMap(0);
    WorldPosition exitPos = pos;

    if (exitPos.ClosestCorrectPoint(20.0f, 1.0f, 0))
    {
        TravelNode* exitNode = getNode(exitPos, nullptr, 1.0f);

        if (!exitNode) //Only add paths if we are adding a new node or 
        {
            exitNode = sTravelNodeMap.addNode(exitPos, node->getName() + dockName, true, false);

            //The path is part of the transport. pathObject used to be hardcoded to 0,
            //which left the dock hop unable to say which vehicle it meant: UseTransport
            //was then called with entry 0 and fell into getTransports(0), scanning every
            //gameobject spawn on the map instead of resolving the one vehicle. The Deeprun
            //Tram fails exactly there - the bot reaches the platform fine and only the last
            //step cannot decide which of the six cars to board.
            TravelNodePath travelPath(exitPos.distance(pos), 0.1f, (uint8)TravelNodePathType::transport, transportEntry, true);
            travelPath.setComplete(true);
            travelPath.setPath({ exitPos, pos });
            exitNode->setPathTo(node, travelPath, true);
            travelPath.setPath({ pos, exitPos });
            node->setPathTo(exitNode, travelPath, true);
            node->setLinked(true);
        }
    }
}

void TravelNodeMap::generateTransportNodes()
{
    for (uint32 entry : sGOStorage.Ids(1, 200001))
    {        
        auto data = sGOStorage.LookupEntry<GameObjectInfo>(entry);

        if (data && (data->type == GAMEOBJECT_TYPE_TRANSPORT || data->type == GAMEOBJECT_TYPE_MO_TRANSPORT))
        {
            if (data->displayId == 808) //Remove plunger
                continue;

            TransportAnimation const* animation = sTransportMgr.GetTransportAnimInfo(entry);

            uint32 pathId = data->moTransport.taxiPathId;
            float moveSpeed = data->moTransport.moveSpeed;
            if (pathId >= sTaxiPathNodesByPath.size())
                continue;

            TaxiPathNodeList const& path = sTaxiPathNodesByPath[pathId];

            std::vector<WorldPosition> ppath;
            TravelNode* prevNode = nullptr;

            //Elevators/Trams
            if (path.empty())
            {
                if (animation)
                {
                    TransportPathContainer aPath = animation->Path;
                    float timeStart;

                    for (auto& transport : WorldPosition().getGameObjectsNear(0, entry))
                    {
                        GuidPosition guidP(transport);
                        prevNode = nullptr;
                        WorldPosition basePos(guidP);
                        WorldPosition lPos = WorldPosition();

                        for (auto& p : aPath)
                        {
#ifndef MANGOSBOT_TWO
                            float dx = cos(basePos.getO()) * p.second->X - sin(basePos.getO()) * p.second->Y;
                            float dy = sin(basePos.getO()) * p.second->X + cos(basePos.getO()) * p.second->Y;
#else
                            float dx = -1 * p.second->X;
                            float dy = -1 * p.second->Y;
#endif

                            WorldPosition pos = WorldPosition(basePos.getMapId(), basePos.getX() + dx, basePos.getY() + dy, basePos.getZ() + p.second->Z, basePos.getO());

                            if (prevNode)
                            {
                                ppath.push_back(pos);
                            }

                            if (pos.distance(lPos) == 0)
                            {
                                TravelNode* node = sTravelNodeMap.addNode(pos, data->name, true, true, true, entry);

                                WorldPosition exitPos = pos;

                                if (data->displayId == 3831) //Subway
                                    exitPos.setZ(exitPos.getZ() - 10.0f);
                                if (data->displayId == 807) //Vator
                                    exitPos.setZ(exitPos.getZ() - 1.25f);
                                if (data->displayId == 455) //Undervator
                                    exitPos.setZ(exitPos.getZ() - 0.46f);

                                makeDockNode(node, exitPos, "entry", entry);

                                if (!prevNode)
                                {
                                    ppath.push_back(pos);
                                    timeStart = p.second->TimeSeg;
                                }
                                else
                                {
                                    float totalTime = (p.second->TimeSeg - timeStart) / 1000.0f;

                                    TravelNodePath travelPath(0.1f, totalTime, (uint8)TravelNodePathType::transport, entry, true);
                                    prevNode->setPathTo(node, travelPath);
                                    ppath.clear();
                                    ppath.push_back(pos);
                                    timeStart = p.second->TimeSeg;
                                }

                                prevNode = node;
                            }

                            lPos = pos;
                        }

                        if (prevNode)
                        {
                            for (auto& p : aPath)
                            {
#ifndef MANGOSBOT_TWO
                                float dx = cos(basePos.getO()) * p.second->X - sin(basePos.getO()) * p.second->Y;
                                float dy = sin(basePos.getO()) * p.second->X + cos(basePos.getO()) * p.second->Y;
#else
                                float dx = -1 * p.second->X;
                                float dy = -1 * p.second->Y;
#endif
                                WorldPosition pos = WorldPosition(basePos.getMapId(), basePos.getX() + dx, basePos.getY() + dy, basePos.getZ() + p.second->Z, basePos.getO());

                                ppath.push_back(pos);

                                if (pos.distance(lPos) == 0)
                                {
                                    TravelNode* node = sTravelNodeMap.addNode(pos, data->name, true, true, true, entry);

                                    WorldPosition exitPos = pos;

                                    if (data->displayId == 3831) //Subway
                                        exitPos.setZ(exitPos.getZ() - 10.0f);
                                    if (data->displayId == 807) //Vator
                                        exitPos.setZ(exitPos.getZ() - 1.24f);
                                    if (data->displayId == 455) //Undervator
                                        exitPos.setZ(exitPos.getZ() - 0.46f);

                                    makeDockNode(node, exitPos, "entry", entry);

                                    if (node != prevNode) {
                                        if (p.second->TimeSeg < timeStart)
                                            timeStart = 0;

                                        float totalTime = (p.second->TimeSeg - timeStart) / 1000.0f;

                                        TravelNodePath travelPath(0.1f, totalTime, (uint8)TravelNodePathType::transport, entry, true);
                                        travelPath.setPath(ppath);
                                        prevNode->setPathTo(node, travelPath);
                                        ppath.clear();
                                        ppath.push_back(pos);
                                        timeStart = p.second->TimeSeg;
                                    }
                                }

                                lPos = pos;
                            }
                        }

                        ppath.clear();
                    }
                }
            }
            else //Boats/Zepelins
            {
                //Loop over the path and connect stop locations.
                for (auto& p : path)
                {
                    WorldPosition pos = WorldPosition(p->mapid, p->x, p->y, p->z, 0);

                    if (prevNode)
                    {
                        ppath.push_back(pos);
                    }

                    if (p->delay > 0)
                    {
                        TravelNode* node = sTravelNodeMap.addNode(pos, data->name, true, true, true, entry);

                        WorldPosition exitPos = pos;

                        if (data->displayId == 3015)  //Boat
                            exitPos.setZ(exitPos.getZ() + 6.0f);
                        else if (data->displayId == 3031) //Zepelin
                            exitPos.setZ(exitPos.getZ() - 17.0f);
                        else if (data->displayId == 7087) //Moonspray
                            exitPos.setZ(exitPos.getZ() + 4.88f);

                        makeDockNode(node, exitPos, "dock", entry);

                        if (!prevNode)
                        {
                            ppath.push_back(pos);
                        }
                        else
                        {
                            TravelNodePath travelPath(0.1f, 0.0, (uint8)TravelNodePathType::transport, entry, true);
                            travelPath.setPathAndCost(ppath, moveSpeed);
                            prevNode->setPathTo(node, travelPath);
                            ppath.clear();
                            ppath.push_back(pos);
                        }

                        prevNode = node;
                    }
                }

                if (prevNode)
                {
                    //Continue from start until first stop and connect to end.
                    for (auto& p : path)
                    {
                        WorldPosition pos = WorldPosition(p->mapid, p->x, p->y, p->z, 0);

                        //if (data->displayId == 3015)
                        //    pos.setZ(pos.getZ() + 6.0f);
                        //else if (data->displayId == 3031)
                        //    pos.setZ(pos.getZ() - 17.0f);

                        ppath.push_back(pos);

                        if (p->delay > 0)
                        {
                            TravelNode* node = sTravelNodeMap.getNode(pos, NULL, 5.0f);

                            if (node != prevNode) {
                                TravelNodePath travelPath(0.1f, 0.0, (uint8)TravelNodePathType::transport, entry, true);
                                travelPath.setPathAndCost(ppath, moveSpeed);

                                prevNode->setPathTo(node, travelPath);
                            }
                        }
                    }
                }
                ppath.clear();
            }
        }
    }
}

void TravelNodeMap::generateZoneMeanNodes()
{
    //Zone means   
    for (auto& [entry, dests] :sTravelMgr.GetExploreLocs())
    {
        std::vector<WorldPosition*> points;
        for (auto& dest : dests)
        {
            for (auto p : dest->GetPoints())
                if (!p->isUnderWater())
                    points.push_back(p);

            if (points.empty())
                points = dest->GetPoints();
        }

        WorldPosition  pos = WorldPosition(points, WP_MEAN_CENTROID);

        TravelNode* node = sTravelNodeMap.addNode(pos, pos.getAreaName(), true, true, false);
    }
}

void TravelNodeMap::addManualNodes()
{
    TravelNode* node;
    node = sTravelNodeMap.addNode(WorldPosition(0, -10416.45f, -3832.53f, -36.92f), "c1-Sunken Temple", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(0, -10408.70f, -3834.29f, -44.69f), "c2-Sunken Temple", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(0, -10325.23f, -3865.86f, -44.45f), "c3-Sunken Temple", true, false);
    //otherNode = sTravelNodeMap.addNode(WorldPosition(0, -10319.19f, -3868.16f, -40.90f), "c4-Sunken temple", true, false);

    node = sTravelNodeMap.addNode(WorldPosition(0, -11367.45f, 1617.10f, 71.22f), "c1-Deadmine exit", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(0, -11367.12f, 1610.48f, 76.63f), "c2-Deadmine exit", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(0, -11381.49f, 1584.11f, 82.10f), "c3-Deadmine exit", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(0, -11379.64f, 1578.79f, 87.84f), "c4-Deadmine exit", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(0, -11340.23f, 1571.61f, 94.44f), "c5-Deadmine exit", true, false);

    node = sTravelNodeMap.addNode(WorldPosition(1, -3034.70f, 144.04f, 70.87f), "c-Tauren start", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(1, -1424.04f, 2945.01f, 134.54f), "c-Maraudon", true, false);

    node = sTravelNodeMap.addNode(WorldPosition(1, 4158.01f, 877.60f, -20.68f), "c1-Blackfathom Deeps", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(1, 4156.60f, 909.89f, -20.97f), "c2-Blackfathom Deeps", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(1, 4157.46f, 916.44f, -17.40f), "c3-Blackfathom Deeps", true, false);

    node = sTravelNodeMap.addNode(WorldPosition(1, -3626.39f, 917.37f, 150.13f), "c1-Dire Maul", true, false);
    TravelNode* otherNode;
    otherNode = sTravelNodeMap.addNode(WorldPosition(1, -3628.08f, 919.55f, 137.84f), "c2-Dire Maul", true, false);
    node->setPathTo(otherNode);

    node = sTravelNodeMap.addNode(WorldPosition(1, -588.53f, -2037.69f, 57.60f), "c1-Wailing Caverns", true, false);

    node = sTravelNodeMap.addNode(WorldPosition(1, 7016.75f, -2153.84f, 595.09f), "c1-Timbermaw Hold", true, false);

#ifndef MANGOSBOT_ZERO
    node = sTravelNodeMap.addNode(WorldPosition(530, 571.10f, 6938.97f, -16.81f), "c1-Coilfang", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(530, 571.10f, 6938.97f, -15.20f), "c2-Coilfang", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(530, 651.07f, 6865.37f, -82.34f), "c3-Coilfang", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(530, 607.17f, 6908.68f, -49.20f), "c4-Coilfang", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(530, 574.68f, 6942.93f, -37.72f), "c5-Coilfang", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(530, 723.74f, 6865.78f, -74.10f), "c6-Coilfang", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(530, 731.57f, 6866.01f, -70.47f), "c7-Coilfang", true, false);
#endif

#ifdef MANGOSBOT_TWO
    //Teleport doodah
    node = sTravelNodeMap.addNode(WorldPosition(0, -7502.20f, -1152.98f, 269.55f), "c1-Blackrock Mountain", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(0, -7591.31f, -1114.44f, 249.91f), "c2-Blackrock Mountain", true, false);

    node = sTravelNodeMap.addNode(WorldPosition(609, 2390.02f, -5640.91f, 377.09f), "c1-Ebon Hold", true, false);
    otherNode = sTravelNodeMap.addNode(WorldPosition(609, 2383.65f, -5645.20f, 420.77f), "c2-Ebon Hold", true, false);

    TravelNodePath travelPath(0.1f, 3.0f, (uint8)TravelNodePathType::areaTrigger, 0, true);
    travelPath.setPath({*node->getPosition(), *otherNode->getPosition()});
    node->setPathTo(otherNode, travelPath);
    travelPath.setPath({*otherNode->getPosition(), *node->getPosition()});
    otherNode->setPathTo(node, travelPath);

    //Scourge gryphons.
    //These use HandleSpellClick
    node = sTravelNodeMap.addNode(WorldPosition(609, 2325.03f, -5659.60f, 382.24f), "c3-Ebon Hold", true, false, false, 29488);
    otherNode = sTravelNodeMap.addNode(WorldPosition(609, 2409.09f, -5722.37f, 154.00f), "c3-Scarlet Enclave", true, false, false, 29501);

    travelPath = TravelNodePath(0.1f, 3.0f, (uint8)TravelNodePathType::flightPath, 29488, true);
    travelPath.setPath({*node->getPosition(), *otherNode->getPosition()});
    node->setPathTo(otherNode, travelPath);
    travelPath = TravelNodePath(0.1f, 3.0f, (uint8)TravelNodePathType::flightPath, 29501, true);
    travelPath.setPath({*otherNode->getPosition(), *node->getPosition()});
    otherNode->setPathTo(node, travelPath);

    node = sTravelNodeMap.addNode(WorldPosition(609, 2348.58f, -5695.35f, 382.24f), "c4-Ebon Hold", true, false, false, 29488);
    otherNode = sTravelNodeMap.addNode(WorldPosition(609, 2402.86f, -5727.03f, 154.00f), "c4-Scarlet Enclave", true, false, false, 29501);

    travelPath = TravelNodePath(0.1f, 3.0f, (uint8)TravelNodePathType::flightPath, 29488, true);
    travelPath.setPath({*node->getPosition(), *otherNode->getPosition()});
    node->setPathTo(otherNode, travelPath);
    travelPath = TravelNodePath(0.1f, 3.0f, (uint8)TravelNodePathType::flightPath, 29501, true);
    travelPath.setPath({*otherNode->getPosition(), *node->getPosition()});
    otherNode->setPathTo(node, travelPath);

    node = sTravelNodeMap.addNode(WorldPosition(609, 2528.22f, -5580.44f, 162.02f), "c1-The Noxious Pass", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(609, 2538.35f, -5573.05f, 162.46f), "c2-The Noxious Pass", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(609, 2546.61f, -5563.89f, 162.88f), "c3-The Noxious Pass", true, false);
    node = sTravelNodeMap.addNode(WorldPosition(609, 2563.52f, -5547.79f, 163.27f), "c4-The Noxious Pass", true, false);
#endif
}

void TravelNodeMap::generateNodes()
{
    sLog.outString("-Generating Start nodes");
    generateStartNodes();
    sLog.outString("-Generating npc nodes");
    generateNpcNodes();
    sLog.outString("-Generating area trigger nodes");
    generateAreaTriggerNodes();
    sLog.outString("-Generating transport nodes");
    generateTransportNodes();
    sLog.outString("-Generating zone mean nodes");
    generateZoneMeanNodes();
    sLog.outString("-Generating static portal nodes");
    generatePortalNodes();
    sLog.outString("-Adding manually defined nodes");
    addManualNodes();
}

void TravelNodeMap::generateWalkPathMap(uint32 mapId, BarGoLink* bar)
{
    for (auto& startNode : sTravelNodeMap.getNodes(WorldPosition(mapId, 1, 1)))
    {
        if (bar)
        {
            m_nMapMtx.lock();
            bar->step();
            m_nMapMtx.unlock();
        }

        if (startNode->isLinked())
            continue;
        
        for (auto& endNode : sTravelNodeMap.getNodes(*startNode->getPosition(), 2000.0f))
        {
            if (endNode->isTransport() && endNode->isLinked())
                continue;

            if (startNode == endNode)
                continue;

            if (startNode->hasCompletePathTo(endNode))
                continue;

            if (startNode->getMapId() != endNode->getMapId())
                continue;

            startNode->buildPath(endNode, nullptr, false);
        }

        startNode->setLinked(true);
    }
}

void TravelNodeMap::generateWalkPaths()
{
    //Pathfinder
    std::vector<WorldPosition> ppath;

    std::map<uint32, bool> nodeMaps;

    uint32 nodes = 0;

    for (auto& startNode : sTravelNodeMap.getNodes())
    {
        nodes++;
        nodeMaps[startNode->getMapId()] = true;
    }

    BarGoLink bar(nodes);

    std::vector<std::future<void>> calculations;

    for (auto& map : nodeMaps)
    {
        uint32 mapId = map.first;
        calculations.push_back(std::async([this,mapId, &bar] { generateWalkPathMap(mapId, &bar); }));
    }

    for (uint32 i = 0; i < calculations.size(); i++)
    {
        calculations[i].wait();
    }

    sLog.outString(">> Generated paths for " SIZEFMTD " nodes.", sTravelNodeMap.getNodes().size());
}

void TravelNodeMap::generateHelperNodes(uint32 mapId, BarGoLink* bar)
{
    std::vector<TravelNode*> startNodes = getNodes(WorldPosition(mapId, 1, 1));

    std::vector<std::pair<WorldPosition, std::string>> places_to_reach;

    //Find all places we might want to reach.
    for (auto& node : startNodes)
    {
        if (node->isTransport())
            continue;

        if (node->getAreaTriggerId())
            continue;

        if (node->getRouteSize() > 1000)
            continue;

        places_to_reach.push_back(make_pair(GuidPosition(0, *node->getPosition()), node->getName()));
    }

    if (places_to_reach.empty() || startNodes.empty())
        return;

    for (auto& pos : places_to_reach)
    {
        std::vector<TravelNode*> startNodes = getNodes(WorldPosition(mapId, 1, 1));
        //Find closest 5 nodes.
        std::partial_sort(startNodes.begin(), startNodes.begin() + std::min(int(startNodes.size()), 5), startNodes.end(), [pos](TravelNode* i, TravelNode* j) {return i->fDist(pos.first) < j->fDist(pos.first); });

        bool found = false;

        for (uint8 i = 0; i < std::min(int(startNodes.size()), 5); i++)
        {
            TravelNode* node = startNodes[i];

            if (node->isTransport())
                continue;

            if (node->getAreaTriggerId())
                continue;

            if (node->getPosition()->canPathTo(pos.first, nullptr))
                continue;

            TravelNode* otherNode = getNode(pos.first, nullptr, 1.0f);

            if (otherNode && node->hasLinkTo(otherNode))
                continue;

            for (auto& path : *node->getPaths())
            {
                WorldPosition prevPoint;
                for (auto& ppoint : path.second.getPath())
                {
                    if (prevPoint && ppoint.sqDistance2d(prevPoint) < 100.0f)
                        continue;

                    prevPoint = ppoint;

                    if (!ppoint.canPathTo(pos.first, nullptr))
                        continue;

                    std::string name = node->getName() + " to " + pos.second;
                    sTravelNodeMap.addNode(ppoint, name, false, true);
                    found = true;

                    break;
                }

                if (found)
                    break;
            }

            if (found)
            {
                sTravelNodeMap.generateWalkPathMap(mapId, nullptr);
                break;
            }
        }

        if (!found) {
            std::string name = pos.second;
            sTravelNodeMap.addNode(pos.first, name, false, true);
        }

        m_nMapMtx.lock();
        bar->step();
        m_nMapMtx.unlock();
    }

    for (auto& node : startNodes)
    {
        if (!node->isTransport())
            node->setLinked(false);
    }

    sTravelNodeMap.generateWalkPathMap(mapId, nullptr);
}

void TravelNodeMap::generateHelperNodes()
{
    //Pathfinder
    std::vector<WorldPosition> ppath;

    std::map<uint32, bool> nodeMaps;

    uint32 old = sTravelNodeMap.getNodes().size();

    {
        BarGoLink bar(old);

        for (auto& startNode : sTravelNodeMap.getNodes())
        {
            bar.step();
            nodeMaps[startNode->getMapId()] = true;
        }
    }


    if (sTravelNodeMap.getNodes().size() > old)
    {
        sLog.outString("-Calculating walkable paths for %d new nodes.", uint32(sTravelNodeMap.getNodes().size() - old));
        generateWalkPaths();
    }

    uint32 places_to_reach = 0;

    for (auto& map : nodeMaps)
    {
        std::vector<TravelNode*> startNodes = getNodes(WorldPosition(map.first, 1, 1));
        //Find all places we might want to reach.
        for (auto& node : startNodes)
        {
            if (node->isTransport())
                continue;

            if (node->getAreaTriggerId())
                continue;

            if (node->getRouteSize() > 1000)
                continue;

            places_to_reach++;
        }
    }

    sLog.outString("-Finding new nodes to reach %d nodes that can currently not be properly reached.", places_to_reach);

    BarGoLink bar(places_to_reach);

    std::vector<std::future<void>> calculations;

    for (auto& map : nodeMaps)
    {
        uint32 mapId = map.first;
        calculations.push_back(std::async([this, mapId, &bar] { generateHelperNodes(mapId, &bar); }));
    }

    for (uint32 i = 0; i < calculations.size(); i++)
    {
        calculations[i].wait();
    }

    sLog.outString(">> Generated " SIZEFMTD " helpdernodes.", sTravelNodeMap.getNodes().size()-old);
}

void TravelNodeMap::generateTaxiPaths()
{
    for (uint32 i = 0; i < sTaxiPathStore.GetNumRows(); ++i)
    {
        TaxiPathEntry const* taxiPath = sTaxiPathStore.LookupEntry(i);

        if (!taxiPath)
            continue;

        TaxiNodesEntry const* startTaxiNode = sTaxiNodesStore.LookupEntry(taxiPath->from);

        if (!startTaxiNode)
            continue;

        TaxiNodesEntry const* endTaxiNode = sTaxiNodesStore.LookupEntry(taxiPath->to);

        if (!endTaxiNode)
            continue;

        TaxiPathNodeList const& nodes = sTaxiPathNodesByPath[taxiPath->ID];

        if (nodes.empty())
            continue;

        WorldPosition startPos(startTaxiNode->map_id, startTaxiNode->x, startTaxiNode->y, startTaxiNode->z);
        WorldPosition endPos(endTaxiNode->map_id, endTaxiNode->x, endTaxiNode->y, endTaxiNode->z);

        TravelNode* startNode = sTravelNodeMap.getNode(startPos, nullptr, 15.0f);
        TravelNode* endNode = sTravelNodeMap.getNode(endPos, nullptr, 15.0f);

        if (!startNode || !endNode)
            continue;

        std::vector<WorldPosition> ppath;

        if (startNode->fDist(WorldPosition(nodes.front()->mapid, nodes.front()->x, nodes.front()->y, nodes.front()->z, 0.0)) > 0.1f)
            ppath.push_back(*startNode->getPosition());

        for (auto& n : nodes)
            ppath.push_back(WorldPosition(n->mapid, n->x, n->y, n->z, 0.0));

        if (endNode->fDist(ppath.back()) > 0.1f)
            ppath.push_back(*endNode->getPosition());

        float totalTime = startPos.getPathLength(ppath) / (450 * 8.0f);

        TravelNodePath travelPath(0.1f, totalTime, (uint8)TravelNodePathType::flightPath, i, true);
        travelPath.setPath(ppath);

        startNode->setPathTo(endNode, travelPath);
    }
}

void TravelNodeMap::removeLowNodes()
{
    std::vector<TravelNode*> goodNodes;
    std::vector<TravelNode*> remNodes;
    for (auto& node : sTravelNodeMap.getNodes())
    {
        if (!node->getPosition()->isOverworld())
            continue;

        if (std::find(goodNodes.begin(), goodNodes.end(), node) != goodNodes.end())
            continue;

        if (std::find(remNodes.begin(), remNodes.end(), node) != remNodes.end())
            continue;

        std::vector<TravelNode*> nodes = node->getNodeMap(true);

        if (nodes.size() < 5)
            remNodes.insert(remNodes.end(), nodes.begin(), nodes.end());
        else
            goodNodes.insert(goodNodes.end(), nodes.begin(), nodes.end());
    }

    for (auto& node : remNodes)
        sTravelNodeMap.removeNode(node);

    sLog.outString("-Removed %d nodes had below 5 connections to other nodes.", (uint32)remNodes.size());
}

void TravelNodeMap::removeUselessPathMap(uint32 mapId)
{
    //Clean up node links
    for (auto& startNode : sTravelNodeMap.getNodes(WorldPosition(mapId, 1, 1)))
    {
        for (auto& path : *startNode->getPaths())
            if (path.second.getComplete() && startNode->hasLinkTo(path.first))
                MANGOS_ASSERT(true);
    }
    uint32 it = 0, rem = 0;
    while (true)
    {
        uint32 rem = 0;
        //Clean up node links
        for (auto& startNode : sTravelNodeMap.getNodes(WorldPosition(mapId, 1, 1)))
        {
            if (startNode->cropUselessLinks())
                rem++;
        }

        for (auto& startNode : sTravelNodeMap.getNodes(WorldPosition(mapId, 1, 1)))
        {
            startNode->clearRoutes();
        }

        if (!rem)
            break;

        hasToSave = true;

        it++;

        sLog.outDetail("MapId %d Iteration %d, removed %d", mapId, it, rem);
    }
}

void TravelNodeMap::removeUselessPaths()
{
    //Pathfinder
    std::vector<WorldPosition> ppath;

    std::map<uint32, bool> nodeMaps;

    for (auto& startNode : sTravelNodeMap.getNodes())
    {
        nodeMaps[startNode->getMapId()] = true;
    }

    std::vector<std::future<void>> calculations;

    BarGoLink bar(nodeMaps.size());
    for (auto& map : nodeMaps)
    {
        uint32 mapId = map.first;
        calculations.push_back(std::async([this, mapId] { removeUselessPathMap(mapId); }));
        bar.step();
    }

    BarGoLink bar2(calculations.size());
    for (uint32 i = 0; i < calculations.size(); i++)
    {
        calculations[i].wait();
        bar2.step();
    }
}

void TravelNodeMap::calculatePathCosts()
{   
    BarGoLink bar(sTravelNodeMap.getNodes().size());

    std::vector<std::future<void>> calculations;

    for (auto& startNode : sTravelNodeMap.getNodes())
    {
        bar.step();

        for (auto& path : *startNode->getLinks())
        {
            TravelNodePath* nodePath = path.second;

            if (path.second->getPathType() != TravelNodePathType::walk)
                continue;

            if (nodePath->getCalculated())
                continue;

            calculations.push_back(std::async([nodePath] {nodePath->calculateCost(); }));
        }
    }

    BarGoLink bar2(calculations.size());
    for (uint32 i = 0; i < calculations.size(); i++)
    {
        bar2.step();
        calculations[i].wait();
    }

    sLog.outString(">> Calculated cost for " SIZEFMTD " paths.", calculations.size());

    if (calculations.size()) //Repeat until we have all paths calculated.
        calculatePathCosts();
}

void TravelNodeMap::generatePaths(bool helpers)
{
    sTravelMgr.SetMobAvoidArea();

    sLog.outString("-Calculating walkable paths");
    generateWalkPaths();

    if (helpers)
    {
        sLog.outString("-Generating helper nodes");
        generateHelperNodes();
    }

    sLog.outString("-Removing useless nodes");
    removeLowNodes();
    sLog.outString("-Removing useless paths");
    removeUselessPaths();

    printMap();

    sLog.outString("-Calculating path costs");
    calculatePathCosts();
    sLog.outString("-Generating taxi paths");
    generateTaxiPaths();
}

// twow-repo#592 (PATH-02): may unitless node generation run? The cheap switches first; only when they pass, the
// navmesh tiles of maps 0/1 against the .mmtile files on disk (MMMXXYY.mmtile; LoadMaps itself loads nothing on this
// core, the tiles come from Terrain.Preload.Continents), one "[PathGen] tiles" line.
char const* TravelNodeMap::unitlessGenSkipCause()
{
    char const* cause = ai::path_unitless_bot::GenerateSkipCause(sPlayerbotAIConfig.perfPathGenUnitless,
        sWorld.getConfig(CONFIG_BOOL_PATHFINDER_UNITLESS), sWorld.getConfig(CONFIG_BOOL_TERRAIN_PRELOAD_CONTINENTS));
    if (cause)
        return cause;

    bool complete = true;
    std::ostringstream out;
    for (uint32 mapId : { 0u, 1u })
    {
        uint32 loaded = 0;
        if (dtNavMesh const* mesh = MMAP::MMapFactory::createOrGetMMapManager()->GetNavMesh(mapId))
        {
            for (int32 i = 0; i < mesh->getMaxTiles(); ++i)
            {
                dtMeshTile const* tile = mesh->getTile(i);
                if (tile && tile->header)
                    ++loaded;
            }
        }

        uint32 files = 0;
        boost::system::error_code ec;
        for (boost::filesystem::directory_iterator it(sWorld.GetDataPath() + "mmaps", ec), end; !ec && it != end; it.increment(ec))
        {
            std::string const name = it->path().filename().string();
            if (it->path().extension() != ".mmtile" || name.size() < 3 ||
                name[0] < '0' || name[0] > '9' || name[1] < '0' || name[1] > '9' || name[2] < '0' || name[2] > '9')
                continue;
            if (uint32((name[0] - '0') * 100 + (name[1] - '0') * 10 + (name[2] - '0')) == mapId)
                ++files;
        }

        out << " map" << mapId << "=" << loaded << "/" << files;
        complete = complete && ai::path_unitless_bot::TilesComplete(loaded, files);
    }
    sLog.outString("[PathGen] tiles%s complete=%u", out.str().c_str(), uint32(complete));

    return complete ? nullptr : ai::path_unitless_bot::TilesIncompleteCause;
}

// twow-repo#592 (PATH-02): generateNodes (full generation) only adds unlinked nodes, and generateWalkPathMap builds node
// paths without a bot (TravelNode::buildPath -> getPathFromPath(..., nullptr), the unitless PathFinder) from every
// unlinked node to each neighbour that passes the tests below - the same tests, in the same order, as there. Nothing
// else in generatePaths(false) pathfinds: path costs, pruning and taxi paths work on the stored points, and
// SetMobAvoidAreaMap only constructs the PathFinder (setArea is a stub). Startup only, normally no unlinked node.
bool TravelNodeMap::generationNeedsUnitlessPaths()
{
    if (hasToFullGen)
        return true;

    for (auto& startNode : m_nodes)
    {
        if (startNode->isLinked())
            continue;

        for (auto& endNode : getNodes(*startNode->getPosition(), 2000.0f))
        {
            if (endNode->isTransport() && endNode->isLinked())
                continue;

            if (startNode == endNode)
                continue;

            if (startNode->hasCompletePathTo(endNode))
                continue;

            if (startNode->getMapId() != endNode->getMapId())
                continue;

            return true;
        }
    }

    return false;
}

void TravelNodeMap::generateAll()
{
    // twow-repo#592 (PATH-02, AiPlayerbot.Perf.PathGenUnitless): a generation that builds node paths needs unitless
    // pathfinding (the generator's paths have no bot); before #592 such a start crashed in the first unitless
    // calculate(). Only for it the gate decides: closed, the generation is skipped as a whole - no LoadMaps, no
    // generateNodes/generatePaths, nothing to save; the graph is used as loaded and the runtime treats it as generated
    // (hasToGen off). A start that needs no node path (only uncalculated links, or unlinked nodes without a neighbour to
    // build to) runs exactly as before, with either switch value and without [PathGen] lines. Map offsets, transfers and
    // coverage run as before.
    bool unitlessGen = false;
    if ((hasToGen || hasToFullGen) && generationNeedsUnitlessPaths())
    {
        if (char const* cause = unitlessGenSkipCause())
        {
            sLog.outString("[PathGen] skipped reason=generator n=%u cause=%s full=%u", genRequests, cause, uint32(hasToFullGen));
            hasToGen = false;
            hasToFullGen = false;
        }
        else
            unitlessGen = true;
    }

    if (hasToGen || hasToFullGen)
        LoadMaps();

    if (hasToFullGen)
        generateNodes();

    sLog.outString("-Calculating mapoffset");
    calcMapOffset();

    sLog.outString("-Generating maptransfers");
    sTravelMgr.LoadMapTransfers();

    if (hasToGen || hasToFullGen)
    {
        setGeneratorRunning(true);   // twow-repo#592: see isGeneratorRunning()
        generatePaths(false);
        setGeneratorRunning(false);
        hasToGen = false;
        hasToFullGen = false;
        hasToSave = true;

        if (unitlessGen)  // twow-repo#592: only after a generation through the open gate
        {
            size_t links = 0;
            for (auto& node : m_nodes)
                links += node->getLinks()->size();
            sLog.outString("[PathGen] done nodes=" SIZEFMTD " links=" SIZEFMTD, m_nodes.size(), links);
        }
    }

    sLog.outString("-Calculating coverage"); //This prevents crashes when bots from multiple maps try to calculate this on the fly.
    for (auto& node : getNodes())
        node->hasRouteTo(node);
}

void TravelNodeMap::printMap()
{
    if (!sPlayerbotAIConfig.hasLog("travelNodes.csv") && !sPlayerbotAIConfig.hasLog("travelPaths.csv"))
        return;

    printf("\r [Qgis] \r\x3D");
    fflush(stdout);

    sPlayerbotAIConfig.openLog("travelNodes.csv", "w");
    sPlayerbotAIConfig.openLog("travelPaths.csv", "w");

    std::vector<TravelNode*> anodes = getNodes();

    uint32 nr = 0;

    for (auto& node : anodes)
    {
        node->print(hasToSave);
    }
}

void TravelNodeMap::printNodeStore()
{
    std::string nodeStore = "TravelNodeStore.h";

    if (!sPlayerbotAIConfig.hasLog(nodeStore))
        return;

    printf("\r [Map] \r\x3D");
    fflush(stdout);

    sPlayerbotAIConfig.openLog(nodeStore, "w");

    std::unordered_map<TravelNode*, uint32> saveNodes;

    std::vector<TravelNode*> anodes = getNodes();

    sPlayerbotAIConfig.log(nodeStore, "#pragma once");
    sPlayerbotAIConfig.log(nodeStore, "#include \"TravelMgr.h\"");
    sPlayerbotAIConfig.log(nodeStore, "namespace ai");
    sPlayerbotAIConfig.log(nodeStore, "    {");
    sPlayerbotAIConfig.log(nodeStore, "    class TravelNodeStore");
    sPlayerbotAIConfig.log(nodeStore, "    {");
    sPlayerbotAIConfig.log(nodeStore, "    public:");
    sPlayerbotAIConfig.log(nodeStore, "    static void loadNodes()");
    sPlayerbotAIConfig.log(nodeStore, "    {");
    sPlayerbotAIConfig.logf(nodeStore, "        TravelNode** nodes = new TravelNode*[%d];", (int)anodes.size());

    for (uint32 i = 0; i < anodes.size(); i++)
    {
        TravelNode* node = anodes[i];

        std::ostringstream out;

        std::string name = node->getName();
        name.erase(remove(name.begin(), name.end(), '\"'), name.end());

        //        struct addNode {uint32 node; WorldPosition point; std::string name; bool isPortal; bool isTransport; uint32 transportId; };
        out << std::fixed << std::setprecision(2) << "        addNodes.push_back(addNode{" << i << ",";
        out << "WorldPosition(" << node->getMapId() << ", " << node->getX() << "f, " << node->getY() << "f, " << node->getZ() << "f, " << node->getO() << "f),";
        out << "\"" << name << "\"";
        if (node->isTransport())
            out << "," << (node->isTransport() ? "true" : "false") << "," << node->getTransportId();
        out << "});";

        /*
                out << std::fixed << std::setprecision(2) << "        nodes[" << i << "] = sTravelNodeMap.addNode(&WorldPosition(" << node->getMapId() << "," << node->getX() << "f," << node->getY() << "f," << node->getZ() << "f,"<< node->getO() <<"f), \""
                    << name << "\", " << (node->isImportant() ? "true" : "false") << ", true";
                if (node->isTransport())
                    out << "," << (node->isTransport() ? "true" : "false") << "," << node->getTransportId();

                out << ");";
                */
        sPlayerbotAIConfig.log(nodeStore, out.str().c_str());

        saveNodes.insert(std::make_pair(node, i));
    }

    for (uint32 i = 0; i < anodes.size(); i++)
    {
        TravelNode* node = anodes[i];

        for (auto& Link : *node->getLinks())
        {
            std::ostringstream out;

            //        struct linkNode { uint32 node1; uint32 node2; float distance; float extraCost; bool isPortal; bool isTransport; uint32 maxLevelMob; uint32 maxLevelAlliance; uint32 maxLevelHorde; float swimDistance; };

            out << std::fixed << std::setprecision(2) << "        linkNodes3.push_back(linkNode3{" << i << "," << saveNodes.find(Link.first)->second << ",";
            out << Link.second->print() << "});";

            //out << std::fixed << std::setprecision(1) << "        nodes[" << i << "]->setPathTo(nodes[" << saveNodes.find(Link.first)->second << "],TravelNodePath(";
            //out << Link.second->print() << "), true);";
            sPlayerbotAIConfig.log(nodeStore, out.str().c_str());
        }
    }

    sPlayerbotAIConfig.log(nodeStore, "	}");
    sPlayerbotAIConfig.log(nodeStore, "};");
    sPlayerbotAIConfig.log(nodeStore, "}");

    printf("\r [Done] \r\x3D");
    fflush(stdout);
}

void TravelNodeMap::saveNodeStore(bool force)
{
    if (!hasToSave && !force)
        return;

    hasToSave = false;

    WorldDatabase.BeginTransaction();

    WorldDatabase.PExecute("DELETE FROM ai_playerbot_travelnode");
    WorldDatabase.PExecute("DELETE FROM ai_playerbot_travelnode_link");
    WorldDatabase.PExecute("DELETE FROM ai_playerbot_travelnode_path");

    WorldDatabase.CommitTransaction();

    std::unordered_map<TravelNode*, uint32> saveNodes;
    std::vector<TravelNode*> anodes = sTravelNodeMap.getNodes();

    std::sort(anodes.begin(), anodes.end(), [](TravelNode* i, TravelNode* j) {return i->getName() + std::to_string(i->getMapId()) + std::to_string(i->getX()) < j->getName() + std::to_string(j->getMapId()) + std::to_string(j->getX()); });

    WorldDatabase.BeginTransaction();

    BarGoLink bar(anodes.size());
    for (uint32 i = 0; i < anodes.size(); i++)
    {
        TravelNode* node = anodes[i];

        std::string name = node->getName();
        name.erase(remove(name.begin(), name.end(), '\''), name.end());

        WorldDatabase.PExecute("INSERT INTO `ai_playerbot_travelnode` (`id`, `name`, `map_id`, `x`, `y`, `z`, `linked`) VALUES ('%u', '%s', '%d', '%f', '%f', '%f', '%d')"
            , i, name.c_str(), node->getMapId(), node->getX(), node->getY(), node->getZ(), (node->isLinked() ? 1 : 0));

        saveNodes.insert(std::make_pair(node, i));

        bar.step();
    }

    WorldDatabase.CommitTransaction();

    sLog.outString(">> Saved " SIZEFMTD " travelNodes.", anodes.size());

    {
        uint32 paths = 0, points = 0;
        BarGoLink bar(anodes.size());

        WorldDatabase.BeginTransaction();

        for (uint32 i = 0; i < anodes.size(); i++)
        {
            TravelNode* node = anodes[i];

            std::vector<std::pair<TravelNode*, TravelNodePath*>> links;

            for (auto& link : *node->getLinks())
                links.push_back(std::make_pair(link.first, link.second));

            std::sort(links.begin(), links.end(), [](std::pair<TravelNode*, TravelNodePath*> i, std::pair<TravelNode*, TravelNodePath*> j) {return i.first->getName() + std::to_string(i.first->getMapId()) + std::to_string(i.first->getX()) < j.first->getName() + std::to_string(j.first->getMapId()) + std::to_string(j.first->getX()); });

            for (auto& link : links)
            {
                TravelNodePath* path = link.second;

                WorldDatabase.PExecute("INSERT INTO `ai_playerbot_travelnode_link` (`node_id`, `to_node_id`,`type`,`object`,`distance`,`swim_distance`, `extra_cost`,`calculated`, `max_creature_0`,`max_creature_1`,`max_creature_2`) VALUES ('%d','%d', '%d', '%lu', '%f', '%f', '%f', '%d', '%d', '%d', '%d')"
                    , i
                    , saveNodes.find(link.first)->second
                    , uint8(path->getPathType())
                    , path->getPathObject()
                    , path->getDistance()
                    , path->getSwimDistance()
                    , path->getExtraCost()
                    , (path->getCalculated() ? 1 : 0)
                    , path->getMaxLevelCreature()[0]
                    , path->getMaxLevelCreature()[1]
                    , path->getMaxLevelCreature()[2]);

                paths++;

                std::vector<WorldPosition> ppath = path->getPath();

                for (uint32 j = 0; j < ppath.size(); j++)
                {
                    WorldPosition point = ppath[j];
                    WorldDatabase.PExecute("INSERT INTO `ai_playerbot_travelnode_path` (`node_id`, `to_node_id`, `nr`, `map_id`, `x`, `y`, `z`) VALUES ('%d', '%d', '%d','%d', '%f', '%f', '%f')"
                        , i
                        , saveNodes.find(link.first)->second
                        , j
                        , point.getMapId()
                        , point.getX()
                        , point.getY()
                        , point.getZ());

                    points++;
                }
            }

            bar.step();
        }

        WorldDatabase.CommitTransaction();

        sLog.outString(">> Saved %d travelNode Paths, %d points.", paths,points);
    }
}

void TravelNodeMap::loadNodeStore()
{    
    std::string query = "SELECT id, name, map_id, x, y, z, linked FROM ai_playerbot_travelnode";

    std::unordered_map<uint32, TravelNode*> saveNodes;   

    {
        auto result = WorldDatabase.PQuery("%s", query.c_str());

        if (result)
        {
            BarGoLink bar(result->GetRowCount());
            do
            {
                Field* fields = result->Fetch();
                bar.step();

                TravelNode* node = addNode(WorldPosition(fields[2].GetUInt32(), fields[3].GetFloat(), fields[4].GetFloat(), fields[5].GetFloat()), fields[1].GetCppString(), true);

                if (fields[6].GetBool())
                    node->setLinked(true);
                else
                {
                    hasToGen = true;
                    ++genRequests;  // twow-repo#592: [PathGen] n=
                }

                saveNodes.insert(std::make_pair(fields[0].GetUInt32(), node));

            } while (result->NextRow());

            sLog.outString(">> Loaded " SIZEFMTD " travelNodes.", saveNodes.size());
        }
        else
        {
            hasToFullGen = true;
            sLog.outString();
            sLog.outErrorDb(">> Error loading travelNodes.");
            return;
        }
    }

    {
        //                     0        1          2    3      4         5              6          7          8               9             10 
        std::string query = "SELECT node_id, to_node_id,type,object,distance,swim_distance, extra_cost,calculated, max_creature_0,max_creature_1,max_creature_2 FROM ai_playerbot_travelnode_link";

        auto result = WorldDatabase.PQuery("%s", query.c_str());

        if (result)
        {
            BarGoLink bar(result->GetRowCount());
            do
            {
                Field* fields = result->Fetch();
                bar.step();

                TravelNode* startNode = saveNodes.find(fields[0].GetUInt32())->second;
                TravelNode* endNode = saveNodes.find(fields[1].GetUInt32())->second;

                if (!startNode || !endNode)
                    continue;

                startNode->setPathTo(endNode, TravelNodePath(fields[4].GetFloat(), fields[6].GetFloat(), fields[2].GetUInt8(), fields[3].GetUInt64(), fields[7].GetBool(), { fields[8].GetUInt8(),fields[9].GetUInt8(),fields[10].GetUInt8() }, fields[5].GetFloat()), true);

                if (!fields[7].GetBool())
                {
                    hasToGen = true;
                    ++genRequests;  // twow-repo#592: [PathGen] n=
                }

            } while (result->NextRow());

            sLog.outString(">> Loaded " SIZEFMTD " travelNode paths.", result->GetRowCount());
        }
        else
        {
            sLog.outString();
            sLog.outErrorDb(">> Error loading travelNode links.");
        }
    }

    {
        //                     0        1           2   3      4   5  6
        std::string query = "SELECT node_id, to_node_id, nr, map_id, x, y, z FROM ai_playerbot_travelnode_path order by node_id, to_node_id, nr";

        auto result = WorldDatabase.PQuery("%s", query.c_str());

        if (result)
        {
            BarGoLink bar(result->GetRowCount());
            do
            {
                Field* fields = result->Fetch();
                bar.step();

                TravelNode* startNode = saveNodes.find(fields[0].GetUInt32())->second;
                TravelNode* endNode = saveNodes.find(fields[1].GetUInt32())->second;

                if (!startNode || !endNode || !startNode->hasPathTo(endNode))
                    continue;

                TravelNodePath* path = startNode->getPathTo(endNode);

                std::vector<WorldPosition> ppath = path->getPath();
                ppath.push_back(WorldPosition(fields[3].GetUInt32(), fields[4].GetFloat(), fields[5].GetFloat(), fields[6].GetFloat()));

                path->setPath(ppath);

                if (path->getCalculated())
                    path->setComplete(true);

            } while (result->NextRow());

            sLog.outString(">> Loaded " SIZEFMTD " travelNode paths points.", result->GetRowCount());
        }
        else
        {
            sLog.outString();
            sLog.outErrorDb(">> Error loading travelNode paths.");
        }

        //Hotfix inverses transport paths. No longer needed if using db data after (todo date when refreshing next nodes)

        for (auto& node : getNodes())
        {
            for (auto& [endNode, path] : *node->getPaths())
            {
                if (path.getPathType() != TravelNodePathType::transport)
                    continue;

                if (path.getPath().empty())
                    continue;

                if (path.getPath().front() == *node->getPosition() || path.getPath().back() == *endNode->getPosition())
                    continue;

                if (path.getPath().front() != *endNode->getPosition() || path.getPath().back() != *node->getPosition())
                    continue;
                
                std::vector<WorldPosition> newPath = path.getPath();
                std::reverse(newPath.begin(), newPath.end());
                path.setPath(newPath);
            }
        }

        //Hotfix taxipaths not starting at nodes. No longer needed if using db data after (todo date when refreshing next nodes)
        for (auto& node : getNodes())
        {
            for (auto& [endNode, path] : *node->getPaths())
            {
                if (path.getPathType() != TravelNodePathType::flightPath)
                    continue;

                if (path.getPath().empty())
                    continue;

                if (path.getPath().front() == *node->getPosition() || path.getPath().back() == *endNode->getPosition())
                    continue;

                std::vector<WorldPosition> oldPath = path.getPath();
                std::vector<WorldPosition> newPath;
                
                newPath.push_back(*node->getPosition());
                    
                newPath.insert(newPath.end(), oldPath.begin(), oldPath.end());

                newPath.push_back(*endNode->getPosition());
                
                path.setPath(newPath);
            }
        }
    }

    // twow-repo#592 (PATH-02): walk links whose path has no points. TravelNodeRoute::buildPath would recalculate such a
    // link (TravelNode::buildPath) under the shared node map lock - a write while other map threads read the graph, and
    // without a bot a crash path. Expected 0 (OB-30 dump: 0 of 5597); anything else must keep asynchronous or sliced
    // route stages off. One line at load. buildPath recalculates on !getComplete(), and the load above marks a walk link
    // complete only when it has points and calculated = 1: walk_links_incomplete also counts the ones with points but
    // calculated = 0 (a superset of the links without points) - the number the async gate rests on.
    uint32 walkLinks = 0, walkLinksWithoutPoints = 0, walkLinksIncomplete = 0;
    for (auto& node : getNodes())
    {
        for (auto& link : *node->getLinks())
        {
            if (link.second->getPathType() != TravelNodePathType::walk)
                continue;
            ++walkLinks;
            if (link.second->getPath().empty())
                ++walkLinksWithoutPoints;
            if (!link.second->getComplete())
                ++walkLinksIncomplete;
        }
    }
    sLog.outString("[TravelNodes] walk_links_without_points=%u walk_links=%u walk_links_incomplete=%u", walkLinksWithoutPoints, walkLinks,
        walkLinksIncomplete);
}

void TravelNodeMap::calcMapOffset()
{
    mapOffsets.push_back(std::make_pair(0, WorldPosition(0, 0, 0, 0, 0)));
    mapOffsets.push_back(std::make_pair(1, WorldPosition(1, -3680.0, 13670.0, 0, 0)));
    mapOffsets.push_back(std::make_pair(530, WorldPosition(530, 15000.0, -20000.0, 0, 0)));
    mapOffsets.push_back(std::make_pair(571, WorldPosition(571, 10000.0, 5000.0, 0, 0)));

    std::vector<uint32> mapIds;

    for (auto& node : m_nodes)
    {
        if (!node->getPosition()->isOverworld())
            if (std::find(mapIds.begin(), mapIds.end(), node->getMapId()) == mapIds.end())
                mapIds.push_back(node->getMapId());
    }

    std::sort(mapIds.begin(), mapIds.end());

    std::vector<WorldPosition> min, max;

    for (auto& mapId : mapIds)
    {
        bool doPush = true;
        for (auto& node : m_nodes)
        {
            if (node->getMapId() != mapId)
                continue;

            if (doPush)
            {
                min.push_back(*node->getPosition());
                max.push_back(*node->getPosition());
                doPush = false;
            }
            else
            {
                min.back().setX(std::min(min.back().getX(), node->getX()));
                min.back().setY(std::min(min.back().getY(), node->getY()));
                max.back().setX(std::max(max.back().getX(), node->getX()));
                max.back().setY(std::max(max.back().getY(), node->getY()));
            }
        }
    }

    WorldPosition curPos = WorldPosition(0, -13000, -13000, 0, 0);
    WorldPosition endPos = WorldPosition(0, 3000, -13000, 0, 0);

    uint32 i = 0;
    float maxY = 0;
    //+X -> -Y
    for (auto& mapId : mapIds)
    {
        mapOffsets.push_back(std::make_pair(mapId, WorldPosition(mapId, curPos.getX() - min[i].getX(), curPos.getY() - max[i].getY(), 0, 0)));

        maxY = std::max(maxY, (max[i].getY() - min[i].getY() + 500));
        curPos.setX(curPos.getX() + (max[i].getX() - min[i].getX() + 500));

        if (curPos.getX() > endPos.getX())
        {
            curPos.setY(curPos.getY() - maxY);
            curPos.setX(-13000);
        }
    }
}

#define PRINT_PATH(link, path)                                                                                                                                                                                                  \
    if (sPlayerbotAIConfig.hasLog("deadzone.csv"))                                                                                                                                                                              \
    {                                                                                                                                                                                                                           \
        std::ostringstream out;                                                                                                                                                                                                 \
        out << sPlayerbotAIConfig.GetTimestampStr() << "+00," << bot->GetName() << "," << type << "," << uid << "," << reason << "," << prevReason << "," << status << "," << startPos.print() << "," << endPos.print() << ","; \
        WorldPosition().printWKT(link, out, 1);                                                                                                                                                                                 \
        WorldPosition().printWKT(path, out, 1);                                                                                                                                                                                 \
        out << "type=0 points=" << route.size() << " reach=" << std::fixed << std::setprecision(1) << targetDist << " target=" << targetDist << " remain=" << endPos.distance(path.back()) << "," << path.back();               \
        sPlayerbotAIConfig.log("deadzone.csv", out.str().c_str());                                                                                                                                                              \
    }

TravelNodeMap::PathFindResult TravelNodeMap::testPathToLoop(const WorldPosition& startPos, const WorldPosition& endPos, const Unit* bot, uint64 uid, std::vector<WorldPosition> route, std::string type) const
{
    PathFindResult result = {PATHFIND_BLANK, {}};   
    std::vector<WorldPosition> link = {startPos, endPos};

    if (!bot)
        return result;

    std::string reason = "none", prevReason = "none";

    Player* player = (Player*)bot;
    if (GetBotAI(player))
    {
        if (!GetBotAI(player)->GetLastEvent().getSource().empty())
            reason = GetBotAI(player)->GetLastEvent().getSource();

        AiObjectContext* context = GetBotAI(player)->GetAiObjectContext();
        if (context)
        {
            LastMovement& lastMove = context->GetValue<LastMovement&>("last movement")->Get();
            if (!(!lastMove.moveEvent) && !lastMove.moveEvent.getSource().empty())
            {
                prevReason = lastMove.moveEvent.getSource();
            }
        }
    }

    

    if (uid == 0)
        uid = urand(0, UINT32_MAX) * urand(0, UINT32_MAX);

    float targetDist = startPos.distance(endPos);
    std::string status = "ok";

    if (!route.empty())
    {
        if (type == "route")
            status = "route";

        PRINT_PATH(link, route)

        result.type = PATHFIND_NORMAL;
        result.path = route;

        return result;
    }

    std::vector<WorldPosition> fullPath = startPos.getPathTo(endPos, bot);

    if (endPos.isPathTo(fullPath, 1.0f))
    {
        result.type = PATHFIND_NORMAL;
        result.path = fullPath;
        status = "ok";

        PRINT_PATH(link, fullPath)

        return result;
    }

    std::unique_ptr<PathFinder> pathfinder = std::make_unique<PathFinder>(bot);

    pathfinder->setAreaCost(NAV_AREA_WATER, 10.0f);
    pathfinder->setAreaCost(12, 5.0f);
    pathfinder->setAreaCost(13, 20.0f);

    PointsArray points;
    PathType pathType;
    WorldPosition currentPos = startPos;
    fullPath = {currentPos};

    for (uint8 i = 0; i < 40; i++)
    {
        pathfinder->calculate(currentPos.getVector3(), endPos.getVector3(), false);

        pathType = pathfinder->getPathType();
        points = pathfinder->getPath();

        std::vector<WorldPosition> subPath = currentPos.fromPointsArray(points);

        if (!(pathType & PathType::PATHFIND_INCOMPLETE) && !(pathType & PathType::PATHFIND_NORMAL))
            break;

        if (subPath.empty() || currentPos.distance(subPath.back()) < sPlayerbotAIConfig.targetPosRecalcDistance)
            break;

        fullPath.insert(fullPath.end(), std::next(subPath.begin(), 1), subPath.end());

        currentPos = subPath.back();

        if (endPos.isPathTo(subPath))
            break;
    }

    result.type = pathType;
    result.path = fullPath;

    if (fullPath.size() < 2) //No path at all. 
    {
        status = "no path";
        PRINT_PATH(link, fullPath)
        return result;
    }

    if (fullPath.size() == 2 && fullPath.front().distance(fullPath.back()) > 5.0f)
    {
        status = "no path jump";
        PRINT_PATH(link, fullPath)
        return result;
    }

    if (endPos.isPathTo(fullPath)) //We reached the end correctly but only after it failed before?
    {
        status = "ok on debug";
        PRINT_PATH(link, fullPath)
        return result;
    }

    float distRemaining = fullPath.back().distance(endPos);
    float distRatio = distRemaining / targetDist;

    if (distRatio > 0.9f)
        status = "stuck at start";
    else if (distRemaining < 5.0f)     // tune this — close in absolute terms
        status = "near miss 5y";
    else if (distRemaining < 10.0f) // tune this — close in absolute terms
        status = "near miss 10y";
    if (distRatio <= 0.1f)
        status = "near miss 10%";
    if (distRatio <= 0.2f)
        status = "near miss 20%";
    else
        status = "partial";
        
    PRINT_PATH(link, fullPath)

    return result;
}

WorldPosition TravelNodeMap::getMapOffset(uint32 mapId)
{
    for (auto& offset : mapOffsets)
    {
        if (offset.first == mapId)
            return offset.second;
    }

    return WorldPosition(mapId, 0, 0, 0, 0);
}
