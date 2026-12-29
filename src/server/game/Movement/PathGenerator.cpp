/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "PathGenerator.h"
#include "ClosedDoorShape.h"
#include "Config.h"
#include "Creature.h"
#include "DetourCommon.h"
#include "DetourNavMeshQuery.h"
#include "DisableMgr.h"
#include "G3DPosition.hpp"
#include "Log.h"
#include "MMapManager.h"
#include "Map.h"
#include "Metric.h"
#include "PhasingHandler.h"
#include "StringFormat.h"
#include "VMapFactory.h"
#include "VMapManager.h"
#include "Player.h"
#include "World.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <mutex>

namespace
{
    // The dtNavMeshQuery for a given {map,instance} is SHARED and NOT thread-safe
    // (MMapManager.cpp: "we have to use single dtNavMeshQuery for every instance,
    // since those are not thread safe"; MMapManager.h:68). In the Playerbot build
    // three contexts reach BuildPolyPath -> dtNavMeshQuery::findPath / moveAlongSurface
    // on the SAME query concurrently: the world thread (bot move_to via DrainIntents),
    // AiWorkerPool workers (bot State_Idle reachability via BotAI::tick) and MapUpdater
    // workers (creature pathing in Map::Update). With no synchronization they mutate
    // the query's node pools at once, corrupting dtNodePool's m_next[] into a cycle ->
    // dtNodePool::getNode spins forever -> 60s world-thread hang + 0xC0000005 AV ->
    // FreezeDetector crash (observed live 2026-06-27 at the Deadmines harbor;
    // docs/playerbot/DESIGN_ASYNC_PATHFINDING_20260620.md lists this exact race as a
    // known, unimplemented fix). Serialize the node-pool-mutating A* per map with a
    // striped lock keyed by the owner's map id: all pathfinds that can share a query
    // share a stripe (correct), and distinct maps that collide on a stripe only suffer
    // harmless extra serialization. findNearestPoly is read-only on the navmesh and is
    // intentionally left UNGUARDED so spatial probes don't contend. Striping avoids a
    // single global pathfinding bottleneck across all maps.
    constexpr std::size_t kNavExecLockStripes = 64;
    inline std::mutex& NavExecLock(uint32 mapId)
    {
        static std::array<std::mutex, kNavExecLockStripes> locks;
        return locks[mapId % kNavExecLockStripes];
    }

    // The nav lock this thread holds, if any. MapUpdater catches a hardware fault (SEH) in Map::Update and skips the tick; that unwind
    // does not run the destructor of a lock held below the fault (a null read inside the locked A* left the map's stripe held, the
    // next tick threw on the relock, and the world thread hung until the freeze detector fired). The guard records the lock so the
    // catch can release it (ReleaseNavLockAfterFault); a normal exit clears the record first, so the lock is never unlocked twice.
    thread_local std::mutex* t_navLockHeld = nullptr;

    class NavExecGuard
    {
    public:
        explicit NavExecGuard(std::mutex& m) : _m(m) { _m.lock(); t_navLockHeld = &_m; }
        ~NavExecGuard() { t_navLockHeld = nullptr; _m.unlock(); }
        NavExecGuard(NavExecGuard const&) = delete;
        NavExecGuard& operator=(NavExecGuard const&) = delete;
    private:
        std::mutex& _m;
    };

    // Passes only the polygons of the corridor a smoothed walk follows (and only those the base filter passes). The corridor array
    // and its length are read on every test, so the filter follows FixupCorridor as the walk eats into the corridor.
    class CorridorSurfaceFilter : public dtQueryFilter
    {
    public:
        CorridorSurfaceFilter(dtQueryFilter const& base, dtPolyRef const* polys, uint32 const& polyCount)
            : _base(base), _polys(polys), _polyCount(polyCount) { }

        bool passFilter(dtPolyRef ref, dtMeshTile const* tile, dtPoly const* poly) const override
        {
            if (!_base.passFilter(ref, tile, poly))
                return false;
            return std::find(_polys, _polys + _polyCount, ref) != _polys + _polyCount;
        }

        float getCost(float const* pa, float const* pb,
            dtPolyRef prevRef, dtMeshTile const* prevTile, dtPoly const* prevPoly,
            dtPolyRef curRef, dtMeshTile const* curTile, dtPoly const* curPoly,
            dtPolyRef nextRef, dtMeshTile const* nextTile, dtPoly const* nextPoly) const override
        {
            return _base.getCost(pa, pb, prevRef, prevTile, prevPoly, curRef, curTile, curPoly, nextRef, nextTile, nextPoly);
        }

    private:
        dtQueryFilter const& _base;
        dtPolyRef const* _polys;
        uint32 const& _polyCount;
    };
}

void ReleaseNavLockAfterFault()
{
    if (std::mutex* held = t_navLockHeld)
    {
        t_navLockHeld = nullptr;
        held->unlock();
    }
}

////////////////// PathGenerator //////////////////
PathGenerator::PathGenerator(WorldObject const* owner) :
    _polyLength(0), _type(PATHFIND_BLANK), _useStraightPath(false),
    _forceDestination(false), _pointPathLimit(DEFAULT_POINT_PATH_LENGTH), _polyPathLimit(DEFAULT_PATH_LENGTH),
    _maxPointPathLimit(DEFAULT_POINT_PATH_LENGTH), _useRaycast(false),
    _startPosition(PositionToVector3(owner->GetPosition())), _endPosition(G3D::Vector3::zero()), _source(owner), _navMesh(nullptr),
    _navMeshQuery(nullptr)
{
    memset(_pathPolyRefs, 0, sizeof(_pathPolyRefs));

    // A bot player's far travel legs need the long budget; creatures, pets and real players keep the default (see PathGenerator.h).
    if (Player const* player = _source->ToPlayer())
    {
        if (WorldSession const* session = player->GetSession(); session && session->IsBot())
        {
            _polyPathLimit = MAX_PATH_LENGTH;
            _maxPointPathLimit = MAX_POINT_PATH_LENGTH;
            _pointPathLimit = MAX_POINT_PATH_LENGTH;
        }
    }

    TC_LOG_DEBUG("maps.mmaps", "++ PathGenerator::PathGenerator for {}", _source->GetGUID().ToString());

    uint32 mapId = PhasingHandler::GetTerrainMapId(_source->GetPhaseShift(), _source->GetMapId(), _source->GetMap()->GetTerrain(), _startPosition.x, _startPosition.y);
    if (DisableMgr::IsPathfindingEnabled(_source->GetMapId()))
    {
        MMAP::MMapManager* mmap = MMAP::MMapManager::instance();
        _navMeshQuery = mmap->GetNavMeshQuery(mapId, _source->GetMapId(), _source->GetInstanceId());
        _navMesh = _navMeshQuery ? _navMeshQuery->getAttachedNavMesh() : mmap->GetNavMesh(mapId, _source->GetInstanceId());
    }

    CreateFilter();
}

PathGenerator::~PathGenerator()
{
    TC_LOG_DEBUG("maps.mmaps", "++ PathGenerator::~PathGenerator() for {}", _source->GetGUID().ToString());
}

PathGenerator::LiquidRouteCheck PathGenerator::_liquidRouteCheck = nullptr;
PathGenerator::ClosedDoorCheck PathGenerator::_closedDoorCheck = nullptr;
PathGenerator::WaterRouteAdjust PathGenerator::_waterRouteAdjust = nullptr;

// A source whose paths keep clear of closed doors (the ClosedDoorCheck says so): each leg of the route is tested against the
// map's closed doors; the corridor polygon under a door is left out and the route searched again. Without a route that misses
// every closed door, the target is unreachable for now: PATHFIND_NOPATH.
// A creature outside instances (Pathfinding.LowWallCheck) also keeps clear of low walls in the same way: see FindLowWallOnLeg.
bool PathGenerator::CalculatePath(float srcX, float srcY, float srcZ, float destX, float destY, float destZ, bool forceDest)
{
    _avoidedClosedDoor = false;
    _avoidedLowWall = false;
    _filter.ClearExcludedPolys();
    bool ok = CalculateLiquidAwarePath(srcX, srcY, srcZ, destX, destY, destZ, forceDest);
    if (!ok || forceDest || (_type & (PATHFIND_NOPATH | PATHFIND_NOT_USING_PATH)))
        return FinishPath(ok);
    ClosedDoorTest doorTest = _closedDoorCheck ? _closedDoorCheck(_source) : ClosedDoorTest::None;
    std::shared_ptr<std::vector<ClosedDoorShape> const> publishedDoors;
    if (doorTest == ClosedDoorTest::Published)
    {
        Map const* map = _source->GetMap();
        publishedDoors = map ? map->GetPublishedClosedDoors() : nullptr;
        if (!publishedDoors)
            doorTest = ClosedDoorTest::None;
    }
    bool const wallTest = TestsLowWalls();
    if (doorTest == ClosedDoorTest::None && !wallTest)
        return FinishPath(ok);

    // the first blocker on the route, a closed door before a low wall; each detour adds to the polygons left out
    auto findBlocker = [&](G3D::Vector3& at)
    {
        if (doorTest != ClosedDoorTest::None && FindClosedDoorOnPath(at, publishedDoors.get()))
        {
            _avoidedClosedDoor = true;
            return true;
        }
        if (wallTest && FindLowWallOnPath(at))
        {
            _avoidedLowWall = true;
            return true;
        }
        return false;
    };

    G3D::Vector3 hit;
    for (uint32 detour = 0; findBlocker(hit); ++detour)
    {
        dtPolyRef doorPoly = INVALID_POLYREF;
        if (detour < MAX_CLOSED_DOOR_DETOURS && _polyLength > 2)
        {
            float const point[VERTEX_SIZE] = { hit.y, hit.z - 1.0f, hit.x };   // back down to the path (FindClosedDoorOnPath)
            float distance = 0.0f;
            NavExecGuard navGuard(NavExecLock(_source->GetMapId()));
            doorPoly = GetPathPolyByPosition(_pathPolyRefs, _polyLength, point, &distance);
        }
        // the door stands on the source's or the target's own polygon, or the detours ran out: no route around it
        if (doorPoly == INVALID_POLYREF || doorPoly == _pathPolyRefs[0] || doorPoly == _pathPolyRefs[_polyLength - 1])
        {
            BuildShortcut();
            _type = PATHFIND_NOPATH;
            break;
        }
        _filter.ExcludePoly(doorPoly);
        Clear();   // a fresh search: BuildPolyPath would otherwise cut the new route out of the old corridor
        ok = CalculateLiquidAwarePath(srcX, srcY, srcZ, destX, destY, destZ, forceDest);
        if (!ok || (_type & PATHFIND_NOPATH))
            break;
    }
    _filter.ClearExcludedPolys();
    return FinishPath(ok);
}

// The last step of every CalculatePath: a route over water polygons goes to the module's WaterRouteAdjust (a bot swims under the
// surface the polygons lie on). Only a navmesh route: a straight or shortcut line is the caller's own choice of height.
bool PathGenerator::FinishPath(bool ok)
{
    if (!ok || !_waterRouteAdjust || (_type & (PATHFIND_NOPATH | PATHFIND_NOT_USING_PATH)) || _pathPoints.size() < 2 ||
        !CrossesWaterPolys())
        return ok;
    G3D::Vector3 const start = _pathPoints.front();
    G3D::Vector3 const end = _pathPoints.back();
    _waterRouteAdjust(_source, _pathPoints);
    if (_pathPoints.size() < 2)
        return ok;
    _pathPoints.front() = start;
    if (_pathPoints.back() != end)
        SetActualEndPosition(_pathPoints.back());
    return ok;
}

// Each leg is tested a yard above the path, the height the source walks through: the floor under the door frame is not the door.
bool PathGenerator::FindClosedDoorOnPath(G3D::Vector3& hit, std::vector<ClosedDoorShape> const* publishedDoors) const
{
    Map const* map = _source->GetMap();
    if (!map)
        return false;
    G3D::Vector3 const lift(0.0f, 0.0f, 1.0f);
    for (std::size_t i = 1; i < _pathPoints.size(); ++i)
        if (publishedDoors ? FindClosedDoorOnSegment(*publishedDoors, _source->GetPhaseShift(), _pathPoints[i - 1] + lift, _pathPoints[i] + lift, hit)
                           : map->FindClosedDoorOnSegment(_source->GetPhaseShift(), _pathPoints[i - 1] + lift, _pathPoints[i] + lift, hit))
            return true;
    return false;
}

// Pathfinding.LowWallCheck: the navmesh tiles players build carry walkableClimb 10 cells (2.67 yd, raised for the Aldrassil ramp)
// where stock TrinityCore uses 6 (1.6 yd), so their corridors step straight over fences and low walls that stand between 1.6 and
// 2.67 yd high (row 602: the Hillsbrad Fields fences). The walls are in the vmaps, so a creature's route is checked against them
// at run time and searched again round them, as for closed doors. Not in instances, not for players (bots) or flying creatures.
bool PathGenerator::TestsLowWalls() const
{
    if (!sWorld->getBoolConfig(CONFIG_PATHFINDING_LOW_WALL_CHECK))
        return false;
    Creature const* creature = _source->ToCreature();
    if (!creature || creature->CanFly())
        return false;
    Map const* map = _source->GetMap();
    return map && !map->Instanceable();
}

bool PathGenerator::FindLowWallOnPath(G3D::Vector3& hit) const
{
    for (std::size_t i = 1; i < _pathPoints.size(); ++i)
        if (FindLowWallOnLeg(_pathPoints[i - 1], _pathPoints[i], hit))
            return true;
    return false;
}

// A leg crosses a low wall when, at the same place along it:
//  - a ray half a yard above the leg meets a model from each end (the wall's two faces), at most 3 yd apart;
//  - the ground half a yard before and half a yard past the wall lies within 2 yd of the leg (a real floor on both sides);
//  - a ray a stock climb (1.6 yd) above the higher of those two floors still meets the model between them.
// So the wall rises more than a stock climb above the floor on both sides: a stair step (the far floor is the step's top),
// a slope, a hole in a ramp (no model at knee height) or a low curb (cleared at 1.6 yd) is not a wall.
// The hit is returned a yard above the near floor, the height CalculatePath takes back down to the corridor (as for doors).
// Cost per leg: one ray; three more and two height reads only where the first ray meets a model.
bool PathGenerator::FindLowWallOnLeg(G3D::Vector3 const& from, G3D::Vector3 const& to, G3D::Vector3& hit) const
{
    constexpr float KNEE_HEIGHT = 0.5f;
    constexpr float STOCK_CLIMB = 1.6f;   // stock walkableClimb: 6 cells * 0.2666 yd
    constexpr float MAX_WALL_THICKNESS = 3.0f;
    constexpr float FLOOR_PROBE_OFFSET = 0.5f;
    constexpr float MAX_FLOOR_OFF_LEG = 2.0f;

    G3D::Vector3 const delta = to - from;
    float const flatLength = std::sqrt(delta.x * delta.x + delta.y * delta.y);
    if (flatLength < 2.0f * FLOOR_PROBE_OFFSET)
        return false;

    Map* map = _source->GetMap();
    VMAP::VMapManager* vmgr = VMAP::VMapFactory::createOrGetVMapManager();
    PhaseShift const& phaseShift = _source->GetPhaseShift();
    uint32 const terrainMapId = PhasingHandler::GetTerrainMapId(phaseShift, map->GetId(), map->GetTerrain(), from.x, from.y);

    G3D::Vector3 nearFace, farFace;
    if (!vmgr->getObjectHitPos(terrainMapId, from.x, from.y, from.z + KNEE_HEIGHT, to.x, to.y, to.z + KNEE_HEIGHT,
        nearFace.x, nearFace.y, nearFace.z, 0.0f))
        return false;
    if (!vmgr->getObjectHitPos(terrainMapId, to.x, to.y, to.z + KNEE_HEIGHT, from.x, from.y, from.z + KNEE_HEIGHT,
        farFace.x, farFace.y, farFace.z, 0.0f))
        return false;

    // fractions along the leg (flat): the far face must lie past the near one, close enough for a wall
    G3D::Vector2 const dir(delta.x / flatLength, delta.y / flatLength);
    auto along = [&](G3D::Vector3 const& p) { return (p.x - from.x) * dir.x + (p.y - from.y) * dir.y; };
    float const nearAt = along(nearFace);
    float const farAt = along(farFace);
    if (farAt < nearAt || farAt - nearAt > MAX_WALL_THICKNESS)
        return false;

    auto legPoint = [&](float at)
    {
        float const t = std::clamp(at / flatLength, 0.0f, 1.0f);
        return from + delta * t;
    };
    auto floorAt = [&](float at, float& floor)
    {
        G3D::Vector3 const p = legPoint(at);
        floor = map->GetStaticHeight(phaseShift, p.x, p.y, p.z + 1.0f, true, MAX_FLOOR_OFF_LEG + 1.0f);
        return floor > INVALID_HEIGHT && std::fabs(floor - p.z) <= MAX_FLOOR_OFF_LEG;
    };
    // a route point can stand in the wall itself (the wall is then met at the leg's end or start): the floor there is used
    float const beforeAt = std::max(0.0f, nearAt - FLOOR_PROBE_OFFSET);
    float const pastAt = std::min(flatLength, farAt + FLOOR_PROBE_OFFSET);
    float nearFloor = 0.0f, farFloor = 0.0f;
    if (!floorAt(beforeAt, nearFloor) || !floorAt(pastAt, farFloor))
        return false;

    G3D::Vector3 const before = legPoint(beforeAt);
    G3D::Vector3 const past = legPoint(pastAt);
    float const overClimb = std::max(nearFloor, farFloor) + STOCK_CLIMB;
    float rx, ry, rz;
    if (!vmgr->getObjectHitPos(terrainMapId, before.x, before.y, overClimb, past.x, past.y, overClimb, rx, ry, rz, 0.0f))
        return false;

    hit = G3D::Vector3(nearFace.x, nearFace.y, nearFloor + 1.0f);
    return true;
}

// A source that keeps out of liquid (the LiquidRouteCheck says so): when the first route touches liquid, a land-only route is
// searched (water polygons excluded) and used when it exists and is dry; otherwise the first route is kept and IsWetRoute() says so.
// Each search after the first starts from a cleared corridor: BuildPolyPath cuts a route out of the previous corridor when both
// end polygons are on it, and that cut never asks the filter.
bool PathGenerator::CalculateLiquidAwarePath(float srcX, float srcY, float srcZ, float destX, float destY, float destZ, bool forceDest)
{
    _wetRoute = false;
    bool ok = CalculatePathImpl(srcX, srcY, srcZ, destX, destY, destZ, forceDest);
    if (!ok || (_type & PATHFIND_NOPATH) || _ignoreLiquidRouteCheck || !_liquidRouteCheck ||
        !_liquidRouteCheck(_source, _pathPoints, CrossesWaterPolys()))
        return ok;
    _avoidWater = true;
    Clear();
    bool const dry = CalculatePathImpl(srcX, srcY, srcZ, destX, destY, destZ, forceDest) && !(_type & PATHFIND_NOPATH)
        && !_liquidRouteCheck(_source, _pathPoints, CrossesWaterPolys());
    _avoidWater = false;
    if (dry)
        return true;
    Clear();
    ok = CalculatePathImpl(srcX, srcY, srcZ, destX, destY, destZ, forceDest);   // restore the first route
    _wetRoute = true;
    return ok;
}

// The start polygon is where the source stands: a source leaving the water must be able to start.
bool PathGenerator::CrossesWaterPolys() const
{
    if (!_navMesh)
        return false;
    for (uint32 i = 1; i < _polyLength; ++i)
    {
        unsigned short flags = 0;
        if (dtStatusSucceed(_navMesh->getPolyFlags(_pathPolyRefs[i], &flags)) && (flags & NAV_WATER))
            return true;
    }
    return false;
}

bool PathGenerator::CalculatePathImpl(float srcX, float srcY, float srcZ, float destX, float destY, float destZ, bool forceDest)
{
    if (!Trinity::IsValidMapCoord(destX, destY, destZ) || !Trinity::IsValidMapCoord(srcX, srcY, srcZ))
        return false;

    TC_METRIC_DETAILED_EVENT("mmap_events", "CalculatePath", "");

    G3D::Vector3 dest(destX, destY, destZ);
    SetEndPosition(dest);

    G3D::Vector3 start(srcX, srcY, srcZ);
    SetStartPosition(start);

    _forceDestination = forceDest;
    _pathTraversesOffMesh = false;  // recomputed per path by FindSmoothPath
    _diveRefusal.clear();
    _incompleteReason.clear();
    _swimNote.clear();

    TC_LOG_DEBUG("maps.mmaps", "++ PathGenerator::CalculatePath() for {}", _source->GetGUID().ToString());

    // make sure navMesh works - we can run on map w/o mmap
    // check if the start and end point have a .mmtile loaded (can we pass via not loaded tile on the way?)
    Unit const* _sourceUnit = _source->ToUnit();
    // A creature riding a ship (a pet that boarded with its owner) walks on the deck, which no navmesh holds: the world mesh under
    // it is the sea. Its spline is laid in the ship's frame (MoveSplineInit), so a straight line over the deck is the path.
    bool const onShip = _source->ToCreature() && _source->GetTransport();
    if (!_navMesh || !_navMeshQuery || (_sourceUnit && _sourceUnit->HasUnitState(UNIT_STATE_IGNORE_PATHFINDING)) || onShip ||
        !HaveTile(start) || !HaveTile(dest))
    {
        BuildShortcut();
        _type = PathType(PATHFIND_NORMAL | PATHFIND_NOT_USING_PATH);
        return true;
    }

    UpdateFilter();

    // Road-aware telemetry: reset per-pathfind slope tracker before A*
    // begins. dtQueryFilterTC::getCost() updates it during edge eval.
    _filter.BeginPathStats();

    {
        // SHARED non-thread-safe dtNavMeshQuery — serialize the node-pool-mutating A*
        // per map (see NavExecLock above). Guards findPath + moveAlongSurface against
        // the cross-thread node-pool corruption that crashed the server 2026-06-27.
        NavExecGuard navGuard(NavExecLock(_source->GetMapId()));
        BuildPolyPath(start, dest);
    }

    // Tally outcome — total polys, road polys, slope outcome.
    bool inInstance = false;
    uint32 mapId = 0;
    if (_source && _source->GetMap())
    {
        inInstance = _source->GetMap()->IsDungeon() || _source->GetMap()->IsRaid();
        mapId = _source->GetMap()->GetId();
    }
    dtQueryFilterTC::TallyPath(_navMesh, _pathPolyRefs, _polyLength,
        _filter.GetDisableRoadBonus(),
        _filter.GetMaxSlopeFactorThisPath(),
        inInstance,
        mapId);

    return true;
}

bool PathGenerator::CalculatePath(float destX, float destY, float destZ, bool forceDest)
{
    float x, y, z;
    _source->GetPosition(x, y, z);
    return CalculatePath(x, y, z, destX, destY, destZ, forceDest);
}

dtPolyRef PathGenerator::GetPathPolyByPosition(dtPolyRef const* polyPath, uint32 polyPathSize, float const* point, float* distance) const
{
    if (!polyPath || !polyPathSize)
        return INVALID_POLYREF;

    dtPolyRef nearestPoly = INVALID_POLYREF;
    float minDist = FLT_MAX;

    for (uint32 i = 0; i < polyPathSize; ++i)
    {
        float closestPoint[VERTEX_SIZE];
        if (dtStatusFailed(_navMeshQuery->closestPointOnPoly(polyPath[i], point, closestPoint, nullptr)))
            continue;

        float d = dtVdistSqr(point, closestPoint);
        if (d < minDist)
        {
            minDist = d;
            nearestPoly = polyPath[i];
        }

        if (minDist < 1.0f) // shortcut out - close enough for us
            break;
    }

    if (distance)
        *distance = dtMathSqrtf(minDist);

    return (minDist < 3.0f) ? nearestPoly : INVALID_POLYREF;
}

// findNearestPoly scores every polygon the point stands over within the tile's walkable climb as distance 0, so of two stacked
// floors less than a climb apart the first one visited wins, not the one the unit stands on. Ragefire Chasm: a unit on the
// ledge at the foot of the Oggleflint ramp (z -61.65) is 2.6 y above the lava floor under it (z -64.3, climb 2.67), was put on
// the lava, and its path ran along the lava and stopped at the ramp foot. Of the polygons the point stands over, the one whose
// surface is nearest in height is the one it stands on.
dtPolyRef PathGenerator::PreferPolyAtHeight(float const* point, float const* extents, dtPolyRef nearestRef, float* nearestPoint) const
{
    bool overPoly = false;
    float onPoly[VERTEX_SIZE];
    if (dtStatusFailed(_navMeshQuery->closestPointOnPoly(nearestRef, point, onPoly, &overPoly)) || !overPoly)
        return nearestRef;

    float bestHeight = dtMathFabsf(point[1] - onPoly[1]);
    dtPolyRef polys[128];
    int polyCount = 0;
    if (dtStatusFailed(_navMeshQuery->queryPolygons(point, extents, &_filter, polys, &polyCount, 128)))
        return nearestRef;

    dtPolyRef bestRef = nearestRef;
    for (int i = 0; i < polyCount; ++i)
    {
        if (polys[i] == nearestRef)
            continue;
        float candidate[VERTEX_SIZE];
        bool candidateOver = false;
        if (dtStatusFailed(_navMeshQuery->closestPointOnPoly(polys[i], point, candidate, &candidateOver)) || !candidateOver)
            continue;
        float const height = dtMathFabsf(point[1] - candidate[1]);
        if (height < bestHeight)
        {
            bestHeight = height;
            bestRef = polys[i];
            dtVcopy(nearestPoint, candidate);
        }
    }
    return bestRef;
}

dtPolyRef PathGenerator::GetPolyByLocation(float const* point, float* distance) const
{
    // first we check the current path
    // if the current path doesn't contain the current poly,
    // we need to use the expensive navMesh.findNearestPoly
    dtPolyRef polyRef = GetPathPolyByPosition(_pathPolyRefs, _polyLength, point, distance);
    if (polyRef != INVALID_POLYREF)
        return polyRef;

    // we don't have it in our old path
    // try to get it by findNearestPoly()
    // first try with low search box
    float extents[VERTEX_SIZE] = {3.0f, 5.0f, 3.0f};    // bounds of poly search area
    float closestPoint[VERTEX_SIZE] = {0.0f, 0.0f, 0.0f};
    if (dtStatusSucceed(_navMeshQuery->findNearestPoly(point, extents, &_filter, &polyRef, closestPoint)) && polyRef != INVALID_POLYREF)
    {
        polyRef = PreferPolyAtHeight(point, extents, polyRef, closestPoint);
        *distance = dtVdist(closestPoint, point);
        return polyRef;
    }

    // still nothing ..
    // try with bigger search box
    // Note that the extent should not overlap more than 128 polygons in the navmesh (see dtNavMeshQuery::findNearestPoly)
    extents[1] = 50.0f;

    if (dtStatusSucceed(_navMeshQuery->findNearestPoly(point, extents, &_filter, &polyRef, closestPoint)) && polyRef != INVALID_POLYREF)
    {
        polyRef = PreferPolyAtHeight(point, extents, polyRef, closestPoint);
        *distance = dtVdist(closestPoint, point);
        return polyRef;
    }

    *distance = FLT_MAX;
    return INVALID_POLYREF;
}

// In the water for a swimmer: the point itself, or the point up to kSwimSurfaceSlack over the water level. The navmesh holds deep water
// as polygons on its surface, and their points lie up to about a yard OVER the level (BFD Old Serra'kis pool: level -31.77, polygon
// -31.43, route points -30.93). A swimmer whose route ran on those polygons floats there, and every later test of "the source is in
// the water" said no, so it never went under again and swam the rest of its path on top (row 736, serrakis-1212 r2/r3).
static constexpr float kSwimSurfaceSlack = 1.5f;
static bool InSwimWater(Map* map, PhaseShift const& phase, float x, float y, float z)
{
    return map->IsInWater(phase, x, y, z) || map->IsInWater(phase, x, y, z - kSwimSurfaceSlack);
}

// A swim leg from a to b: no model across it, never below the ground, and (underWater) in the water at every yard. A refused leg says
// why in `why`, a model with its spawn and the point the line hit it.
static bool SwimLegClear(Map* map, PhaseShift const& phase, G3D::Vector3 const& from, G3D::Vector3 const& to, bool underWater, std::string& why)
{
    if ((to - from).magnitude() < 0.1f)
        return true;
    if (!map->isInLineOfSight(phase, from.x, from.y, from.z + 0.3f, to.x, to.y, to.z + 0.3f, LINEOFSIGHT_CHECK_VMAP, VMAP::ModelIgnoreFlags::Nothing))
    {
        float hx = 0.0f, hy = 0.0f, hz = 0.0f, sx = 0.0f, sy = 0.0f, sz = 0.0f;
        uint32 spawnId = 0;
        uint8 spawnFlags = 0;
        if (VMAP::VMapFactory::createOrGetVMapManager()->getFirstModelHit(
                PhasingHandler::GetTerrainMapId(phase, map->GetId(), map->GetTerrain(), from.x, from.y), from.x, from.y, from.z + 0.3f,
                to.x, to.y, to.z + 0.3f, VMAP::ModelIgnoreFlags::Nothing, hx, hy, hz, spawnId, spawnFlags, sx, sy, sz))
            why = Trinity::StringFormat("a model stands on the way (spawn {} flags 0x{:X} at ({:.1f}, {:.1f}, {:.1f}), hit at ({:.2f}, {:.2f}, "
                                        "{:.2f}), {:.2f} yd along the {:.2f} yd leg)", spawnId, uint32(spawnFlags), sx, sy, sz, hx, hy, hz, (G3D::Vector3(hx, hy, hz) - from).magnitude(), (to - from).magnitude());
        else
            why = "a model stands on the way";
        return false;
    }
    uint32 const steps = std::max<uint32>(1, uint32(std::ceil((to - from).magnitude())));
    for (uint32 i = 1; i <= steps; ++i)
    {
        G3D::Vector3 const q = from + (to - from) * (float(i) / float(steps));
        float const ground = map->GetGridHeight(phase, q.x, q.y);
        if (ground > INVALID_HEIGHT && q.z < ground - 0.5f)
            return why = Trinity::StringFormat("the way runs into the ground at ({:.2f}, {:.2f}, {:.2f}), ground {:.2f}", q.x, q.y, q.z, ground), false;
        if (underWater && !InSwimWater(map, phase, q.x, q.y, q.z))
            return why = Trinity::StringFormat("the way leaves the water at ({:.2f}, {:.2f}, {:.2f})", q.x, q.y, q.z), false;
    }
    return true;
}

void PathGenerator::BuildPolyPath(G3D::Vector3 const& startPos, G3D::Vector3 const& endPos)
{
    // *** getting start/end poly logic ***

    float distToStartPoly, distToEndPoly;
    float startPoint[VERTEX_SIZE] = {startPos.y, startPos.z, startPos.x};
    float endPoint[VERTEX_SIZE] = {endPos.y, endPos.z, endPos.x};

    dtPolyRef startPoly = GetPolyByLocation(startPoint, &distToStartPoly);
    dtPolyRef endPoly = GetPolyByLocation(endPoint, &distToEndPoly);

    _type = PathType(PATHFIND_NORMAL);

    // we have a hole in our mesh
    // make shortcut path and mark it as NOPATH ( with flying and swimming exception )
    // its up to caller how he will use this info
    if (startPoly == INVALID_POLYREF || endPoly == INVALID_POLYREF)
    {
        TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: (startPoly == 0 || endPoly == 0)");
        BuildShortcut();
        bool path = _source->GetTypeId() == TYPEID_UNIT && _source->ToCreature()->CanFly();

        bool waterPath = _source->GetTypeId() == TYPEID_UNIT && _source->ToCreature()->CanEnterWater();
        if (waterPath)
        {
            // Check both start and end points, if they're both in water, then we can *safely* let the creature move
            for (uint32 i = 0; i < _pathPoints.size(); ++i)
            {
                ZLiquidStatus status = _source->GetMap()->GetLiquidStatus(_source->GetPhaseShift(), _pathPoints[i].x, _pathPoints[i].y, _pathPoints[i].z, {}, nullptr, _source->GetCollisionHeight());
                // One of the points is not in the water, cancel movement.
                if (status == LIQUID_MAP_NO_WATER)
                {
                    waterPath = false;
                    break;
                }
            }
        }

        // A swimming player goes where the water is, the way a creature that swims does above. The navmesh holds deep water as its
        // surface: a sea bed deeper than the polygon search under it has no polygon at all, so a path from the surface to a mob on that
        // bed (Saltscale murlocs on the Vile Reef, 66 yd under the surface) found no end polygon and came back NOPATH. Every bot told
        // to attack one floated over it and gave up (gefest, Discord 2026-11-16; vile_reef_fight af40 19 Nov: no member reached the
        // mob in 90 s, chase "no path" for all). The player starts in the water, and the straight swim stays in it, clear of models
        // and above the ground at every yard (SwimLegClear), as the dive at the end of a polygon path below.
        if (!path && !waterPath && _source->GetTypeId() == TYPEID_PLAYER && _source->ToUnit()->CanSwim() && _pathPoints.size() == 2)
        {
            Map* map = _source->GetMap();
            PhaseShift const& phase = _source->GetPhaseShift();
            G3D::Vector3 const& from = _pathPoints[0];
            G3D::Vector3 const& to = _pathPoints[1];
            std::string swimWhy;
            if (!InSwimWater(map, phase, from.x, from.y, from.z))
                swimWhy = "the source is not in the water";
            else if (SwimLegClear(map, phase, from, to, true, swimWhy))
                waterPath = true;
            if (!waterPath)
                _incompleteReason = "no straight swim: " + swimWhy;
        }

        if (path || waterPath)
        {
            _type = PathType(PATHFIND_NORMAL | PATHFIND_NOT_USING_PATH);
            return;
        }

        // raycast doesn't need endPoly to be valid
        if (!_useRaycast)
        {
            _type = PATHFIND_NOPATH;
            return;
        }
    }

    // we may need a better number here
    bool startFarFromPoly = distToStartPoly > 7.0f;
    bool endFarFromPoly = distToEndPoly > 7.0f;
    if (startFarFromPoly || endFarFromPoly)
    {
        TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: farFromPoly distToStartPoly={:.3f} distToEndPoly={:.3f}", distToStartPoly, distToEndPoly);

        bool buildShotrcut = false;

        G3D::Vector3 const& p = (distToStartPoly > 7.0f) ? startPos : endPos;
        if (_source->GetMap()->IsUnderWater(_source->GetPhaseShift(), p.x, p.y, p.z))
        {
            TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: underWater case");
            // The straight swim only where it is clear of models and above the ground (SwimLegClear). Without that test a swimmer
            // far under the surface polygons went straight at a mob anywhere: in Blackfathom Deeps bots under the water swam into
            // the rock at mobs in the room above, and could not be called back out (DoctorSun, Discord 2026-11-21). A blocked line
            // takes the polygon route to the nearest point instead, as for a unit that cannot swim.
            if (Unit const* _sourceUnit = _source->ToUnit())
                if (_sourceUnit->CanSwim())
                {
                    std::string swimWhy;
                    if (SwimLegClear(_source->GetMap(), _source->GetPhaseShift(), startPos, endPos, false, swimWhy))
                        buildShotrcut = true;
                    else
                        _incompleteReason = "no straight swim: " + swimWhy;
                }
        }
        else
        {
            TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: flying case");
            if (Unit const* _sourceUnit = _source->ToUnit())
            {
                if (_sourceUnit->CanFly())
                    buildShotrcut = true;
                // Allow to build a shortcut if the unit is falling and it's trying to move downwards towards a target (i.e. charging)
                else if (_sourceUnit->IsFalling() && endPos.z < startPos.z)
                    buildShotrcut = true;
            }
        }

        if (buildShotrcut)
        {
            BuildShortcut();
            _type = PathType(PATHFIND_NORMAL | PATHFIND_NOT_USING_PATH);

            AddFarFromPolyFlags(startFarFromPoly, endFarFromPoly);

            return;
        }
        else
        {
            float closestPoint[VERTEX_SIZE];
            // we may want to use closestPointOnPolyBoundary instead
            if (dtStatusSucceed(_navMeshQuery->closestPointOnPoly(endPoly, endPoint, closestPoint, nullptr)))
            {
                dtVcopy(endPoint, closestPoint);
                SetActualEndPosition(G3D::Vector3(endPoint[2], endPoint[0], endPoint[1]));
            }

            _type = PathType(PATHFIND_INCOMPLETE);
            _incompleteReason = Trinity::StringFormat("far from the navmesh: the start {:.2f} yd, the destination {:.2f} yd from its polygon{}{}",
                distToStartPoly, distToEndPoly, _incompleteReason.empty() ? "" : "; ", _incompleteReason);

            AddFarFromPolyFlags(startFarFromPoly, endFarFromPoly);
        }
    }

    // *** poly path generating logic ***

    // start and end are on same polygon
    // handle this case as if they were 2 different polygons, building a line path split in some few points
    if (startPoly == endPoly && !_useRaycast)
    {
        TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: (startPoly == endPoly)");

        _pathPolyRefs[0] = startPoly;
        _polyLength = 1;

        if (startFarFromPoly || endFarFromPoly)
        {
            _type = PathType(PATHFIND_INCOMPLETE);

            AddFarFromPolyFlags(startFarFromPoly, endFarFromPoly);
        }
        else
         _type = PATHFIND_NORMAL;

        BuildPointPath(startPoint, endPoint);
        return;
    }

    // look for startPoly/endPoly in current path
    /// @todo we can merge it with getPathPolyByPosition() loop
    bool startPolyFound = false;
    bool endPolyFound = false;
    uint32 pathStartIndex = 0;
    uint32 pathEndIndex = 0;

    if (_polyLength)
    {
        for (; pathStartIndex < _polyLength; ++pathStartIndex)
        {
            // here to catch few bugs
            if (_pathPolyRefs[pathStartIndex] == INVALID_POLYREF)
            {
                TC_LOG_ERROR("maps.mmaps", "Invalid poly ref in BuildPolyPath. _polyLength: {}, pathStartIndex: {},"
                                     " startPos: {}, endPos: {}, mapid: {}",
                                     _polyLength, pathStartIndex, startPos.toString(), endPos.toString(),
                                     _source->GetMapId());

                break;
            }

            if (_pathPolyRefs[pathStartIndex] == startPoly)
            {
                startPolyFound = true;
                break;
            }
        }

        for (pathEndIndex = _polyLength-1; pathEndIndex > pathStartIndex; --pathEndIndex)
            if (_pathPolyRefs[pathEndIndex] == endPoly)
            {
                endPolyFound = true;
                break;
            }
    }

    if (startPolyFound && endPolyFound)
    {
        TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: (startPolyFound && endPolyFound)");

        // we moved along the path and the target did not move out of our old poly-path
        // our path is a simple subpath case, we have all the data we need
        // just "cut" it out

        _polyLength = pathEndIndex - pathStartIndex + 1;
        memmove(_pathPolyRefs, _pathPolyRefs + pathStartIndex, _polyLength * sizeof(dtPolyRef));
    }
    else if (startPolyFound && !endPolyFound)
    {
        TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: (startPolyFound && !endPolyFound)");

        // we are moving on the old path but target moved out
        // so we have atleast part of poly-path ready

        _polyLength -= pathStartIndex;

        // try to adjust the suffix of the path instead of recalculating entire length
        // at given interval the target cannot get too far from its last location
        // thus we have less poly to cover
        // sub-path of optimal path is optimal

        // take ~80% of the original length
        /// @todo play with the values here
        uint32 prefixPolyLength = uint32(_polyLength * 0.8f + 0.5f);
        memmove(_pathPolyRefs, _pathPolyRefs+pathStartIndex, prefixPolyLength * sizeof(dtPolyRef));

        dtPolyRef suffixStartPoly = _pathPolyRefs[prefixPolyLength-1];

        // we need any point on our suffix start poly to generate poly-path, so we need last poly in prefix data
        float suffixEndPoint[VERTEX_SIZE];
        if (dtStatusFailed(_navMeshQuery->closestPointOnPoly(suffixStartPoly, endPoint, suffixEndPoint, nullptr)))
        {
            // we can hit offmesh connection as last poly - closestPointOnPoly() don't like that
            // try to recover by using prev polyref
            --prefixPolyLength;
            suffixStartPoly = _pathPolyRefs[prefixPolyLength-1];
            if (dtStatusFailed(_navMeshQuery->closestPointOnPoly(suffixStartPoly, endPoint, suffixEndPoint, nullptr)))
            {
                // suffixStartPoly is still invalid, error state
                BuildShortcut();
                _type = PATHFIND_NOPATH;
                return;
            }
        }

        // generate suffix
        uint32 suffixPolyLength = 0;

        dtStatus dtResult;
        if (_useRaycast)
        {
            TC_LOG_ERROR("maps.mmaps", "PathGenerator::BuildPolyPath() called with _useRaycast with a previous path for unit {}", _source->GetGUID().ToString());
            BuildShortcut();
            _type = PATHFIND_NOPATH;
            return;
        }
        else
        {
            dtResult = _navMeshQuery->findPath(
                            suffixStartPoly,    // start polygon
                            endPoly,            // end polygon
                            suffixEndPoint,     // start position
                            endPoint,           // end position
                            &_filter,            // polygon search filter
                            _pathPolyRefs + prefixPolyLength - 1,    // [out] path
                            (int*)&suffixPolyLength,
                            _polyPathLimit - prefixPolyLength);   // max number of polygons in output path
        }

        if (!suffixPolyLength || dtStatusFailed(dtResult))
        {
            // this is probably an error state, but we'll leave it
            // and hopefully recover on the next Update
            // we still need to copy our preffix
            TC_LOG_ERROR("maps.mmaps", "Path Build failed\n{}", _source->GetDebugInfo());
        }

        TC_LOG_DEBUG("maps.mmaps", "++  m_polyLength={} prefixPolyLength={} suffixPolyLength={}", _polyLength, prefixPolyLength, suffixPolyLength);

        // new path = prefix + suffix - overlap
        _polyLength = prefixPolyLength + suffixPolyLength - 1;
    }
    else
    {
        TC_LOG_DEBUG("maps.mmaps", "++ BuildPolyPath :: (!startPolyFound && !endPolyFound)");

        // either we have no path at all -> first run
        // or something went really wrong -> we aren't moving along the path to the target
        // just generate new path

        // free and invalidate old path data
        Clear();

        dtStatus dtResult;
        if (_useRaycast)
        {
            float hit = 0;
            float hitNormal[3];
            memset(hitNormal, 0, sizeof(hitNormal));

            dtResult = _navMeshQuery->raycast(
                            startPoly,
                            startPoint,
                            endPoint,
                            &_filter,
                            &hit,
                            hitNormal,
                            _pathPolyRefs,
                            (int*)&_polyLength,
                            _polyPathLimit);

            if (!_polyLength || dtStatusFailed(dtResult))
            {
                BuildShortcut();
                _type = PATHFIND_NOPATH;
                AddFarFromPolyFlags(startFarFromPoly, endFarFromPoly);
                return;
            }

            // raycast() sets hit to FLT_MAX if there is a ray between start and end
            if (hit != FLT_MAX)
            {
                float hitPos[3];

                // Walk back a bit from the hit point to make sure it's in the mesh (sometimes the point is actually outside of the polygons due to float precision issues)
                hit *= 0.99f;
                dtVlerp(hitPos, startPoint, endPoint, hit);

                // if it fails again, clamp to poly boundary
                if (dtStatusFailed(_navMeshQuery->getPolyHeight(_pathPolyRefs[_polyLength - 1], hitPos, &hitPos[1])))
                    _navMeshQuery->closestPointOnPolyBoundary(_pathPolyRefs[_polyLength - 1], hitPos, hitPos);

                _pathPoints.resize(2);
                _pathPoints[0] = GetStartPosition();
                _pathPoints[1] = G3D::Vector3(hitPos[2], hitPos[0], hitPos[1]);

                NormalizePath();
                _type = PATHFIND_INCOMPLETE;
                AddFarFromPolyFlags(startFarFromPoly, false);
                return;
            }
            else
            {
                // clamp to poly boundary if we fail to get the height
                if (dtStatusFailed(_navMeshQuery->getPolyHeight(_pathPolyRefs[_polyLength - 1], endPoint, &endPoint[1])))
                    _navMeshQuery->closestPointOnPolyBoundary(_pathPolyRefs[_polyLength - 1], endPoint, endPoint);

                _pathPoints.resize(2);
                _pathPoints[0] = GetStartPosition();
                _pathPoints[1] = G3D::Vector3(endPoint[2], endPoint[0], endPoint[1]);

                NormalizePath();
                if (startFarFromPoly || endFarFromPoly)
                {
                    _type = PathType(PATHFIND_INCOMPLETE);

                    AddFarFromPolyFlags(startFarFromPoly, endFarFromPoly);
                }
                else
                    _type = PATHFIND_NORMAL;
                return;
            }
        }
        else
        {
            dtResult = _navMeshQuery->findPath(
                            startPoly,          // start polygon
                            endPoly,            // end polygon
                            startPoint,         // start position
                            endPoint,           // end position
                            &_filter,           // polygon search filter
                            _pathPolyRefs,     // [out] path
                            (int*)&_polyLength,
                            _polyPathLimit);   // max number of polygons in output path
        }

        if (!_polyLength || dtStatusFailed(dtResult))
        {
            // only happens if we passed bad data to findPath(), or navmesh is messed up
            TC_LOG_ERROR("maps.mmaps", "{} Path Build failed: 0 length path", _source->GetGUID().ToString());
            BuildShortcut();
            _type = PATHFIND_NOPATH;
            return;
        }
    }

    // by now we know what type of path we can get
    if (_pathPolyRefs[_polyLength - 1] == endPoly && !(_type & PATHFIND_INCOMPLETE))
        _type = PATHFIND_NORMAL;
    else
    {
        if (_pathPolyRefs[_polyLength - 1] != endPoly)
        {
            // the polygon route stops on another polygon: name both, with their flags and heights over the destination
            auto describe = [&](dtPolyRef ref) -> std::string
            {
                unsigned short flags = 0;
                _navMesh->getPolyFlags(ref, &flags);
                float h = 0.0f;
                if (dtStatusSucceed(_navMeshQuery->getPolyHeight(ref, endPoint, &h)))
                    return Trinity::StringFormat("0x{:X} flags 0x{:X} height {:.2f} over the destination", uint64(ref), uint32(flags), h);
                return Trinity::StringFormat("0x{:X} flags 0x{:X}, not over the destination", uint64(ref), uint32(flags));
            };
            _incompleteReason = Trinity::StringFormat("the polygon route ({} polygons) stops on polygon {}; the destination's polygon is {}, "
                "{:.2f} yd away", _polyLength, describe(_pathPolyRefs[_polyLength - 1]), describe(endPoly), distToEndPoly);
        }
        _type = PATHFIND_INCOMPLETE;
    }

    AddFarFromPolyFlags(startFarFromPoly, endFarFromPoly);

    // generate the point-path out of our up-to-date poly-path
    BuildPointPath(startPoint, endPoint);
}

void PathGenerator::BuildPointPath(const float *startPoint, const float *endPoint)
{
    float pathPoints[MAX_POINT_PATH_LENGTH*VERTEX_SIZE];
    uint32 pointCount = 0;
    dtStatus dtResult = DT_FAILURE;
    if (_useRaycast)
    {
        // _straightLine uses raycast and it currently doesn't support building a point path, only a 2-point path with start and hitpoint/end is returned
        TC_LOG_ERROR("maps.mmaps", "PathGenerator::BuildPointPath() called with _useRaycast for unit {}", _source->GetGUID().ToString());
        BuildShortcut();
        _type = PATHFIND_NOPATH;
        return;
    }
    else if (_useStraightPath)
    {
        dtResult = _navMeshQuery->findStraightPath(
                startPoint,         // start position
                endPoint,           // end position
                _pathPolyRefs,     // current path
                _polyLength,       // lenth of current path
                pathPoints,         // [out] path corner points
                nullptr,               // [out] flags
                nullptr,               // [out] shortened path
                (int*)&pointCount,
                _pointPathLimit);   // maximum number of points/polygons to use
    }
    else
    {
        dtResult = FindSmoothPath(
                startPoint,         // start position
                endPoint,           // end position
                _pathPolyRefs,     // current path
                _polyLength,       // length of current path
                pathPoints,         // [out] path corner points
                (int*)&pointCount,
                _pointPathLimit);    // maximum number of points
    }

    // Special case with start and end positions very close to each other
    if (_polyLength == 1 && pointCount == 1)
    {
        // First point is start position, append end position
        dtVcopy(&pathPoints[1 * VERTEX_SIZE], endPoint);
        pointCount++;
    }
    else if ( pointCount < 2 || dtStatusFailed(dtResult))
    {
        // only happens if pass bad data to findStraightPath or navmesh is broken
        // single point paths can be generated here
        /// @todo check the exact cases
        TC_LOG_DEBUG("maps.mmaps", "++ PathGenerator::BuildPointPath FAILED! path sized {} returned\n", pointCount);
        BuildShortcut();
        _type = PathType(_type | PATHFIND_NOPATH);
        return;
    }
    else if (pointCount >= _pointPathLimit || dtStatusDetail(dtResult, DT_PARTIAL_RESULT))
    {
        // Long/winding corridor hit the point budget, OR the smoother returned a
        // PARTIAL_RESULT (it stopped on a mid-corridor surface/height failure before
        // reaching the destination — e.g. partway up a ship gangplank on a >74-poly
        // route). Keep the REAL truncated corridor (a valid optimal sub-path of the
        // full route) and flag INCOMPLETE so the caller walks to the last reachable
        // waypoint and re-paths from there
        // (incremental long-haul travel). The old BuildShortcut() replaced it with a
        // blind 2-point straight line that walks THROUGH terrain and wedges on any
        // slope/wall (observed: bots truncated 47y short on a Dun Morogh descent,
        // 74-poly cap). Callers already treat INCOMPLETE as "partial -> advance and
        // re-path", which the blind shortcut defeated.
        TC_LOG_DEBUG("maps.mmaps", "++ PathGenerator::BuildPointPath point budget {} hit -> partial corridor (INCOMPLETE)", _pointPathLimit);
        _pathPoints.resize(pointCount);
        for (uint32 i = 0; i < pointCount; ++i)
            _pathPoints[i] = G3D::Vector3(pathPoints[i*VERTEX_SIZE+2], pathPoints[i*VERTEX_SIZE], pathPoints[i*VERTEX_SIZE+1]);
        NormalizePath();
        // Dedupe the partial corridor too — without this a sub-0.1y interior
        // segment makes _checkPathLengths() reject the spline, so the unit can't
        // even walk the partial path the caller intends to "advance and re-path"
        // along (root cause of bots wedged at the dungeon entrance on 12.0.7).
        RemoveNearCoincidentPathPoints();
        SetActualEndPosition(_pathPoints.back());
        _type = PathType(_type | PATHFIND_INCOMPLETE);
        if (_incompleteReason.empty())
            _incompleteReason = pointCount >= _pointPathLimit ? "the point budget ran out" : "the smooth path stopped partway along the polygons";
        return;
    }

    _pathPoints.resize(pointCount);
    for (uint32 i = 0; i < pointCount; ++i)
        _pathPoints[i] = G3D::Vector3(pathPoints[i*VERTEX_SIZE+2], pathPoints[i*VERTEX_SIZE], pathPoints[i*VERTEX_SIZE+1]);

    NormalizePath();

    RemoveNearCoincidentPathPoints();
    pointCount = uint32(_pathPoints.size());

    // first point is always our current location - we need the next one
    SetActualEndPosition(_pathPoints[pointCount-1]);

    // A swimmer whose destination is under the water: the navmesh water polygons lie on the surface, so the path ended on the
    // surface above it, up to the polygon search height away. A unit chasing a mob there arrived over it, out of melee reach in 3D,
    // and stood still with its attack refused: grouped bots "freeze" on Attack against naga under the reef (gefest, Discord
    // 2026-11-17, Treacherous Reef). Where the surface polygons stop short of the point over the destination (a bank, a pier), the
    // path ended up to 4.9 yd away and was marked incomplete (PC chargepath, Theramore 2026-11-17/18). The path ends the way a
    // swimming player goes, at most kDiveAcross from where it ended: across at that height and then straight down, or, where a
    // model stands on the way across (a pier over the water), straight down first and then across under the water, or in one
    // straight leg. Every leg keeps clear of models and above the ground, and a leg under the surface stays in the water. Once the
    // destination is reached, the path is complete. DiveRefusal() names what turned each try down, and for a model on the way its spawn
    // and where the line hit it (.mmap chargepath prints it).
    _diveRefusal.clear();
    if (!_forceDestination && (_type & (PATHFIND_NORMAL | PATHFIND_INCOMPLETE)) && pointCount >= 2)
    {
        G3D::Vector3 const& end = GetEndPosition();
        G3D::Vector3 const last = _pathPoints[pointCount - 1];
        Unit const* swimmer = _source->ToUnit();
        Map* map = _source->GetMap();
        PhaseShift const& phase = _source->GetPhaseShift();
        constexpr float kDiveAcross = 10.0f;   // a short swim; past it the surface polygons should carry the path
        float const across = std::sqrt((end.x - last.x) * (end.x - last.x) + (end.y - last.y) * (end.y - last.y));
        // A leg from a to b (SwimLegClear).
        auto legClear = [&](G3D::Vector3 const& from, G3D::Vector3 const& to, bool underWater, std::string& why) -> bool
        {
            return SwimLegClear(map, phase, from, to, underWater, why);
        };
        // only a destination under the water below the path's end is a dive; anything else is no business of this step
        if (end.z < last.z - 0.5f && map->IsUnderWater(phase, end.x, end.y, end.z))
        {
            if (!swimmer || !swimmer->CanSwim())
                _diveRefusal = "the source cannot swim";
            else if (across > kDiveAcross)
                _diveRefusal = "the path ends more than 10 yd across from the point over the destination";
            else
            {
                float const groundAtLast = map->GetGridHeight(phase, last.x, last.y);
                G3D::Vector3 const over(end.x, end.y, last.z);
                G3D::Vector3 const under(last.x, last.y, std::max(end.z, groundAtLast > INVALID_HEIGHT ? groundAtLast + 1.0f : end.z));
                std::string acrossWhy, downWhy, straightWhy;
                std::vector<G3D::Vector3> legs;
                // 1. across, then down
                if (!legClear(last, over, false, acrossWhy))
                    acrossWhy = "across: " + acrossWhy;
                else if (!map->IsInWater(phase, over.x, over.y, over.z - 0.5f))
                    acrossWhy = "the point over the destination is not in the water";
                else if (!legClear(over, end, true, acrossWhy))
                    acrossWhy = "down: " + acrossWhy;
                else
                    legs = { over, end };
                // 2. down, then across under the water (a pier over the water)
                if (legs.empty())
                {
                    if (under.z >= last.z - 0.5f)
                        downWhy = "no room to sink where the path ends";
                    else if (!map->IsInWater(phase, under.x, under.y, under.z))
                        downWhy = "no water under the path's end";
                    else if (!legClear(last, under, true, downWhy))
                        downWhy = "down: " + downWhy;
                    else if (!legClear(under, end, true, downWhy))
                        downWhy = "across: " + downWhy;
                    else
                        legs = { under, end };
                }
                // 3. one straight leg
                if (legs.empty())
                {
                    if (legClear(last, end, false, straightWhy))
                        legs = { end };
                }
                if (legs.empty())
                    _diveRefusal = Trinity::StringFormat("across then down: {}; down then across: {}; straight: {}", acrossWhy, downWhy, straightWhy);
                else
                {
                    for (G3D::Vector3 const& v : legs)
                        if ((v - _pathPoints[pointCount - 1]).magnitude() >= 0.1f)
                        {
                            _pathPoints.push_back(v);
                            ++pointCount;
                        }
                    SetActualEndPosition(end);
                    if (_type & PATHFIND_INCOMPLETE)
                        _type = PathType((_type & ~PATHFIND_INCOMPLETE) | PATHFIND_NORMAL);
                }
            }
        }
        // A swimmer whose destination is under the water and whose route still falls short: the navmesh holds the water as its
        // surface and its bed, not the water between, so the polygon route can stop on a surface or bed polygon that does not join
        // the destination's (PC step N, Theramore 2026-11-18: a sea-floor point 12 yd away came back incomplete, one 20 yd away
        // ended 16 yd short on the surface). A swimming player swims there in a straight line. The source is in the water, the
        // whole line stays in it, clear of models and above the ground, as for a far-from-mesh swimmer above. The same holds for a
        // complete route that bends: over those layers it can run a long way round (PC step P: 104 yd along the polygons to a point
        // 8 yd away, past what a Charge reaches), and the clear straight swim is the shortest way there.
        if (((_type & PATHFIND_INCOMPLETE) || pointCount > 2) && swimmer && swimmer->CanSwim() && map->IsUnderWater(phase, end.x, end.y, end.z))
        {
            G3D::Vector3 const& start = GetStartPosition();
            std::string swimWhy;
            if (!InSwimWater(map, phase, start.x, start.y, start.z))
                swimWhy = "the source is not in the water";
            else if (legClear(start, end, true, swimWhy))
            {
                _pathPoints = { start, end };
                pointCount = 2;
                SetActualEndPosition(end);
                _type = PathType((_type & ~PATHFIND_INCOMPLETE) | PATHFIND_NORMAL);
                _incompleteReason.clear();
                _diveRefusal.clear();
            }
            if (_type & PATHFIND_INCOMPLETE)
                _incompleteReason += (_incompleteReason.empty() ? "" : "; ") + ("no straight swim: " + swimWhy);
        }
        // A creature that swims (a fish, a shark, a murloc in the sea) stays in the water between two points in it. The navmesh holds
        // deep water as polygons on its surface, and the route's points are those polygons' points, so every step of a wander or a chase
        // from a point under the water rose to the surface, ran along it and dived again at its end (the dive leg above), or stayed on
        // top when its end was less than a head under (Discord 2026-11-21, Mansen: "sealife struggle to stay below water. Who fed them
        // helium?"). Its route is the straight swim when that stays in the water, clear of models and above the ground; else each point
        // in the water goes down to the depth the swim has there, between its start's and its end's, as long as every leg stays clear.
        // Players and bots are not touched (their own swim rules: the block above and the module's WaterRouteAdjust).
        Creature const* fish = _source->ToCreature();
        if (fish && fish->CanSwim() && !fish->CanFly() && !fish->IsHovering() && pointCount >= 2)
        {
            G3D::Vector3 const start = GetStartPosition();
            G3D::Vector3 end = _pathPoints[pointCount - 1];
            // The route's last point is the destination lifted onto the surface polygon: the destination itself, when it is in the water
            // right under that point, is where the swim ends.
            G3D::Vector3 const& asked = GetEndPosition();
            float const askedAcross = std::sqrt((asked.x - end.x) * (asked.x - end.x) + (asked.y - end.y) * (asked.y - end.y));
            // The destination under the surface end is tried first, also when the polygon route came back incomplete only because the
            // destination lies far under its polygon (BFD Old Serra'kis: his waypoints are 7-19 yd under the pool's surface polygons, in
            // the flooded cave below the pool's floor, so every route to them came back incomplete and he swam the loop on top).
            bool const deepAsked = askedAcross < 1.0f && asked.z < end.z && map->IsInWater(phase, asked.x, asked.y, asked.z);
            _swimNote = Trinity::StringFormat("route {} points, type {}, end ({:.2f}, {:.2f}, {:.2f}), asked ({:.2f}, {:.2f}, {:.2f}) {:.2f} yd across: ",
                pointCount, uint32(_type), end.x, end.y, end.z, asked.x, asked.y, asked.z, askedAcross);
            if (!InSwimWater(map, phase, start.x, start.y, start.z))
                _swimNote += "the start is not in the water";
            else
            {
                std::vector<G3D::Vector3> ends;
                if (deepAsked)
                    ends.push_back(asked);
                if (InSwimWater(map, phase, end.x, end.y, end.z))
                    ends.push_back(end);
                if (ends.empty())
                    _swimNote += "the end is not in the water";
                for (std::size_t e = 0; e < ends.size(); ++e)
                {
                    G3D::Vector3 const& to = ends[e];
                    std::string swimWhy, sinkWhy, detourWhy;
                    std::string const tag = e == 0 && deepAsked ? "to the destination: " : "to the surface end: ";
                    bool done = false;
                    if (legClear(start, to, true, swimWhy))
                    {
                        _pathPoints = { start, to };
                        _swimNote += tag + "straight swim";
                        done = true;
                    }
                    else if (SinkSwimRoute(start, to, sinkWhy))
                    {
                        _swimNote += tag + "sunk route (no straight swim: " + swimWhy + ")";
                        done = true;
                    }
                    else if (DetourSwimRoute(start, to, detourWhy))
                    {
                        _swimNote += tag + "swim with one turn (no straight swim: " + swimWhy + "; no sunk route: " + sinkWhy + ")";
                        done = true;
                    }
                    else
                        _swimNote += tag + "no swim (no straight swim: " + swimWhy + "; no sunk route: " + sinkWhy + "; " + detourWhy + "); ";
                    if (done)
                    {
                        pointCount = uint32(_pathPoints.size());
                        SetActualEndPosition(to);
                        if (e == 0 && deepAsked)
                        {
                            _type = PathType((_type & ~PATHFIND_INCOMPLETE) | PATHFIND_NORMAL);
                            _incompleteReason.clear();
                            _diveRefusal.clear();
                        }
                        break;
                    }
                    if (e + 1 == ends.size())
                        _swimNote += "navmesh points kept";
                }
            }
        }
    }

    // force the given destination, if needed
    if (_forceDestination &&
        (!(_type & PATHFIND_NORMAL) || !InRange(GetEndPosition(), GetActualEndPosition(), 1.0f, 1.0f)))
    {
        // we may want to keep partial subpath
        if (Dist3DSqr(GetActualEndPosition(), GetEndPosition()) < 0.3f * Dist3DSqr(GetStartPosition(), GetEndPosition()))
        {
            SetActualEndPosition(GetEndPosition());
            _pathPoints[_pathPoints.size()-1] = GetEndPosition();
        }
        else
        {
            SetActualEndPosition(GetEndPosition());
            BuildShortcut();
        }

        _type = PathType(PATHFIND_NORMAL | PATHFIND_NOT_USING_PATH);
    }

    TC_LOG_DEBUG("maps.mmaps", "++ PathGenerator::BuildPointPath path type {} size {} poly-size {}", _type, pointCount, _polyLength);
}

// A swimming creature's route whose straight swim is blocked (BuildPointPath): each point in the water that lies
// above the depth the swim has there (the start's and the end's z, in the ratio of the way along) goes down to it, never under its
// ground. The lowered route is kept only if each of its legs stays in the water, clear of models and above the ground (SwimLegClear);
// otherwise the navmesh points stay, as before.
bool PathGenerator::SinkSwimRoute(G3D::Vector3 const& start, G3D::Vector3 const& end, std::string& why)
{
    Map* map = _source->GetMap();
    PhaseShift const& phase = _source->GetPhaseShift();
    std::size_t const count = _pathPoints.size();
    if (count < 3)
        return why = "fewer than 3 points", false;
    // The first point is the source's own place (the spline starts there whatever the route says), the last the swim's end.
    Movement::PointsArray sunk = _pathPoints;
    sunk.front() = start;
    sunk.back() = end;
    std::vector<float> along(count, 0.0f);
    for (std::size_t i = 1; i < count; ++i)
        along[i] = along[i - 1] + (sunk[i] - sunk[i - 1]).magnitude();
    float const total = along[count - 1];
    if (total < 0.1f)
        return why = "no length", false;
    for (std::size_t i = 1; i + 1 < count; ++i)
    {
        G3D::Vector3& q = sunk[i];
        if (!InSwimWater(map, phase, q.x, q.y, q.z))
            continue;
        float depthZ = start.z + (end.z - start.z) * (along[i] / total);
        float const ground = map->GetGridHeight(phase, q.x, q.y);
        if (ground > INVALID_HEIGHT)
            depthZ = std::max(depthZ, ground + 0.5f);
        if (depthZ < q.z - 0.1f)
            q.z = depthZ;
    }
    for (std::size_t i = 1; i < count; ++i)
        if (!SwimLegClear(map, phase, sunk[i - 1], sunk[i], true, why))
            return why = Trinity::StringFormat("leg {} of {}: {}", i, count - 1, why), false;
    _pathPoints = std::move(sunk);
    return true;
}

// A swimming creature's swim from start to end that neither runs straight nor sinks along the polygon route (BuildPointPath): one
// turn on the way, a point in the water to the side of (or above or below) the straight line, with both legs in the water, clear of
// models and above the ground. A bump of rock between two points under a cave roof (BFD Old Serra'kis' waypoints 3 and 4, the line
// hit the rock 7 yd along) has no polygon route under the roof at all, and the route over the roof ran up through the rock to the
// surface. The nearest turn wins; none found: the polygon route stays.
bool PathGenerator::DetourSwimRoute(G3D::Vector3 const& start, G3D::Vector3 const& end, std::string& why)
{
    Map* map = _source->GetMap();
    PhaseShift const& phase = _source->GetPhaseShift();
    G3D::Vector3 const line = end - start;
    float const flat = std::sqrt(line.x * line.x + line.y * line.y);
    if (flat < 1.0f)
        return why = "no swim with one turn: start and end are one over the other", false;
    G3D::Vector3 const side(-line.y / flat, line.x / flat, 0.0f);
    static constexpr float kAlong[] = { 0.5f, 0.3f, 0.7f };
    static constexpr float kSide[] = { 0.0f, 2.0f, -2.0f, 4.0f, -4.0f, 6.0f, -6.0f, 9.0f, -9.0f, 12.0f, -12.0f };
    static constexpr float kUp[] = { 0.0f, -2.0f, 2.0f, -4.0f, 4.0f };
    float best = FLT_MAX;
    G3D::Vector3 bestTurn;
    uint32 tried = 0;
    std::string legWhy;
    for (float along : kAlong)
        for (float off : kSide)
            for (float up : kUp)
            {
                if (off == 0.0f && up == 0.0f)
                    continue;
                G3D::Vector3 const turn = start + line * along + side * off + G3D::Vector3(0.0f, 0.0f, up);
                float const length = (turn - start).magnitude() + (end - turn).magnitude();
                if (length >= best)
                    continue;
                ++tried;
                if (!InSwimWater(map, phase, turn.x, turn.y, turn.z))
                    continue;
                if (!SwimLegClear(map, phase, start, turn, true, legWhy) || !SwimLegClear(map, phase, turn, end, true, legWhy))
                    continue;
                best = length;
                bestTurn = turn;
            }
    if (best == FLT_MAX)
        return why = Trinity::StringFormat("no swim with one turn ({} turns tried)", tried), false;
    _pathPoints = { start, bestTurn, end };
    return true;
}

// Every path point lies on a walkable navmesh polygon. The height probe can miss the floor model under it (a gap in a WMO floor) and
// hand back the terrain grid below; a point moved that far down puts the unit under the floor (SM Library, map 189: the hall floor at
// z 18.5, the grid at 0; a hunter's path came back with points at z 3.8 and 0.0 and it walked under the hall). A drop of more than
// kMaxNormalizeDrop below the polygon is that, not a correction of the mesh's height error, and the polygon's height is kept.
// meshPoints false (BuildShortcut: the caller's destination, not a navmesh point): every point takes the probed height, as before.
void PathGenerator::NormalizePath(bool meshPoints)
{
    constexpr float kMaxNormalizeDrop = 6.0f;
    // A unit that walks into water without swimming (an amphibious creature, CREATURE_STATIC_FLAG_AMPHIBIOUS: the Durotar surf
    // crawlers) crosses navmesh water polygons, and those lie on the water surface. Its point belongs on the bed below, however
    // deep: left on the surface, the spline lifted it out of the water and the next position update dropped it back (Discord
    // 2026-11-10, noobiru: crabs on the Echo Isles hopping a couple of yards above the water).
    // The test asks whether the bed it drops to lies under water. Water polygons lie at or a little above the liquid surface
    // (Durotar coast: polygons at z 0.51-0.73), so a probe half a yard under the polygon can land above the water, read "not in
    // water", and the point stays on the surface (dev movement log 11-21: crawler path points at z 0.5 between bed points at
    // -10 .. -29). The bed itself is under water whenever the drop is this deep.
    // Water under the bed alone is not enough: under a pier, dock or bridge the bed is under water too, and a probe that missed
    // the planks would send the walker down to the sea bed under them. The polygon must also lie at the liquid surface (at most
    // kMaxWaterPolyRise above it); a walkway polygon stands yards above the water and keeps its height.
    constexpr float kMaxWaterPolyRise = 1.5f;
    Unit const* unit = _source->ToUnit();
    bool const walksWaterBed = unit && !unit->CanSwim() && !unit->CanFly();
    for (uint32 i = 0; i < _pathPoints.size(); ++i)
    {
        float z = _pathPoints[i].z;
        _source->UpdateAllowedPositionZ(_pathPoints[i].x, _pathPoints[i].y, z);
        bool throughWater = false;
        if (meshPoints && walksWaterBed && z < _pathPoints[i].z - kMaxNormalizeDrop)
        {
            LiquidData liquid;
            throughWater = _source->GetMap()->IsInWater(_source->GetPhaseShift(), _pathPoints[i].x, _pathPoints[i].y, z + 0.5f, &liquid)
                && _pathPoints[i].z <= liquid.level + kMaxWaterPolyRise;
        }
        if (!meshPoints || z >= _pathPoints[i].z - kMaxNormalizeDrop || throughWater)
            _pathPoints[i].z = z;
    }
}

// A segment shorter than 0.1 y makes MoveSplineInitArgs::_checkPathLengths() reject the whole spline and the unit does not move.
// The smooth path walker and off-mesh links can emit such points, and NormalizePath() can move two near points onto each other.
// The start and the destination are kept, a 2-point path is left alone.
void PathGenerator::RemoveNearCoincidentPathPoints()
{
    if (_pathPoints.size() <= 2)
        return;

    size_t kept = 1;
    for (size_t i = 1; i < _pathPoints.size(); ++i)
    {
        bool const isLast = i + 1 == _pathPoints.size();
        if (!isLast && (_pathPoints[i] - _pathPoints[kept - 1]).squaredLength() < 0.01f)
            continue;
        _pathPoints[kept++] = _pathPoints[i];
    }

    // the destination landed on the point before it: drop that point instead
    if (kept >= 3 && (_pathPoints[kept - 1] - _pathPoints[kept - 2]).squaredLength() < 0.01f)
    {
        _pathPoints[kept - 2] = _pathPoints[kept - 1];
        --kept;
    }

    _pathPoints.resize(kept);
}

void PathGenerator::BuildShortcut()
{
    TC_LOG_DEBUG("maps.mmaps", "++ BuildShortcut :: making shortcut");

    Clear();

    // make two point path, our curr pos is the start, and dest is the end
    _pathPoints.resize(2);

    // set start and a default next position
    _pathPoints[0] = GetStartPosition();
    _pathPoints[1] = GetActualEndPosition();

    NormalizePath(/*meshPoints*/ false);

    _type = PATHFIND_SHORTCUT;
}

void PathGenerator::CreateFilter()
{
    uint16 includeFlags = 0;
    uint16 excludeFlags = 0;

    if (_source->GetTypeId() == TYPEID_UNIT)
    {
        Creature* creature = (Creature*)_source;
        if (!creature->IsAquatic())
            includeFlags |= NAV_GROUND;          // walk

        // creatures don't take environmental damage
        if (creature->CanEnterWater())
            includeFlags |= (NAV_WATER | NAV_MAGMA_SLIME);                 // swim

        // A pet or guardian of a player (a hunter's pet, a warlock's demon) that walks:
        if (!creature->IsAquatic() && creature->GetCharmerOrOwnerGUID().IsPlayer())
        {
            // It goes where its owner goes: steep ground is open to it as it is to the player, in combat or not. Out of combat a
            // creature keeps off steep polygons (UpdateFilter opens them in combat), so a follow to an owner on a steep river bank
            // found no way up it and ran a long way along the water to a gentle slope, or swam to one.
            includeFlags |= NAV_GROUND_STEEP;

            // It pays more for liquid than for ground. Detour gave water the cost of flat ground, and with
            // Pathfinding.SlopeCoefficient (the bot config sets 1.0) every sloped yard of land costs up to 2x while the water surface
            // is flat, so water was the cheapest ground there is: a hunter's pet swam across a lake to reach a target on the far
            // shore when the walk round it was barely longer, and when the land and water routes cost about the same, each re-path
            // picked the other one and the pet turned back and forth. Swimming is also about a third slower than running.
            float const liquidCost = std::max(1.0f, sWorld->getFloatConfig(CONFIG_PATHFINDING_PET_LIQUID_COST));
            _filter.setAreaCost(NAV_AREA_WATER, liquidCost);
            _filter.setAreaCost(NAV_AREA_MAGMA_SLIME, liquidCost);
        }
    }
    else // assume Player
    {
        // perfect support not possible, just stay 'safe'.
        //
        // 2026-05-21: NAV_GROUND_STEEP added. The original conservative
        // exclude (introduced when NAV_AREA_GROUND_STEEP was first
        // separated from NAV_AREA_GROUND) caused findNearestPoly to
        // return INVALID_POLYREF when a player STOOD on a steep poly —
        // even though the wider navmesh was fully connected. Symptom
        // observed 2026-05-21: bot Uraimus ghost at Teldrassil
        // graveyard (9701, 945, 1291) → corpse (9853, 446, 1306):
        // mmap_probe (filter includes STEEP) returned a 64-poly
        // success; worldserver (player filter excluded STEEP) logged
        // outcome=NoPath every tick and the ghost wedged at the
        // spirit healer indefinitely. Slope penalty via
        // SetSlopeCoefficient already discourages routing THROUGH
        // steep terrain; the exclusion only ever blocked START/END
        // resolution, never improved walk safety.
        includeFlags |= (NAV_GROUND | NAV_GROUND_STEEP | NAV_WATER | NAV_MAGMA_SLIME);

        // A player walking into magma burns (Player::HandleDrowning), so a server-made path for a player (a bot, a charmed or
        // scripted move) keeps out of it wherever ground goes round: a yard of magma or slime costs as much as kHazardLiquidCost
        // yards of ground. It stays included, so a path out of it, or one that has no other way, is still found.
        // The Shaper's Terrace 2026-11-20 (shapers_full af53): the way from the landing to Venomridge runs along the edge of the
        // Tar Pits; Detour cut the corner across the tar, the steps along that path ended in tar, the bots' move gate refused
        // every one of them as a hazard and the group stood at the edge for 120 s. The dry way round is about as long.
        constexpr float kHazardLiquidCost = 10.0f;
        _filter.setAreaCost(NAV_AREA_MAGMA_SLIME, kHazardLiquidCost);
    }

    // Road-aware mmaps: always include NAV_ROAD so road-tagged polygons are
    // walkable (otherwise old polygons that were ground but got promoted to
    // road during regen would become invisible to pathfinding). The actual
    // road PREFERENCE — biasing Detour's shortest-path search toward roads —
    // is applied via setAreaCost(NAV_AREA_ROAD, < 1.0) below, gated on the
    // Pathfinding.PreferRoads config flag.
    includeFlags |= NAV_ROAD;

    _filter.setIncludeFlags(includeFlags);
    _filter.setExcludeFlags(excludeFlags);

    // Road-cost biasing. Default = 1.0 (no preference). Owner enables in
    // worldserver.conf via:
    //   Pathfinding.PreferRoads = 1
    //   Pathfinding.RoadCost          = 0.5   (lower = stronger preference)
    //   Pathfinding.RoadCostMounted   = 0.35  (extra discount when mounted)
    if (sWorld->getBoolConfig(CONFIG_PATHFINDING_PREFER_ROADS))
    {
        float roadCost = sWorld->getFloatConfig(CONFIG_PATHFINDING_ROAD_COST);

        // Mount-aware: a mounted unit gains additional benefit from
        // roads (mount speed buff cleanly applies, no terrain skidding).
        // Apply a tighter cost when the source unit is mounted.
        if (Unit const* sourceUnit = _source ? _source->ToUnit() : nullptr)
            if (sourceUnit->IsMounted())
                roadCost = sWorld->getFloatConfig(CONFIG_PATHFINDING_ROAD_COST_MOUNTED);

        _filter.setAreaCost(NAV_AREA_ROAD, roadCost);
    }
    else
    {
        // Neutral cost — road tag exists but doesn't affect path selection.
        _filter.setAreaCost(NAV_AREA_ROAD, 1.0f);
    }

    // Phase 3: slope-aware cost penalty. A 30° slope costs 1.30× a flat
    // segment; tempers raw road preference so paths don't switchback up
    // a hill for the road bonus alone. Default 0.0 (disabled, stock pathing);
    // the bot module's playerbot.conf sets 1.0:
    //   Pathfinding.SlopeCoefficient = 1.0
    float slopeCoef = sWorld->getFloatConfig(CONFIG_PATHFINDING_SLOPE_COEFFICIENT);
    _filter.SetSlopeCoefficient(slopeCoef);

    // Map-type gate: dungeon/raid instances have spurious "road" tags on
    // interior cobblestone (Stockades floor, Karazhan halls, etc.) that
    // were classified during P2 WMO extraction. Inside a dungeon, biasing
    // toward cobble polygons over plain stone produces bizarre routing
    // because the whole floor is "road". Battlegrounds are kept ENABLED
    // (Alterac Valley has real roads between graveyards/towers); arenas
    // are kept enabled but pathfinds there are tiny so it doesn't matter.
    if (_source && _source->GetMap()
        && (_source->GetMap()->IsDungeon() || _source->GetMap()->IsRaid()))
    {
        _filter.SetDisableRoadBonus(true);
    }

    UpdateFilter();
}

void PathGenerator::UpdateFilter()
{
    _filter.setIncludeFlags(_filter.getIncludeFlags() | _source->GetMap()->GetForceEnabledNavMeshFilterFlags());
    _filter.setExcludeFlags(_filter.getExcludeFlags() | _source->GetMap()->GetForceDisabledNavMeshFilterFlags());
    if (_avoidWater)
        _filter.setExcludeFlags(_filter.getExcludeFlags() | NAV_WATER);

    // allow creatures to cheat and use different movement types if they are moved
    // forcefully into terrain they can't normally move in
    if (Unit const* _sourceUnit = _source->ToUnit())
    {
        if (_sourceUnit->IsInWater() || _sourceUnit->IsUnderWater())
        {
            uint16 includedFlags = _filter.getIncludeFlags();
            includedFlags |= GetNavTerrain(_startPosition.x,
                                           _startPosition.y,
                                           _startPosition.z);

            _filter.setIncludeFlags(includedFlags);
        }

        if (Creature const* _sourceCreature = _source->ToCreature())
            if (_sourceCreature->IsInCombat() || _sourceCreature->IsInEvadeMode())
                _filter.setIncludeFlags(_filter.getIncludeFlags() | NAV_GROUND_STEEP);
    }
}

NavTerrainFlag PathGenerator::GetNavTerrain(float x, float y, float z) const
{
    LiquidData data;
    ZLiquidStatus liquidStatus = _source->GetMap()->GetLiquidStatus(_source->GetPhaseShift(), x, y, z, {}, &data, _source->GetCollisionHeight());
    if (liquidStatus == LIQUID_MAP_NO_WATER)
        return NAV_GROUND;

    if (data.type_flags.HasFlag(map_liquidHeaderTypeFlags::Water | map_liquidHeaderTypeFlags::Ocean))
        return NAV_WATER;

    if (data.type_flags.HasFlag(map_liquidHeaderTypeFlags::Magma | map_liquidHeaderTypeFlags::Slime))
        return NAV_MAGMA_SLIME;

    return NAV_GROUND;
}

bool PathGenerator::HaveTile(const G3D::Vector3& p) const
{
    int tx = -1, ty = -1;
    float point[VERTEX_SIZE] = {p.y, p.z, p.x};

    _navMesh->calcTileLoc(point, &tx, &ty);

    /// Workaround
    /// For some reason, often the tx and ty variables wont get a valid value
    /// Use this check to prevent getting negative tile coords and crashing on getTileAt
    if (tx < 0 || ty < 0)
        return false;

    return (_navMesh->getTileAt(tx, ty, 0) != nullptr);
}

uint32 PathGenerator::FixupCorridor(dtPolyRef* path, uint32 npath, uint32 maxPath, dtPolyRef const* visited, uint32 nvisited)
{
    int32 furthestPath = -1;
    int32 furthestVisited = -1;

    // Find furthest common polygon.
    for (int32 i = npath-1; i >= 0; --i)
    {
        bool found = false;
        for (int32 j = nvisited-1; j >= 0; --j)
        {
            if (path[i] == visited[j])
            {
                furthestPath = i;
                furthestVisited = j;
                found = true;
            }
        }
        if (found)
            break;
    }

    // If no intersection found just return current path.
    if (furthestPath == -1 || furthestVisited == -1)
        return npath;

    // Concatenate paths.

    // Adjust beginning of the buffer to include the visited.
    uint32 req = nvisited - furthestVisited;
    uint32 orig = uint32(furthestPath + 1) < npath ? furthestPath + 1 : npath;
    uint32 size = npath > orig ? npath - orig : 0;
    if (req + size > maxPath)
        size = maxPath-req;

    if (size)
        memmove(path + req, path + orig, size * sizeof(dtPolyRef));

    // Store visited
    for (uint32 i = 0; i < req; ++i)
        path[i] = visited[(nvisited - 1) - i];

    return req+size;
}

bool PathGenerator::GetSteerTarget(float const* startPos, float const* endPos,
                              float minTargetDist, dtPolyRef const* path, uint32 pathSize,
                              float* steerPos, unsigned char& steerPosFlag, dtPolyRef& steerPosRef, float& steerPosHeight)
{
    // Find steer target. Where a corridor crosses a stair on a tile seam, the straight path has several corners at one spot in plan
    // (one per floor height), and with three corners all three can lie within the slop of the walk: no target is found and the path
    // stops there, short of its end. Eight corners reach past the stack.
    static const uint32 MAX_STEER_POINTS = 8;
    float steerPath[MAX_STEER_POINTS*VERTEX_SIZE];
    unsigned char steerPathFlags[MAX_STEER_POINTS];
    dtPolyRef steerPathPolys[MAX_STEER_POINTS];
    uint32 nsteerPath = 0;
    dtStatus dtResult = _navMeshQuery->findStraightPath(startPos, endPos, path, pathSize,
                                                steerPath, steerPathFlags, steerPathPolys, (int*)&nsteerPath, MAX_STEER_POINTS);
    if (!nsteerPath || dtStatusFailed(dtResult))
        return false;

    // Find vertex far enough to steer to.
    uint32 ns = 0;
    while (ns < nsteerPath)
    {
        // Stop at Off-Mesh link or when point is further than slop away.
        if ((steerPathFlags[ns] & DT_STRAIGHTPATH_OFFMESH_CONNECTION) ||
            !InRangeYZX(&steerPath[ns*VERTEX_SIZE], startPos, minTargetDist, 1000.0f))
            break;
        ns++;
    }
    // Failed to find good point to steer to.
    if (ns >= nsteerPath)
        return false;

    dtVcopy(steerPos, &steerPath[ns*VERTEX_SIZE]);
    steerPosHeight = steerPos[1];
    steerPos[1] = startPos[1];  // keep Z value
    steerPosFlag = steerPathFlags[ns];
    steerPosRef = steerPathPolys[ns];

    return true;
}

dtStatus PathGenerator::FindSmoothPath(float const* startPos, float const* endPos,
                                     dtPolyRef const* polyPath, uint32 polyPathSize,
                                     float* smoothPath, int* smoothPathSize, uint32 maxSmoothPathSize)
{
    *smoothPathSize = 0;
    uint32 nsmoothPath = 0;
    // Track whether the smoother reached the destination, and whether it stopped
    // because a mid-corridor surface/height query failed (vs. a clean end / budget
    // exhaustion). A surface/height failure on a corridor that the poly search DID
    // find (e.g. across an off-mesh gangplank, or on a >74-poly route already
    // truncated by the poly cap) must NOT discard the partial smooth path — see the
    // partial-return logic after the loop.
    bool reachedEnd = false;
    bool surfaceFail = false;
    // True once the smoother has traversed an off-mesh connection (jump/bridge). The
    // partial-keep below is SCOPED to pure-navmesh corridors only: across an off-mesh
    // link the original DT_FAILURE behavior is preserved so the dungeon off-mesh-cross
    // logic (DungeonHonorCross / set_dungeon_cross) keeps handling the hop as before —
    // converting an off-mesh failure to a mid-gap partial strands the bot in the void
    // (regressed the Deadmines Gap-1 bridge: tank parked off-mesh at the z51 hole).
    bool sawOffMesh = false;

    dtPolyRef polys[MAX_PATH_LENGTH];
    memcpy(polys, polyPath, sizeof(dtPolyRef)*polyPathSize);
    uint32 npolys = polyPathSize;

    float iterPos[VERTEX_SIZE], targetPos[VERTEX_SIZE];

    if (polyPathSize > 1)
    {
        // Pick the closest points on poly border
        if (dtStatusFailed(_navMeshQuery->closestPointOnPolyBoundary(polys[0], startPos, iterPos)))
            return DT_FAILURE;

        if (dtStatusFailed(_navMeshQuery->closestPointOnPolyBoundary(polys[npolys - 1], endPos, targetPos)))
            return DT_FAILURE;
    }
    else
    {
        // Case where the path is on the same poly
        dtVcopy(iterPos, startPos);
        dtVcopy(targetPos, endPos);
    }

    dtVcopy(&smoothPath[nsmoothPath*VERTEX_SIZE], iterPos);
    nsmoothPath++;

    // The walk along the surface keeps to the polygons of the corridor. moveAlongSurface crosses into any neighbour the filter
    // passes, and getPolyHeight then reads the height of that neighbour, so a walk that strays off the corridor takes the height
    // of whatever floor it strayed onto. In Ragefire Chasm the ledge at the foot of the Oggleflint ramp borders the lava floor
    // 4 y below; in the Shadowfang Keep courtyard the stair up to the keep borders the yard floor that runs on under it, 4.5 y
    // lower. In both the walk dropped to the lower floor, the steer target pulled it back, and the path ran out of points on the
    // spot. The corridor (and with it which polygons a path may use) is the search's; the walk only follows it.
    CorridorSurfaceFilter surfaceFilter(_filter, polys, npolys);

    // Move towards target a small advancement at a time until target reached or
    // when ran out of memory to store the path.
    while (npolys && nsmoothPath < maxSmoothPathSize)
    {
        // Find location to steer towards.
        float steerPos[VERTEX_SIZE];
        unsigned char steerPosFlag;
        dtPolyRef steerPosRef = INVALID_POLYREF;
        float steerPosHeight = 0.0f;

        if (!GetSteerTarget(iterPos, targetPos, SMOOTH_PATH_SLOP, polys, npolys, steerPos, steerPosFlag, steerPosRef, steerPosHeight))
            break;

        bool endOfPath = (steerPosFlag & DT_STRAIGHTPATH_END) != 0;
        bool offMeshConnection = (steerPosFlag & DT_STRAIGHTPATH_OFFMESH_CONNECTION) != 0;

        // Find movement delta.
        float delta[VERTEX_SIZE];
        dtVsub(delta, steerPos, iterPos);
        float len = dtMathSqrtf(dtVdot(delta, delta));
        // Do not move past the steer target: not the end of the path or an off-mesh link, and not a corner either. A step scaled
        // up to SMOOTH_PATH_STEP_SIZE past a corner closer than that slides along the wall beyond it, the next step comes back past
        // it again, and the smoother never lands within SMOOTH_PATH_SLOP of it: the point budget runs out swinging between two
        // spots and the path fails (UBRS 2026-10-29 00:14, a corner 0.7 y past the bars of the Dragonspire Hall dais: every path
        // off the dais NoPath while Detour's corridor was 8 polys, two bots stranded up there; 4 y swings 153.9 <-> 157.9).
        if (len < SMOOTH_PATH_STEP_SIZE)
            len = 1.0f;
        else
            len = SMOOTH_PATH_STEP_SIZE / len;

        float moveTgt[VERTEX_SIZE];
        dtVmad(moveTgt, iterPos, delta, len);

        // Move
        float result[VERTEX_SIZE];
        const static uint32 MAX_VISIT_POLY = 16;
        dtPolyRef visited[MAX_VISIT_POLY];

        uint32 nvisited = 0;
        if (dtStatusFailed(_navMeshQuery->moveAlongSurface(polys[0], iterPos, moveTgt, &surfaceFilter, result, visited, (int*)&nvisited, MAX_VISIT_POLY)))
        {
            // Across an off-mesh hop, preserve the original discard-and-fail behavior
            // (the off-mesh-cross logic depends on it). On a PURE-navmesh corridor,
            // stop but KEEP the partial path built so far (handled after the loop)
            // rather than discarding a valid long route as a straight-line NOPATH.
            if (sawOffMesh)
                return DT_FAILURE;
            surfaceFail = true;
            break;
        }
        npolys = FixupCorridor(polys, npolys, _polyPathLimit, visited, nvisited);

        if (dtStatusFailed(_navMeshQuery->getPolyHeight(polys[0], result, &result[1])))
            TC_LOG_DEBUG("maps.mmaps", "Cannot find height at position X: {} Y: {} Z: {} for {}", result[2], result[0], result[1], _source->GetDebugInfo());
        result[1] += 0.5f;
        dtVcopy(iterPos, result);

        // An off-mesh link is reached by the link's own start height. steerPos carries the height the step started from, and on a
        // slope into the link the step ends more than 1 y off it: in the Wailing Caverns the walk stood on the start of a jump link,
        // never took it, and stepped back and forth beside it until the path ran out of points.
        float const linkStart[VERTEX_SIZE] = { steerPos[0], steerPosHeight, steerPos[2] };

        // Handle end of path and off-mesh links when close enough.
        if (endOfPath && InRangeYZX(iterPos, steerPos, SMOOTH_PATH_SLOP, 1.0f))
        {
            // Reached end of path.
            reachedEnd = true;
            dtVcopy(iterPos, targetPos);
            if (nsmoothPath < maxSmoothPathSize)
            {
                dtVcopy(&smoothPath[nsmoothPath*VERTEX_SIZE], iterPos);
                nsmoothPath++;
            }
            break;
        }
        else if (offMeshConnection && InRangeYZX(iterPos, linkStart, SMOOTH_PATH_SLOP, 1.0f))
        {
            sawOffMesh = true;
            // Advance the path up to and over the off-mesh connection.
            dtPolyRef prevRef = INVALID_POLYREF;
            dtPolyRef polyRef = polys[0];
            uint32 npos = 0;
            while (npos < npolys && polyRef != steerPosRef)
            {
                prevRef = polyRef;
                polyRef = polys[npos];
                npos++;
            }

            for (uint32 i = npos; i < npolys; ++i)
                polys[i-npos] = polys[i];

            npolys -= npos;

            // Handle the connection.
            float connectionStartPos[VERTEX_SIZE], connectionEndPos[VERTEX_SIZE];
            if (dtStatusSucceed(_navMesh->getOffMeshConnectionPolyEndPoints(prevRef, polyRef, connectionStartPos, connectionEndPos)))
            {
                // Record the FIRST off-mesh crossing's landing point so movement
                // steppers can honor the hop regardless of its span (short bridges
                // were missed by length heuristics). connectionEndPos is the
                // authoritative far endpoint in Detour (y,z,x) order; store it in
                // game (x,y,z). A world position, immune to later path dedupe.
                if (!_pathTraversesOffMesh)
                {
                    _pathTraversesOffMesh = true;
                    _firstOffMeshLanding = G3D::Vector3(connectionEndPos[2], connectionEndPos[0], connectionEndPos[1]);
                }
                if (nsmoothPath < maxSmoothPathSize)
                {
                    dtVcopy(&smoothPath[nsmoothPath*VERTEX_SIZE], connectionStartPos);
                    nsmoothPath++;
                }
                // Move position at the other side of the off-mesh link.
                dtVcopy(iterPos, connectionEndPos);
                // getPolyHeight just past the off-mesh link does a poly-containment
                // test that float-precision-FAILS when connectionEndPos (the navmesh-
                // authoritative far endpoint) lands on the landing poly's EDGE. The old
                // code returned DT_FAILURE here, discarding the ENTIRE route so a path
                // CROSSING this off-mesh always NOPATH'd and the bot wedged on the near
                // side (the Deadmines harbor bridge to Admiral Ripsnarl). Recover the SAME way the raycast branch does (clamp to
                // poly boundary on a height miss) and CONTINUE the crossing natively onto
                // the landing poly (solid ground, never the void). SAFE for the Gap-1
                // bridge: its off-mesh getPolyHeight SUCCEEDS, so this branch never fires
                // there (verified across Gap-1 runs — clamp count stayed 0).
                if (dtStatusFailed(_navMeshQuery->getPolyHeight(polys[0], iterPos, &iterPos[1])))
                    _navMeshQuery->closestPointOnPolyBoundary(polys[0], iterPos, iterPos);
                iterPos[1] += 0.5f;
            }
        }
        else if (!endOfPath && !offMeshConnection && steerPosRef != INVALID_POLYREF && steerPosRef != polys[0])
        {
            // The walk came back to where it stood a few steps ago while the corner it steers to opens into a polygon further on:
            // the corridor runs along the edge it should cross, and the walk slides along that edge without entering the next
            // polygon. Where a corridor follows a tile seam between two floors (Shadowfang Keep, the stair from the cells up to
            // the ledge: the polygons on either side of the seam lie 3-5 y apart), the corner is reached in plan, the walk stays on
            // its own floor, and the next steer target is the corner it came from; the walk swung between two corners 1.3 y apart
            // until the path ran out of points, and every path from the cells up to the ledge was NoPath although the corridor
            // reached the ledge. The corridor says the corner leads into that polygon, so the walk drops the swing it made and
            // goes on from that polygon.
            uint32 back = nsmoothPath;
            uint32 const lowest = nsmoothPath > 6 ? nsmoothPath - 6 : 0;
            while (back > lowest && !InRangeYZX(&smoothPath[(back - 1) * VERTEX_SIZE], iterPos, SMOOTH_PATH_SLOP, 1000.0f))
                --back;
            uint32 ahead = 1;
            while (ahead < npolys && polys[ahead] != steerPosRef)
                ++ahead;
            if (back > lowest && ahead < npolys)
            {
                for (uint32 i = ahead; i < npolys; ++i)
                    polys[i - ahead] = polys[i];
                npolys -= ahead;
                float onPoly[VERTEX_SIZE];
                if (dtStatusSucceed(_navMeshQuery->closestPointOnPoly(polys[0], iterPos, onPoly, nullptr)))
                {
                    dtVcopy(iterPos, onPoly);
                    iterPos[1] += 0.5f;
                }
                // Keep the point the swing started from, drop the swing itself.
                nsmoothPath = back;
            }
        }

        // Store results.
        if (nsmoothPath < maxSmoothPathSize)
        {
            dtVcopy(&smoothPath[nsmoothPath*VERTEX_SIZE], iterPos);
            nsmoothPath++;
        }
    }

    *smoothPathSize = nsmoothPath;

    if (nsmoothPath >= maxSmoothPathSize)
    {
        // Point budget exhausted. Historically this returned DT_FAILURE
        // unconditionally ("most likely a loop"), which also discarded
        // every legitimately LONG corridor: the walker advances
        // SMOOTH_PATH_STEP_SIZE (4y) per stored point, so any valid path
        // longer than ~292y (74 points) was thrown away wholesale and the
        // caller fell back to a straight-line shortcut flagged NOPATH —
        // even though the poly corridor was fine and findStraightPath
        // routes it (observed: Warsong Gulch spawn -> enemy flag stand,
        // Undercity walkway corridors).
        //
        // Distinguish the two cases by net progress: a steering loop
        // oscillates near its origin; a long corridor displaces the
        // walker far from the start. Keep the partial path when real
        // progress was made — trimming the last point so the caller's
        // `pointCount >= _pointPathLimit` branch doesn't replace the
        // result with a shortcut — and let movement re-path from the
        // partial end as with any other incomplete path.
        float disp[VERTEX_SIZE];
        dtVsub(disp, iterPos, smoothPath);   // smoothPath[0..2] = start point
        const float minProgress = 4.0f * SMOOTH_PATH_STEP_SIZE;
        if (dtVdot(disp, disp) > minProgress * minProgress)
        {
            *smoothPathSize = nsmoothPath - 1;
            return DT_SUCCESS;
        }
        return DT_FAILURE;
    }

    // A mid-corridor surface/height query failed (moveAlongSurface / getPolyHeight)
    // BEFORE the budget was hit and WITHOUT reaching the destination. The old code
    // returned DT_FAILURE here, discarding a partial smooth path that had made real
    // progress; BuildPointPath then fell back to a straight-line shortcut flagged
    // NOPATH and the bot wedged — observed on the Deadmines foundry->harbor->ship
    // corridor (>74 polys, so the poly path is already truncated and the smoother
    // stops partway up the gangplank). Keep the partial as PARTIAL_RESULT when real
    // net progress was made so BuildPointPath marks it INCOMPLETE and movement
    // advances to the partial end and re-paths (incremental, like a player walking a
    // long route). Clean ends and steering-loop breaks are unaffected.
    if (surfaceFail && !reachedEnd && nsmoothPath >= 2)
    {
        float disp[VERTEX_SIZE];
        dtVsub(disp, iterPos, smoothPath);   // smoothPath[0..2] = start point
        const float minProgress = 4.0f * SMOOTH_PATH_STEP_SIZE;
        if (dtVdot(disp, disp) > minProgress * minProgress)
            return DT_SUCCESS | DT_PARTIAL_RESULT;
    }

    return DT_SUCCESS;
}

bool PathGenerator::InRangeYZX(float const* v1, float const* v2, float r, float h) const
{
    const float dx = v2[0] - v1[0];
    const float dy = v2[1] - v1[1]; // elevation
    const float dz = v2[2] - v1[2];
    return (dx * dx + dz * dz) < r * r && fabsf(dy) < h;
}

bool PathGenerator::InRange(G3D::Vector3 const& p1, G3D::Vector3 const& p2, float r, float h) const
{
    G3D::Vector3 d = p1 - p2;
    return (d.x * d.x + d.y * d.y) < r * r && fabsf(d.z) < h;
}

float PathGenerator::Dist3DSqr(G3D::Vector3 const& p1, G3D::Vector3 const& p2) const
{
    return (p1 - p2).squaredLength();
}

float PathGenerator::GetPathLength() const
{
    float length = 0.0f;
    for (std::size_t i = 0; i + 1 < _pathPoints.size(); ++i)    // no points (the path was never built): no length
        length += (_pathPoints[i + 1] - _pathPoints[i]).length();

    return length;
}

void PathGenerator::ShortenPathUntilDist(G3D::Vector3 const& target, float dist)
{
    if (GetPathType() == PATHFIND_BLANK || _pathPoints.size() < 2)
    {
        TC_LOG_ERROR("maps.mmaps", "PathGenerator::ReducePathLengthByDist called before path was successfully built");
        return;
    }

    float const distSq = dist * dist;

    // the first point of the path must be outside the specified range
    // (this should have really been checked by the caller...)
    if ((_pathPoints[0] - target).squaredLength() < distSq)
        return;

    // check if we even need to do anything
    if ((*_pathPoints.rbegin() - target).squaredLength() >= distSq)
        return;

    size_t i = _pathPoints.size()-1;
    float x, y, z, collisionHeight = _source->GetCollisionHeight();
    // find the first i s.t.:
    //  - _pathPoints[i] is still too close
    //  - _pathPoints[i-1] is too far away
    // => the end point is somewhere on the line between the two
    while (1)
    {
        // we know that pathPoints[i] is too close already (from the previous iteration)
        if ((_pathPoints[i-1] - target).squaredLength() >= distSq)
            break; // bingo!

        // check if the shortened path is still in LoS with the target
        _source->GetHitSpherePointFor({ _pathPoints[i - 1].x, _pathPoints[i - 1].y, _pathPoints[i - 1].z + collisionHeight }, x, y, z);
        if (!_source->GetMap()->isInLineOfSight(_source->GetPhaseShift(), x, y, z, _pathPoints[i - 1].x, _pathPoints[i - 1].y, _pathPoints[i - 1].z + collisionHeight, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
        {
            // whenver we find a point that is not in LoS anymore, simply use last valid path
            _pathPoints.resize(i + 1);
            return;
        }

        if (!--i)
        {
            // no point found that fulfills the condition
            _pathPoints[0] = _pathPoints[1];
            _pathPoints.resize(2);
            return;
        }
    }

    // ok, _pathPoints[i] is too close, _pathPoints[i-1] is not, so our target point is somewhere between the two...
    //   ... settle for a guesstimate since i'm not confident in doing trig on every chase motion tick...
    // (@todo review this)
    _pathPoints[i] += (_pathPoints[i - 1] - _pathPoints[i]).direction() * (dist - (_pathPoints[i] - target).length());
    // the new end can land on _pathPoints[i - 1]; a segment shorter than 0.1 y makes _checkPathLengths() reject the spline
    if (i >= 2 && (_pathPoints[i] - _pathPoints[i - 1]).squaredLength() < 0.01f)
        --i;
    _pathPoints.resize(i+1);
}

bool PathGenerator::IsInvalidDestinationZ(WorldObject const* target) const
{
    return (target->GetPositionZ() - GetActualEndPosition().z) > 5.0f;
}

void PathGenerator::AddFarFromPolyFlags(bool startFarFromPoly, bool endFarFromPoly)
{
    if (startFarFromPoly)
        _type = PathType(_type | PATHFIND_FARFROMPOLY_START);
    if (endFarFromPoly)
        _type = PathType(_type | PATHFIND_FARFROMPOLY_END);
}
