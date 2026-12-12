// PlayerbotMovement.cpp
//
// See PlayerbotMovement.h for the contract.

#include "PlayerbotMovement.h"

#include "Map.h"
#include "MapDefines.h"
#include "MapManager.h"
#include "MMapManager.h"
#include "MMapDefines.h"
#include "FollowMovementGenerator.h"
#include "Group.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "MoveSplineInit.h"
#include "MovementPackets.h"
#include "Opcodes.h"
#include "Object.h"
#include "ObjectAccessor.h"
#include "PathGenerator.h"
#include "PhasingHandler.h"
#include "Player.h"
#include "Unit.h"
#include "DB2Stores.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "VMapDefinitions.h"
#include "Log.h"
#include "Config.h"
#include "GameTime.h"
#include "Random.h"
#include <limits>
#include "Fleet/CityLayer.h"
#include "BotSwim.h"
#include <unordered_map>

#include "DetourCommon.h"
#include "DetourNavMeshQuery.h"

#include <G3D/Vector3.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <mutex>
#include <optional>
#include <vector>

#ifdef _MSC_VER
#include <windows.h>   // EXCEPTION_EXECUTE_HANDLER for SehSafeCalculatePath
#endif

namespace Playerbot::BotMovement {

LiquidPolicy (*g_LiquidPathPolicy)(Player* p) = nullptr;

namespace {

// Same threshold BotSetupPipeline used (audit 2026-05-17 found 'Howling Fjord
// (Valgarde)' at Z=205 — 130y above ground; bots spawned on a cliff with no
// navmesh under their feet and emitted ~60k path-fail telemetry lines).
constexpr float kTeleportZSnapThresholdY = 50.0f;

// Distance above the queried ground that we drop the bot when snapping —
// matches the 2y lift BotSetupPipeline used so unit collision height never
// places the bot half-inside terrain on the first frame.
constexpr float kGroundLiftY = 2.0f;

} // namespace

// ---- SehSafeCalculatePath ---------------------------------------------------

// The guarded bodies. An SEH frame cannot hold objects with destructors, so the
// navmesh read lock is taken by the public wrappers further down.
namespace {
#ifdef _MSC_VER
bool CalculatePathGuarded(PathGenerator& path, float x, float y, float z) noexcept
{
    __try
    {
        return path.CalculatePath(x, y, z, /*forceDest=*/false);
    }
    // TC ASSERT/ABORT (EXCEPTION_ASSERTION_FAILURE) means corrupt state —
    // let it reach the crash handler for a dump at the fault site instead
    // of masking it as a failed path (same policy as SehSafeMapUpdate).
    __except (GetExceptionCode() == EXCEPTION_ASSERTION_FAILURE
              ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

bool CalculatePathFromGuarded(PathGenerator& path, float sx, float sy, float sz, float x, float y, float z) noexcept
{
    __try
    {
        return path.CalculatePath(sx, sy, sz, x, y, z, /*forceDest=*/false);
    }
    __except (GetExceptionCode() == EXCEPTION_ASSERTION_FAILURE
              ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

int NearestPolyProbeGuarded(void const* query, float const* detourPt,
                            float const* extents, void const* filter,
                            float* nearestOut) noexcept
{
    __try
    {
        dtPolyRef ref = 0;
        static_cast<dtNavMeshQuery const*>(query)->findNearestPoly(
            detourPt, extents, static_cast<dtQueryFilter const*>(filter),
            &ref, nearestOut);
        return ref ? 1 : 0;
    }
    __except (GetExceptionCode() == EXCEPTION_ASSERTION_FAILURE
              ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER)
    {
        return -1;
    }
}
#else
bool CalculatePathGuarded(PathGenerator& path, float x, float y, float z) noexcept
{
    return path.CalculatePath(x, y, z, /*forceDest=*/false);
}

bool CalculatePathFromGuarded(PathGenerator& path, float sx, float sy, float sz, float x, float y, float z) noexcept
{
    return path.CalculatePath(sx, sy, sz, x, y, z, /*forceDest=*/false);
}

// Non-MSVC platforms have no SEH; run the probe directly. Mirrors the
// _MSC_VER branch above minus the __try/__except guard.
int NearestPolyProbeGuarded(void const* query, float const* detourPt,
                            float const* extents, void const* filter,
                            float* nearestOut) noexcept
{
    dtPolyRef ref = 0;
    static_cast<dtNavMeshQuery const*>(query)->findNearestPoly(
        detourPt, extents, static_cast<dtQueryFilter const*>(filter),
        &ref, nearestOut);
    return ref ? 1 : 0;
}
#endif

// A thread with its own navmesh queries (a bot logic thread, or a same-map
// split snapshot build) holds the navmesh read lock for the whole search, so
// a map thread cannot add or remove a tile under it (MMAP::NavMeshReadLock).
// Map and world thread searches take no lock, as before.
struct ReadLockIfOwnQueries
{
    std::optional<MMAP::NavMeshReadLock> lock;
    ReadLockIfOwnQueries()
    {
        if (MMAP::ScopedThreadNavMeshQuery::Active())
            lock.emplace();
    }
};
} // namespace

bool SehSafeCalculatePath(PathGenerator& path, float x, float y, float z) noexcept
{
    ReadLockIfOwnQueries const lock;
    return CalculatePathGuarded(path, x, y, z);
}

bool SehSafeCalculatePathFrom(PathGenerator& path, float sx, float sy, float sz, float x, float y, float z) noexcept
{
    ReadLockIfOwnQueries const lock;
    return CalculatePathFromGuarded(path, sx, sy, sz, x, y, z);
}

int SehSafeNearestPolyProbe(void const* query, float const* detourPt,
                            float const* extents, void const* filter,
                            float* nearestOut) noexcept
{
    ReadLockIfOwnQueries const lock;
    return NearestPolyProbeGuarded(query, detourPt, extents, filter, nearestOut);
}

// ---- MeshIslandExit ----------------------------------------------------------

namespace {
bool RefIn(dtPolyRef const* refs, int n, dtPolyRef r) noexcept
{
    for (int i = 0; i < n; ++i)
        if (refs[i] == r)
            return true;
    return false;
}

// The polygons linked to `start` (links of any kind, off-mesh connections too), breadth first, at most `cap` of them in `seen`.
// A region that reaches `cap` is no scrap; the search stops there. Plain data only: it runs inside the SEH frame of
// IslandExitGuarded.
int FloodRegion(dtNavMesh const* nav, dtQueryFilter const* filter, dtPolyRef start, dtPolyRef* seen, int cap) noexcept
{
    int n = 0, head = 0;
    seen[n++] = start;
    while (head < n)
    {
        dtPolyRef const ref = seen[head++];
        dtMeshTile const* tile = nullptr;
        dtPoly const* poly = nullptr;
        if (dtStatusFailed(nav->getTileAndPolyByRef(ref, &tile, &poly)))
            continue;
        for (unsigned int i = poly->firstLink; i != DT_NULL_LINK; i = tile->links[i].next)
        {
            dtPolyRef const nref = tile->links[i].ref;
            if (!nref || RefIn(seen, n, nref))
                continue;
            dtMeshTile const* ntile = nullptr;
            dtPoly const* npoly = nullptr;
            if (dtStatusFailed(nav->getTileAndPolyByRef(nref, &ntile, &npoly)) || !filter->passFilter(nref, ntile, npoly))
                continue;
            if (n >= cap)
                return n;
            seen[n++] = nref;
        }
    }
    return n;
}

// 1: the bot at `pos` (Detour order) stands on a scrap of mesh, and `exitOut` holds a point 1 y inside the nearest polygon of a
// region of at least kMeshIslandPolys polygons (at most maxYd away on the level, 6 y up or down). 2: on a scrap, no such region
// in reach. 0: not on a scrap.
int IslandExitSearch(void const* queryV, void const* floodV, void const* standV, float const* pos, float maxYd, float* exitOut,
                     int* islandPolys) noexcept
{
    auto const* q = static_cast<dtNavMeshQuery const*>(queryV);
    auto const* flood = static_cast<dtQueryFilter const*>(floodV);
    auto const* stand = static_cast<dtQueryFilter const*>(standV);
    dtNavMesh const* nav = q->getAttachedNavMesh();
    if (!nav)
        return 0;
    float const ext[3] = { 1.5f, 3.0f, 1.5f };
    float snapped[3];
    dtPolyRef start = 0;
    if (dtStatusFailed(q->findNearestPoly(pos, ext, flood, &start, snapped)) || !start)
        return 0;
    dtPolyRef island[kMeshIslandPolys];
    int const n = FloodRegion(nav, flood, start, island, kMeshIslandPolys);
    if (n >= kMeshIslandPolys)
        return 0;
    *islandPolys = n;
    constexpr float kClimbYd = 6.0f;
    constexpr int kNear = 128;
    float const box[3] = { maxYd, kClimbYd, maxYd };
    dtPolyRef nearRefs[kNear];
    int nc = 0;
    if (dtStatusFailed(q->queryPolygons(pos, box, stand, nearRefs, &nc, kNear)))
        return 2;
    constexpr int kRejectCap = kMeshIslandPolys * 4;
    dtPolyRef rejected[kRejectCap];   // other scraps met on the way
    int nr = 0;
    for (int tries = 0; tries < 8; ++tries)   // a slope can hold several scraps between him and the floor
    {
        int best = -1;
        float bestD2 = maxYd * maxYd;
        float bp[3] = { 0.f, 0.f, 0.f };
        for (int i = 0; i < nc; ++i)
        {
            if (RefIn(island, n, nearRefs[i]) || RefIn(rejected, nr, nearRefs[i]))
                continue;
            float cp[3];
            if (dtStatusFailed(q->closestPointOnPoly(nearRefs[i], pos, cp, nullptr)))
                continue;
            if (std::fabs(cp[1] - pos[1]) > kClimbYd)
                continue;
            float const d2 = (cp[0] - pos[0]) * (cp[0] - pos[0]) + (cp[2] - pos[2]) * (cp[2] - pos[2]);
            if (d2 < bestD2)
            {
                bestD2 = d2;
                best = i;
                dtVcopy(bp, cp);
            }
        }
        if (best < 0)
            return 2;
        dtPolyRef region[kMeshIslandPolys];
        int const rn = FloodRegion(nav, flood, nearRefs[best], region, kMeshIslandPolys);
        if (rn >= kMeshIslandPolys)
        {
            // That region's polygon is under his feet as well (two layers of mesh within a yard): he stands on the floor, and the
            // scrap is only the polygon Detour picked first. rol_full af63 (23 Nov): "walks 0.0 y off it" at (1525.9,167.3,64.2).
            if (bestD2 < 0.5f * 0.5f && std::fabs(bp[1] - pos[1]) < 1.5f)
                return 0;
            // 1 y past the edge into that polygon, so the bot ends standing on it and not on the seam it shares with the scrap.
            float const d = std::sqrt(bestD2);
            float in[3] = { bp[0], bp[1], bp[2] };
            if (d > 0.01f)
            {
                in[0] += (bp[0] - pos[0]) / d;
                in[2] += (bp[2] - pos[2]) / d;
            }
            if (dtStatusFailed(q->closestPointOnPoly(nearRefs[best], in, exitOut, nullptr)))
                dtVcopy(exitOut, bp);
            return 1;
        }
        for (int j = 0; j < rn && nr < kRejectCap; ++j)
            rejected[nr++] = region[j];
    }
    return 2;
}

#ifdef _MSC_VER
int IslandExitGuarded(void const* query, void const* flood, void const* stand, float const* pos, float maxYd, float* exitOut,
                      int* islandPolys) noexcept
{
    __try
    {
        return IslandExitSearch(query, flood, stand, pos, maxYd, exitOut, islandPolys);
    }
    __except (GetExceptionCode() == EXCEPTION_ASSERTION_FAILURE
              ? EXCEPTION_CONTINUE_SEARCH : EXCEPTION_EXECUTE_HANDLER)
    {
        return -1;
    }
}
#else
int IslandExitGuarded(void const* query, void const* flood, void const* stand, float const* pos, float maxYd, float* exitOut,
                      int* islandPolys) noexcept
{
    return IslandExitSearch(query, flood, stand, pos, maxYd, exitOut, islandPolys);
}
#endif
} // namespace

bool MeshIslandExit(Player* p, float maxYd, Position& out, int* islandPolys)
{
    if (!p || !p->IsInWorld() || !p->IsAlive() || p->GetTransport() || p->GetVehicle() || p->IsFlying() || p->IsInWater())
        return false;
    Map* m = p->GetMap();
    if (!m)
        return false;
    float const x = p->GetPositionX(), y = p->GetPositionY(), z = p->GetPositionZ();
    if (!EnsureGridForQuery(m, x, y))
        return false;
    uint32 const terrainMapId = PhasingHandler::GetTerrainMapId(p->GetPhaseShift(), p->GetMapId(), m->GetTerrain(), x, y);
    dtNavMeshQuery const* query = MMAP::MMapManager::instance()->GetNavMeshQuery(terrainMapId, p->GetMapId(), p->GetInstanceId());
    if (!query)
        return false;
    // Linked is linked, whatever the ground: a patch of floor beside a pool is no scrap. The step itself ends on dry footing.
    dtQueryFilter flood;
    flood.setIncludeFlags(0xFFFF);
    flood.setExcludeFlags(0);
    dtQueryFilter stand;
    stand.setIncludeFlags(NAV_GROUND | NAV_GROUND_STEEP | NAV_ROAD);
    stand.setExcludeFlags(0);
    float const pos[3] = { y, z, x };
    float exitPt[3] = { 0.f, 0.f, 0.f };
    int polys = 0;
    int found = 0;
    {
        ReadLockIfOwnQueries const lock;
        found = IslandExitGuarded(query, &flood, &stand, pos, maxYd, exitPt, &polys);
    }
    if (found <= 0)
        return false;
    float const ex = found == 1 ? exitPt[2] : x, ey = found == 1 ? exitPt[0] : y, ez = found == 1 ? exitPt[1] : z;
    // Why a scrap was found and no step taken, once per bot per 10 s: the step is the data to look at.
    auto refused = [&](char const* why)
    {
        static std::mutex s_mu;
        static std::unordered_map<uint64, uint32> s_at;
        uint32 const now = GameTime::GetGameTimeMS();
        std::lock_guard<std::mutex> lk(s_mu);
        uint32& at = s_at[p->GetGUID().GetCounter()];
        if (at != 0 && now - at < 10000u)
            return false;
        at = now ? now : 1u;
        TC_LOG_INFO("playerbot.v2", "[mesh_scrap] {} on a scrap of navmesh ({} polygons) at ({:.1f},{:.1f},{:.1f}) map {}: no step to ({:.1f},{:.1f},{:.1f}): {}",
                    p->GetName(), polys, x, y, z, p->GetMapId(), ex, ey, ez, why);
        return false;
    };
    if (found != 1)
        return refused("no larger region within reach");
    // He walks it: nothing in the way, and ground under every yard of it with no step over 2.5 y (no ledge, no hole).
    if (!LineIsClear(p, x, y, z + 1.5f, ex, ey, ez + 1.5f))
        return refused("the line is blocked");
    int const steps = std::max(1, int(std::ceil(std::hypot(ex - x, ey - y))));
    float prev = z;
    for (int i = 1; i <= steps; ++i)
    {
        float const t = float(i) / float(steps);
        float g = 0.f;
        if (!ProbeGround(p, x + (ex - x) * t, y + (ey - y) * t, z + (ez - z) * t, g))
            return refused("no ground under the step");
        if (std::fabs(g - prev) > 2.5f)
            return refused("a ledge in the step");
        prev = g;
    }
    out.Relocate(ex, ey, ez);
    if (islandPolys)
        *islandPolys = polys;
    return true;
}

// ---- SnapToGround -----------------------------------------------------------

static bool JudgeGridBelow(Map* m, Player* p, float x, float y, float zHint, float& g);

bool SnapToGround(Player* p, float x, float y, float& z)
{
    if (!p)
        return false;

    Map* m = p->GetMap();
    if (!m)
        return false;

    // Pre-load the destination grid. UpdateAllowedPositionZ samples vmap
    // through the local grid; if the grid hasn't streamed in yet the
    // sampler returns INVALID_HEIGHT and we'd silently keep the bad Z.
    // LoadGrid is a no-op when the grid is already resident. From a bot logic thread or a same-map split build the load goes to
    // the world thread (EnsureGridForQuery): loading a grid there adds creatures and tiles while the map threads read them.
    if (!EnsureGridForQuery(m, x, y))
        return false;

    float const original = z;

    // Every step below can end on the terrain grid far under a floating floor: Map::GetHeight bounds only its vmap probe, and with no
    // model under (x, y) it returns the grid's height however far below (Hall of Thanes: the floor at z 500, the grid at 0). Where the
    // navmesh has a walkable surface at the asked level, that surface is the ground: hot_faldrim (0.1.26 RC8) sent the tank's advance
    // steps to z 0, Detour found no polygon there, and the group stood 50-60 s twice while the tank refused the same step.
    // In a dungeon the same holds for a grid a few yards under a floor model (JudgeGridBelow, as GroundZ judges it): the floor beside
    // the gap is the ground, and grid with no walkable polygon on it is none; the asked height stays. Shadowfang Keep (bug 652, sfk652
    // r9): GroundZ refused that filler, and move_to's SnapToGround right after put the goal back on it. The hunter's steps back went to
    // 73.8-77.2 under the floors ("[move_detour] Scnhunter refused a step to (-193.6,2148.6,77.2): behind a wall").
    auto const far_below = [&](float found)
    {
        constexpr float kMaxDownwardSnapY = 40.0f;   // GroundZ's search depth
        if (found >= original - kMaxDownwardSnapY)
        {
            float g = found;
            if (!JudgeGridBelow(m, p, x, y, original, g))
            {
                z = original;
                return true;
            }
            if (g == found)
                return false;
            z = g;
            return true;
        }
        Position np;
        if (!NearestNavPoint(p, x, y, original, 3.0f, 6.0f, np))
            return false;
        z = np.GetPositionZ();
        return true;
    };

    // Step 1: UpdateAllowedPositionZ — same vmap/mmap composite TC uses
    // in Player::SetPosition. Wrap in try/catch because BIH::subdivide
    // throws "invalid node overlap" during dynamic GO churn (BG flags,
    // doors); crash 2026-05-13.
    try
    {
        p->UpdateAllowedPositionZ(x, y, z);
    }
    catch (std::exception const& e)
    {
        TC_LOG_WARN("playerbot.v2",
            "[BotMovement::SnapToGround] {} BIH exception at ({:.1f},{:.1f}): {}",
            p->GetName(), x, y, e.what());
        z = original;
    }
    catch (...)
    {
        z = original;
    }

    // UpdateAllowedPositionZ returns the input unchanged when it can't
    // find any ground/water. Detect that and fall through to the explicit
    // probes; otherwise we're done.
    if (std::fabs(z - original) > 0.05f)
    {
        far_below(z);
        return true;
    }

    // Step 2: GetWaterOrGroundLevel — swim-aware lookup with the player's
    // collision height accounted for. Best for shoreline / waterfall cases
    // where UpdateAllowedPositionZ picked the wrong surface.
    float ground = INVALID_HEIGHT;
    float const wog = m->GetWaterOrGroundLevel(p->GetPhaseShift(), x, y, original,
                                               &ground, /*swim*/ false);
    if (wog > INVALID_HEIGHT)
    {
        if (!far_below(wog))
            z = wog;
        return true;
    }

    // Step 3: top-down vmap probe. Last resort — finds any walkable
    // surface under (x, y, MAX_HEIGHT). If this returns INVALID_HEIGHT
    // there's genuinely no ground at this XY (off-map, hole in mesh).
    float const topdown = m->GetHeight(p->GetPhaseShift(), x, y, MAX_HEIGHT,
                                       /*vmap*/ true);
    if (topdown > INVALID_HEIGHT)
    {
        // Reject top-down results that are far ABOVE the input z. The
        // input z is often a player's actual in-game position (group
        // member, nearby creature) and is already valid. A large upward
        // result means the probe found outdoor terrain sitting above a
        // dungeon room — e.g., the Westfall hillside at z≈358 above the
        // Deadmines floor at z≈62. Accepting it corrupts the pathfinder
        // destination so that both src and dst map to the same entrance
        // poly, producing a perpetually-incomplete stub path and
        // [move_blocked] for every follow attempt.
        // 30y is generous: legitimate SnapToGround use cases only need a
        // few yards of upward correction; a 30y buried floor also corrects.
        constexpr float kMaxUpwardSnapY = 30.0f;
        if (topdown <= original + kMaxUpwardSnapY)
        {
            if (!far_below(topdown))
                z = topdown;
            return true;
        }
        // Outdoor terrain far above a dungeon — keep the caller's z.
        z = original;
        return false;
    }

    // No surface found. Restore the input so the caller can decide what
    // to do (refuse the move, log, retry with a different XY).
    z = original;
    return false;
}

// ---- GroundZ ----------------------------------------------------------------

// A height Map::GetHeight took from the terrain grid (no model under the probe) that lies below the caller's z, on a dungeon map. Under a
// dungeon's buildings the grid is filler, not ground: where the probe falls through a gap in the floor model it hands back the grid however
// near it lies.
//  - The floor beside the gap. Shadowfang Keep (map 33, bug 652): Rethilgore's room floor is a model at z 81.18 over the grid at 77.21,
//    and the model has gaps (by the lever at -246.0,2130.7; at -234.2,2138.6). The navmesh there has both layers, joined by a walk
//    route, so a move target at a gap that came back on the grid ("[ground] Scnhunter move_to z hint=80.3 ground=77.2") walked the
//    group down under the room, where it stood and fought below the boss. Where the navmesh has a walkable surface within a step of the
//    asked z and a few yards across, that surface is the floor nearest the hint, and its height is the answer: the path to (x, y) at that
//    height ends on the floor beside the gap, not on the layer under it.
//  - No floor at the asked level: the grid is ground only where the navmesh has a walkable polygon on it (a passage whose floor is the
//    grid itself: Shadowfang Keep's corridor at 77.0). Anywhere else it is filler under the building or a layer mmap_closed_area closed.
//    SM Library (map 189, the hall floor at z 18.5 over a grid at 0): move targets at the edge of the entrance hall's open middle came
//    back at z 0 ("[ground] Scnmage move_to z hint=18.6 ground=0.0", smlibrary_loksey 0.1.28h), and in 0.1.28g the tank and the priest
//    stood at z 0.0 under the floor for ten minutes while the navmesh there lies at z 19-21. Until sfk652 r9 a grid less than 6 y down
//    was taken as a step or a stair, which sent bots under Shadowfang Keep's floors ("[ground] Scnpriest move_to z hint=79.8
//    ground=73.9", "[ground] Scnrogue move_to z hint=78.7 ground=77.2", the hunter's [raid_los] step to 75.2 and its 5 s at 73.8, r8).
//  - Filler near the asked height, or above it: a step asked at the bot's own height from a lower floor. Shadowfang Keep (sfk652 r10
//    run 2): the priest in the corridor at 76.9 asked for (-204.8, 2113.5) at 76.9 (combat:opener_approach); there the hall floor is
//    a model at 81.06 over the grid at 75.2. The grid answer was within a step of the hint, taken as ground, and the path's last point
//    went onto it (PathGenerator's NormalizePath settles each point with UpdateAllowedPositionZ, which finds the grid under an asked
//    point that lies under the floor model): the priest stood at 75.2, and the tank's [tank_sight] then walked the fight down to her.
//    Grid with no walkable polygon on it is filler however near the hint it lies; the ground is then the navmesh floor over it near
//    the asked height (closed layers have no walkable flag and are never found).
// False when `g` is that filler and no ground at all; otherwise true, with `g` moved up to the floor at the asked level where there is one.
// The same judgement serves a still bot's fall (HoverGap): over a gap in a floor model it does not fall to the grid.
static bool JudgeGridBelow(Map* m, Player* p, float x, float y, float zHint, float& g)
{
    constexpr float kStepDown = 1.5f;         // less below the hint than this is the ground under the asked spot
    constexpr float kFloorAcross = 3.0f;      // how far beside the gap the floor may lie (the SFK gaps are 1-2 y from the floor's edge)
    constexpr float kFloorUpDown = 2.0f;      // and how far above or below the asked z: the layer under the floor stays out of the box
    constexpr float kOnGrid = 1.0f;           // a walkable polygon this near the grid's height at (x, y) makes the grid the ground
    constexpr float kFloorOverUp = 6.0f;      // filler: a floor up to this far over the asked height (SFK hall 4.2 y over the corridor)
    if (!m->IsDungeon())
        return true;
    float const grid = m->GetGridHeight(p->GetPhaseShift(), x, y);
    if (grid <= INVALID_HEIGHT || std::fabs(g - grid) >= 0.05f)
        return true;   // a model's surface: ground
    Position floor;
    if (g < zHint - kStepDown && NearestNavPoint(p, x, y, zHint, kFloorAcross, kFloorUpDown, floor) &&
        floor.GetPositionZ() > g + kStepDown)
    {
        g = floor.GetPositionZ();
        return true;
    }
    if (NearestNavPoint(p, x, y, g, kOnGrid, kOnGrid, floor))
        return true;   // a passage on the grid itself
    // Filler: the floor over it, from a step under the asked height to kFloorOverUp over it.
    float const lo = std::max(zHint, g) - kFloorUpDown, hi = std::max(zHint, g) + kFloorOverUp;
    if (NearestNavPoint(p, x, y, (lo + hi) * 0.5f, kFloorAcross, (hi - lo) * 0.5f, floor) && floor.GetPositionZ() > g + kStepDown)
    {
        g = floor.GetPositionZ();
        return true;
    }
    return false;
}

float GroundZ(Player* p, float x, float y, float zHint, char const* where, bool* ok)
{
    if (ok)
        *ok = false;
    static bool const enabled = sConfigMgr->GetBoolDefault("Playerbot.Behavior.GroundSnap", true, true);
    if (!enabled || !p)
        return zHint;
    Map* m = p->GetMap();
    if (!m)
        return zHint;

    constexpr float kGroundProbeUp   = 3.0f;
    constexpr float kGroundProbeDown = 40.0f;
    if (!EnsureGridForQuery(m, x, y))   // the world thread loads it (see SnapToGround)
        return zHint;
    float g = INVALID_HEIGHT;
    try
    {
        g = m->GetHeight(p->GetPhaseShift(), x, y, zHint + kGroundProbeUp, /*vmap*/ true,
                         kGroundProbeUp + kGroundProbeDown);
    }
    catch (...)
    {
        g = INVALID_HEIGHT;   // BIH churn race (see SnapToGround)
    }
    // Map::GetHeight bounds only its vmap probe by the search distance: when that finds nothing it hands back the terrain grid's height
    // however far below it lies. Over a floating hall that is no ground at all (Hall of Thanes, the floor at z 500 and the grid at 0:
    // a stand point beside the boss came back at z 0, and the mage sent there left the hall and the run).
    if (g <= INVALID_HEIGHT || g < zHint - kGroundProbeDown || !JudgeGridBelow(m, p, x, y, zHint, g))
        return zHint;
    if (ok)
        *ok = true;

    if (std::fabs(g - zHint) > 1.0f)
    {
        // Once a minute per bot (25,600 lines an hour at every 10 s, stress3fix 12-09). Map threads run this side by side:
        // the table is locked (it was not, and a rehash on one thread under a lookup on another is a crash).
        static std::mutex s_groundLogMx;
        static std::unordered_map<uint64, uint32> s_groundLogAt;
        uint32 const now = GameTime::GetGameTimeMS();
        std::lock_guard<std::mutex> groundLock(s_groundLogMx);
        uint32& at = s_groundLogAt[p->GetGUID().GetCounter()];
        if (at == 0 || now - at >= 60000u)
        {
            at = now ? now : 1u;
            TC_LOG_INFO("playerbot.v2", "[ground] {} {} z hint={:.1f} ground={:.1f}",
                p->GetName(), where ? where : "?", zHint, g);
        }
    }
    return g;
}

bool ProbeGround(Player* p, float x, float y, float zHint, float& out)
{
    if (!p)
        return false;
    Map* m = p->GetMap();
    if (!m)
        return false;
    constexpr float kProbeUp   = 3.0f;
    constexpr float kProbeDown = 40.0f;
    if (!EnsureGridForQuery(m, x, y))   // the world thread loads it (see SnapToGround)
        return false;
    float g = INVALID_HEIGHT;
    try
    {
        g = m->GetHeight(p->GetPhaseShift(), x, y, zHint + kProbeUp, /*vmap*/ true, kProbeUp + kProbeDown);
    }
    catch (...)
    {
        g = INVALID_HEIGHT;   // BIH churn race (see SnapToGround)
    }
    if (g <= INVALID_HEIGHT || g < zHint - kProbeDown || !JudgeGridBelow(m, p, x, y, zHint, g))   // the terrain grid under a floor (see GroundZ)
        return false;
    out = g;
    return true;
}

bool UnderModelFloor(Player* p, float& floorZ)
{
    if (!p || !p->IsInWorld())
        return false;
    Map* m = p->GetMap();
    if (!m || !m->IsDungeon())
        return false;
    float const x = p->GetPositionX(), y = p->GetPositionY(), z = p->GetPositionZ();
    float const grid = m->GetGridHeight(p->GetPhaseShift(), x, y);
    if (grid <= INVALID_HEIGHT || std::fabs(z - grid) > 0.5f)
        return false;   // not standing on the grid
    constexpr float kAbove = 1.5f, kUpTo = 8.0f;
    float h = INVALID_HEIGHT;
    try
    {
        // From kUpTo above it down to kAbove above it: a model's surface there is a floor over its head (GetHeight returns the higher of
        // the grid and the model; the grid is under it).
        h = m->GetHeight(p->GetPhaseShift(), x, y, z + kUpTo, /*vmap*/ true, kUpTo - kAbove);
    }
    catch (...)
    {
        return false;   // BIH churn race (see SnapToGround)
    }
    if (h <= INVALID_HEIGHT || h < z + kAbove || std::fabs(h - grid) < 0.05f)
        return false;
    floorZ = h;
    return true;
}

// ---- Grid loads asked for by snapshot builds ---------------------------------

namespace
{
thread_local bool t_deferGridLoads = false;
thread_local bool t_botLogicThread = false;
std::mutex g_deferredGridsMtx;
// By map id + instance id, not Map*: a bot logic thread's request can outlive its map (an instance reset before the drain).
struct DeferredGrid { uint32 map_id; uint32 instance_id; float x; float y; };
std::vector<DeferredGrid> g_deferredGrids;

void QueueGridLoad(Map const* m, float x, float y)
{
    std::lock_guard<std::mutex> lk(g_deferredGridsMtx);
    g_deferredGrids.push_back({ m->GetId(), m->GetInstanceId(), x, y });
}
}

ScopedDeferGridLoads::ScopedDeferGridLoads() : previous_(t_deferGridLoads)
{
    t_deferGridLoads = true;
}

ScopedDeferGridLoads::~ScopedDeferGridLoads()
{
    t_deferGridLoads = previous_;
}

bool InBotLogicThread()
{
    return t_botLogicThread;
}

ScopedBotLogicThread::ScopedBotLogicThread() : previous_(t_botLogicThread)
{
    t_botLogicThread = true;
}

ScopedBotLogicThread::~ScopedBotLogicThread()
{
    t_botLogicThread = previous_;
}

bool EnsureGridForQuery(Map* m, float x, float y)
{
    if (!m)
        return false;
    if (t_deferGridLoads)
    {
        // same-map split build: the maps are still, so the grid state can be read
        if (m->IsGridLoaded(x, y))
            return true;
        QueueGridLoad(m, x, y);
        return false;
    }
    if (t_botLogicThread)
    {
        // a map thread may be loading or unloading grids right now, so not even the grid state is read here. The search
        // goes ahead; on a grid that is not loaded it finds no navmesh, the same as any search over an unloaded tile.
        QueueGridLoad(m, x, y);
        return true;
    }
    m->LoadGrid(x, y);   // no-op when the grid is already loaded
    return true;
}

size_t LoadDeferredGrids()
{
    std::vector<DeferredGrid> grids;
    {
        std::lock_guard<std::mutex> lk(g_deferredGridsMtx);
        grids.swap(g_deferredGrids);
    }
    for (DeferredGrid const& g : grids)
        if (Map* m = sMapMgr->FindMap(g.map_id, g.instance_id))
            m->LoadGrid(g.x, g.y);   // a grid asked for twice is a no-op the second time
    return grids.size();
}

// ---- NearestNavPoint --------------------------------------------------------

bool NearestNavPoint(Player* p, float tx, float ty, float tz,
                     float hxy, float hz, Position& out)
{
    if (!p)
        return false;
    Map* m = p->GetMap();
    if (!m)
        return false;

    // The tile under the target may not be resident (a tall lift shaft can
    // span into a grid the bot hasn't streamed). Loading is a no-op when the
    // grid is already loaded; it keeps the navmesh tile alive for the query.
    // Inside a same-map parallel build the load waits for the world thread
    // and this build has no answer (see ScopedDeferGridLoads); on a bot logic
    // thread the load also waits for the world thread, and the search runs
    // on what is loaded now (see ScopedBotLogicThread).
    if (!EnsureGridForQuery(m, tx, ty))
        return false;

    // Resolve the query the same way PathGenerator does: the *terrain* map id
    // (phased maps share a parent terrain) drives the navmesh selection, while
    // the instance map id + instance id pick the per-instance mesh.
    uint32 const terrainMapId = PhasingHandler::GetTerrainMapId(
        p->GetPhaseShift(), p->GetMapId(), m->GetTerrain(), tx, ty);
    dtNavMeshQuery const* query = MMAP::MMapManager::instance()->GetNavMeshQuery(
        terrainMapId, p->GetMapId(), p->GetInstanceId());
    if (!query)
        return false;

    // Walkable surfaces only (ground + steep ground + road — city ledges and
    // bridges beside lifts are frequently road-tagged by the road-aware mmaps,
    // so a GROUND-only filter would miss them). We deliberately do NOT include
    // WATER / MAGMA_SLIME: a disembark ledge must be dry footing, and a boarding
    // query must not snap a bot into a lava moat beside a raid lift.
    dtQueryFilter filter;
    filter.setIncludeFlags(NAV_GROUND | NAV_GROUND_STEEP | NAV_ROAD);
    filter.setExcludeFlags(0);

    // Detour coordinate convention: Recast is Y-up, so WoW (x,y,z) maps to
    // Recast (y,z,x); the snapped result maps back (x=pt[2], y=pt[0], z=pt[1]).
    float const center[3]  = { ty, tz, tx };
    float const extents[3] = { hxy, hz, hxy };
    float nearest[3] = { 0.f, 0.f, 0.f };
    // SEH-guarded probe — NearestNavPoint runs from the snapshot builder
    // (ElevatorIndex lazy ledge cache) on the world thread; same Detour
    // tile-race AV hazard as every other raw query (2026-06-12 sweep).
    if (SehSafeNearestPolyProbe(query, center, extents, &filter, nearest) <= 0)
        return false;

    out.Relocate(nearest[2], nearest[0], nearest[1]);
    return true;
}

// ---- LineIsClear ------------------------------------------------------------

bool LineIsClear(Player* p, float sx, float sy, float sz,
                            float dx, float dy, float dz)
{
    if (!p)
        return false;
    Map* m = p->GetMap();
    if (!m)
        return false;
    // VMAP::ModelIgnoreFlags::M2 lets us ignore decorative doodads (trees,
    // crates) that would otherwise block a jump's hop arc. Walls, doors,
    // ground geometry remain blocking — exactly what we want.
    // LineOfSightChecks is a bitflag-defined enum; `|` of two enumerators
    // promotes to int, so we re-cast to the enum type the signature wants.
    return m->isInLineOfSight(p->GetPhaseShift(), sx, sy, sz, dx, dy, dz,
                              static_cast<LineOfSightChecks>(
                                  LINEOFSIGHT_CHECK_VMAP |
                                  LINEOFSIGHT_CHECK_GOBJECT),
                              VMAP::ModelIgnoreFlags::M2);
}

// ---- SafeNearTeleport -------------------------------------------------------

bool SafeNearTeleport(Player* p, float x, float y, float z, float o, bool navmesh_point)
{
    if (!p)
        return false;

    // Remember the caller's intended Z. We need this to reject the
    // "snapped to wrong surface" case below (cave interior teleport
    // landing on the mountain roof above).
    float const requested_z = z;

    // Snap Z first. If there's no ground at all, refuse — the caller will
    // either retry with a different XY or escalate to stuck recovery.
    if (!SnapToGround(p, x, y, z))
    {
        if (!navmesh_point)
        {
            TC_LOG_INFO("playerbot.v2",
                "[BotMovement::SafeNearTeleport] {} no ground at ({:.1f},{:.1f}); refusing",
                p->GetName(), x, y);
            return false;
        }
        // The destination is a navmesh poly the caller found (the rally point of a stranded follower): the
        // height probe has no data there (BFD entrance, map 48: every probe is INVALID_HEIGHT), the mesh does.
        TC_LOG_INFO("playerbot.v2",
            "[BotMovement::SafeNearTeleport] {} no height data at ({:.1f},{:.1f}); landing on the navmesh point z={:.1f}",
            p->GetName(), x, y, requested_z);
        z = requested_z;
    }

    // Cave-interior safety check: when a bot is inside a cave / overhang
    // and the random XY offset lands on the mountain ABOVE the cave roof,
    // UpdateAllowedPositionZ's GetMapHeight picks the *topmost* walkable
    // surface (the mountain) rather than the cave floor. The bot teleports
    // out of the cave onto a hillside it can't path back down from
    // (Shadowthread Cave 2026-05-21, Uraimus). Reject when the snap moved
    // Z by more than 20y — that magnitude only happens when crossing into
    // a different surface stratum, and the right answer is "don't
    // teleport" rather than "land on the wrong floor".
    constexpr float kMaxSnapDeltaY = 20.0f;
    if (std::fabs(z - requested_z) > kMaxSnapDeltaY)
    {
        TC_LOG_INFO("playerbot.v2",
            "[BotMovement::SafeNearTeleport] {} Z snap delta {:.1f}y exceeds {:.0f}y "
            "(input z={:.1f} snapped z={:.1f}) at ({:.1f},{:.1f}); refusing",
            p->GetName(), z - requested_z, kMaxSnapDeltaY,
            requested_z, z, x, y);
        return false;
    }

    // Off-mesh rescue: if (x,y,z) is still FARFROMPOLY, ask Detour for
    // the closest poly and use that instead. Prevents landing in a wall
    // that vmap considers "ground" but Detour can't path away from.
    PathGenerator probe(p);
    if (SehSafeCalculatePath(probe, x, y, z))
    {
        PathType pt = probe.GetPathType();
        if (pt & PATHFIND_FARFROMPOLY_END)
        {
            G3D::Vector3 const& nearest = probe.GetActualEndPosition();
            TC_LOG_INFO("playerbot.v2",
                "[BotMovement::SafeNearTeleport] {} dest off-mesh, snapping ({:.1f},{:.1f},{:.1f}) -> ({:.1f},{:.1f},{:.1f})",
                p->GetName(), x, y, z, nearest.x, nearest.y, nearest.z);
            x = nearest.x;
            y = nearest.y;
            z = nearest.z;
        }
    }

    // Never land a bot in lava or slime. The ground snap above is swim-aware
    // (WorldObject::UpdateAllowedPositionZ), so a destination over a lava lake
    // resolves to the lava SURFACE, and a trigger / waypoint centre that hangs
    // over lava (the Molten Core entrance triggers over the Blackrock Mountain
    // lava) puts the bot into it: 25 bots died within seconds of a rejoin
    // summon, 2026-10-06. Resolve the nearest DRY walkable navmesh point
    // instead (ground / road polys only, never MAGMA_SLIME); refuse when there
    // is none so the caller sees a failure rather than a dead bot.
    auto const inHarmfulLiquid = [&](float px, float py, float pz)
    {
        LiquidData ld;
        ZLiquidStatus const st = p->GetMap()->GetLiquidStatus(
            p->GetPhaseShift(), px, py, pz,
            map_liquidHeaderTypeFlags::AllLiquids, &ld);
        // The vmap filters on the model's raw liquid type, before the area table's override (the Majordomo dais is lava only after it),
        // so ask for all liquids and test the flags that come back.
        if (st != LIQUID_MAP_NO_WATER && !LiquidCanHurt(ld))
            return false;
        // A point ON the surface reads WATER_WALK (delta > -0.1) and one just above it ABOVE_WATER, and the bot falls in at
        // once: the Molten Core entrance snap lands exactly on the lava surface (z 168.5, ground 165.2), so only IN / UNDER
        // let Cornelia and Cassanny die there on arrival (2026-10-11, killer=self). Anything within a yard of the surface
        // or below it is harmful; a bridge or ledge high above the lake is not.
        if (st & (LIQUID_MAP_IN_WATER | LIQUID_MAP_UNDER_WATER))
            return true;
        return (st & (LIQUID_MAP_WATER_WALK | LIQUID_MAP_ABOVE_WATER)) != 0 && pz - ld.level < 1.0f;
    };
    if (inHarmfulLiquid(x, y, z))
    {
        Position dry;
        constexpr float kDryHxy = 15.0f;
        constexpr float kDryHz  = 12.0f;
        if (!NearestNavPoint(p, x, y, requested_z, kDryHxy, kDryHz, dry)
            || inHarmfulLiquid(dry.GetPositionX(), dry.GetPositionY(), dry.GetPositionZ()))
        {
            TC_LOG_INFO("playerbot.v2",
                "[BotMovement::SafeNearTeleport] {} destination ({:.1f},{:.1f},{:.1f}) is in lava/slime and no dry "
                "navmesh point lies within {:.0f}y; refusing",
                p->GetName(), x, y, z, kDryHxy);
            return false;
        }
        TC_LOG_INFO("playerbot.v2",
            "[BotMovement::SafeNearTeleport] {} destination ({:.1f},{:.1f},{:.1f}) is in lava/slime, using dry ground "
            "({:.1f},{:.1f},{:.1f})",
            p->GetName(), x, y, z, dry.GetPositionX(), dry.GetPositionY(), dry.GetPositionZ());
        x = dry.GetPositionX();
        y = dry.GetPositionY();
        z = dry.GetPositionZ();
    }

    p->NearTeleportTo(x, y, z, o);
    return true;
}

// ---- SafeTeleport -----------------------------------------------------------

bool SafeTeleport(Player* p, uint32 map_id, float x, float y, float z, float o,
                  uint32 options)
{
    if (!p)
        return false;

    // Probe the destination ground if the target map is already loaded.
    // World maps stream in lazily; if the map isn't resident we accept
    // the teleport as-is (the map loads on Player::TeleportTo and we'd
    // need a post-teleport hook to validate after arrival).
    if (Map* destMap = sMapMgr->FindMap(map_id, 0))
    {
        float const ground = destMap->GetHeight(PhasingHandler::GetEmptyPhaseShift(),
                                                x, y, MAX_HEIGHT, /*vmap*/ true);
        // Deep water carries a body: a point on its surface or in it is no fall, however far the floor lies below. The snap to the
        // floor sent a squad 66 y down to the bed of the sea over the Vile Reef (vile_reef_fight 19 Nov: the destination was the
        // surface, z 1.0, the floor -66.6); nobody could walk to the surface from there for the first 4 s. A point high above the
        // water lands on its surface.
        float const surface = destMap->GetWaterLevel(PhasingHandler::GetEmptyPhaseShift(), x, y);
        if (ground > INVALID_HEIGHT && surface > ground + kGroundLiftY && (z - ground) > kTeleportZSnapThresholdY)
        {
            if (z - surface > kTeleportZSnapThresholdY)
            {
                TC_LOG_WARN("playerbot.v2",
                    "[BotMovement::SafeTeleport] {} dest map={} ({:.1f},{:.1f},{:.1f}) is {:.1f}y above the water ({:.1f}); "
                    "landing on its surface",
                    p->GetName(), map_id, x, y, z, z - surface, surface);
                z = surface;
            }
        }
        else if (ground > INVALID_HEIGHT && (z - ground) > kTeleportZSnapThresholdY)
        {
            float const snapped = ground + kGroundLiftY;
            TC_LOG_WARN("playerbot.v2",
                "[BotMovement::SafeTeleport] {} dest map={} ({:.1f},{:.1f},{:.1f}) is "
                "{:.1f}y above ground ({:.1f}); snapping to ground+{} = {:.1f}",
                p->GetName(), map_id, x, y, z, z - ground, ground,
                kGroundLiftY, snapped);
            z = snapped;
        }
    }

    // A bot on a taxi flight is carried on by the flight spline after a teleport: the MC Garr squad was sent into the raid while one
    // member was in the air from staging and flew on to 600 y outside the room (2026-10-10). End the flight first, as a landing does.
    if (p->IsInFlight())
    {
        p->FinishTaxiFlight();
        p->CleanupAfterTaxiFlight();
    }

    return p->TeleportTo(map_id, x, y, z, o,
                         static_cast<TeleportToOptions>(options));
}

bool SafeTeleport(Player* p, WorldLocation const& loc, uint32 options)
{
    return SafeTeleport(p, loc.GetMapId(), loc.GetPositionX(), loc.GetPositionY(),
                        loc.GetPositionZ(), loc.GetOrientation(), options);
}

// ---- TryUnstickJump ---------------------------------------------------------

bool TryUnstickJump(Player* p, float forward)
{
    if (!p)
        return false;

    float const sx = p->GetPositionX();
    float const sy = p->GetPositionY();
    float const sz = p->GetPositionZ();
    float const facing = p->GetOrientation();

    // M-P2c: an unstick hop emitted at the bot's CURRENT facing nearly
    // always launches INTO the obstacle that wedged it (the bot was walking
    // toward its goal when it jammed, so it's still pointing at the wall /
    // ledge / closed door). Try a fan of bearings and take the first that
    // both lands on real ground (SnapToGround) and has a clear arc chord
    // (LineIsClear). Order: current facing first (cheapest unstick when the
    // jam is a low ledge directly ahead), then ±90° sidesteps, then 180°
    // (back the way we came — the guaranteed-open escape from a dead-end
    // pocket). Face the chosen bearing before MoveJump so the parabolic arc
    // actually travels that way.
    constexpr float kPi = float(M_PI);
    float const bearings[] = {
        facing,                 // straight ahead
        facing + kPi * 0.5f,    // +90° (left)
        facing - kPi * 0.5f,    // -90° (right)
        facing + kPi,           // 180° (reverse out of the pocket)
    };

    for (float bearing : bearings)
    {
        float const dx = sx + std::cos(bearing) * forward;
        float const dy = sy + std::sin(bearing) * forward;

        float dz = sz;
        if (!SnapToGround(p, dx, dy, dz))
            continue;   // no ground under this landing — try the next bearing

        // Strict LoS gate on the arc chord at chest height. Hopping into a
        // closed door / wall / cliff face wedges the bot harder, so a bearing
        // whose chord is blocked is rejected.
        if (!LineIsClear(p, sx, sy, sz + 1.5f, dx, dy, dz + 1.5f))
            continue;

        // Face the bearing first; MoveJump launches along the unit's facing
        // and we want the arc to travel toward the open direction we found.
        p->SetFacingTo(bearing);

        Position dest = p->GetPosition();
        dest.m_positionX = dx;
        dest.m_positionY = dy;
        dest.m_positionZ = dz;
        p->GetMotionMaster()->MoveJump(/*id*/ 0, dest, /*speedXY*/ 7.0f);
        return true;
    }

    // Every bearing was blocked or had no ground — refuse rather than launch
    // the bot into geometry / the void.
    return false;
}

// ---- SettleToGround ---------------------------------------------------------

bool HoverGap(Player* p, float minGap, float maxGap, float& ground)
{
    if (!p || !p->IsInWorld() || !p->IsAlive() || p->IsBeingTeleported())
        return false;
    // Falling needs gravity and nothing else in charge of the bot: not on a taxi, vehicle or transport, not flying or swimming, not
    // already moving (a spline in flight lands where it was told to).
    // A hover (Levitate, a hover aura) keeps the bot up on purpose.
    if (p->isMoving() || p->IsFlying() || p->IsInFlight() || p->GetVehicle() || p->GetTransport() || p->IsInWater() ||
        p->HasUnitState(UNIT_STATE_NOT_MOVE) || p->IsFalling() || p->IsHovering() || p->HasAuraType(SPELL_AURA_HOVER))
        return false;
    float const x = p->GetPositionX();
    float const y = p->GetPositionY();
    float const z = p->GetPositionZ();
    ground = p->GetMapHeight(x, y, z + 0.5f, true, maxGap + 1.0f);
    // Over a gap in a dungeon's floor model the answer is the terrain grid under the building (sfk652 r7: the mage on the stairs at 80.6
    // dropped 6.9 y onto the layer under the corridor): JudgeGridBelow puts the ground on the floor beside the gap, or there is none.
    if (ground <= INVALID_HEIGHT || !JudgeGridBelow(p->GetMap(), p, x, y, z, ground))
        return false;
    float const gap = z - ground;
    if (gap < minGap || gap > maxGap)
        return false;
    // A bot a little under a walkable surface (an arched bridge: the move it came by ran a straight line under the arch) is in that
    // surface, not over the floor below it: the search from half a yard over its head passes through the bridge and finds the hall
    // 12 y under it. Searched again from 3 y higher, the bridge is found; the bot is not hanging in the air and must not be dropped
    // through it (UBRS bridges by the Rookery, row 676 "bots fall off the bridges to the lower level": dev 11 Dec, a priest at z 115.5
    // under the south bridge's deck at 118.1 was "12.1 y over the ground" and dropped).
    if (float const over = p->GetMapHeight(x, y, z + 3.0f, true, maxGap + 4.0f); over > INVALID_HEIGHT && over > ground + 1.0f && over > z - minGap)
        return false;
    // On deep water a bot's z is the surface (WATER_WALK: IsInWater() is false there), and the floor is the lake bed: that is a swim,
    // not a fall (a BG river: the bot sank to the bed and drowned).
    if (float swimZ = 0.f; SwimLevel(p, x, y, z, swimZ))
        return false;
    return true;
}

bool SettleToGround(Player* p, float minGap, float maxGap)
{
    float ground = INVALID_HEIGHT;
    if (!HoverGap(p, minGap, maxGap, ground))
        return false;
    float const x = p->GetPositionX();
    float const y = p->GetPositionY();
    // A real player falls client-side; a bot has no client, so nothing ever moves it down. Launch the fall as a spline
    // (the same as MotionMaster::MoveFall does for creatures) so it drops to the floor and every viewer sees it land.
    Movement::MoveSplineInit init(p);
    init.MoveTo(x, y, ground, false);
    init.SetFall();
    init.Launch();
    p->SetFallInformation(0, ground);
    return true;
}

// ---- SwimLevel / UpdateSwimState -------------------------------------------

bool SwimLevel(Player* p, float x, float y, float zHint, float& swimZ, float keepMargin)
{
    if (!p || !p->IsInWorld())
        return false;
    Map* m = p->GetMap();
    if (!m)
        return false;
    // The floor under the asked point, searched from a little above it: from the surface this finds the lake bed, from a bridge
    // the bridge (no water under the bridge's own floor, so no swim).
    float floor_z = INVALID_HEIGHT;
    try
    {
        floor_z = m->GetHeight(p->GetPhaseShift(), x, y, zHint + 2.0f, /*vmap*/ true, 100.0f);
    }
    catch (...)
    {
        return false;   // BIH churn race (see SnapToGround)
    }
    if (floor_z <= INVALID_HEIGHT)
        return false;
    LiquidData ld{};
    ZLiquidStatus const st = m->GetLiquidStatus(p->GetPhaseShift(), x, y, floor_z, map_liquidHeaderTypeFlags::AllLiquids, &ld,
                                                p->GetCollisionHeight());
    if (st == LIQUID_MAP_NO_WATER || st == LIQUID_MAP_ABOVE_WATER)
        return false;
    // A liquid that hurts is not swum: the flee and refuse rules deal with it.
    if (LiquidCanHurt(ld))
        return false;
    if (!Swim::IsDeep(ld.level, floor_z, Swim::DeepNeeded(p->GetCollisionHeight(), keepMargin)) || Swim::AskedFromAbove(zHint, ld.level))
        return false;
    swimZ = Swim::SwimZ(ld.level, p->GetCollisionHeight());
    return true;
}

void UpdateSwimState(Player* p)
{
    if (!p || !p->IsInWorld() || p->IsBeingTeleported())
        return;
    bool const flagged = p->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING);
    // What the viewers were last told (the start / stop swim packets below). The flag can also go without a packet: a teleport resets
    // a player's movement flags (a real client sends its new state; a bot has none), and so do a flight or hover aura. In swimexit
    // r3 (11 Dec) both bots logged "starts swimming" twice in a row in the lake with no stop between, and a bot whose flag went that
    // way kept swimming in the viewers' eyes on land (row 677). Tell them, and log where it happened.
    static std::unordered_map<uint64, bool> s_toldSwimming;
    if (s_toldSwimming.size() > 8192)
        s_toldSwimming.clear();
    bool& told = s_toldSwimming[p->GetGUID().GetCounter()];
    // Cheap first: no liquid at all here (the status the core keeps from the last relocation), not swimming and not told so.
    if (!flagged && !told && p->GetLiquidStatus() == LIQUID_MAP_NO_WATER)
        return;

    // Twice a second per bot is enough: the flag only changes the animation and the speed of the next spline. World thread only.
    static std::unordered_map<uint64, uint32> s_swimCheckAt;
    uint32 const now = GameTime::GetGameTimeMS();
    uint32& at = s_swimCheckAt[p->GetGUID().GetCounter()];
    if (at != 0 && now - at < 500u)
        return;
    at = now ? now : 1u;

    float const x = p->GetPositionX(), y = p->GetPositionY(), z = p->GetPositionZ();
    float swimZ = 0.f;
    // A ghost walks the lake bed to its corpse (no breath, no drowning); flying, a taxi, a ship, a vehicle and water walking keep
    // their own movement.
    bool const deep = p->IsAlive() && !p->IsFlying() && !p->IsInFlight() && !p->GetTransport() && !p->GetVehicle() &&
        !p->HasAuraType(SPELL_AURA_WATER_WALK) && !p->HasAuraType(SPELL_AURA_HOVER) &&
        SwimLevel(p, x, y, z, swimZ, flagged ? Swim::kSwimExitMargin : 0.0f);
    if (told && !flagged)
    {
        static uint32 s_lostLogged = 0;
        if (s_lostLogged++ < 300)
            TC_LOG_INFO("playerbot.v2", "[swim] {} lost its swimming flag without a stop at ({:.1f},{:.1f},{:.1f}), generator {}, {}",
                        p->GetName(), x, y, z, uint32(p->GetMotionMaster()->GetCurrentMovementGeneratorType()),
                        deep ? "still in deep water (swims on)" : "out of the water: stop sent");
        if (!deep)
        {
            WorldPackets::Movement::MoveSplineSetFlag packet(SMSG_MOVE_SPLINE_STOP_SWIM);
            packet.MoverGUID = p->GetGUID();
            p->SendMessageToSet(packet.Write(), true);
            told = false;
        }
    }
    if (p->SetSwim(deep))
    {
        told = deep;
        // A move in flight was sent with the old state: launched in the water it goes on at swim speed after the bot is out, and the
        // viewers kept seeing it swim up the bank and along the shore (Discord bugru 12-04, row 677: "after swimming with bots they
        // keep moving as if they still swim"). A player's own client changes its speed the moment it leaves the water. The same as a
        // speed change: the follow, chase and point generators send the rest of the move again, now with the speed and state of land
        // (or of water, going in). A route spline is replaced by the bot's next step of its walk.
        bool const moving = !p->movespline->Finalized();
        if (moving)
            p->GetMotionMaster()->PropagateSpeedChange();
        // At most 6 lines a minute per bot. A cap of 500 lines for the whole server was spent in the first 12 minutes after a start
        // (dev 11 Dec) and the swim test half an hour later had none.
        static std::unordered_map<uint64, std::pair<uint32, uint32>> s_flagLog;   // bot -> (minute start, lines in it)
        if (s_flagLog.size() > 8192)
            s_flagLog.clear();
        auto& [logFrom, logCount] = s_flagLog[p->GetGUID().GetCounter()];
        if (!logFrom || now - logFrom >= 60000u)
        {
            logFrom = now ? now : 1u;
            logCount = 0;
        }
        if (logCount++ < 6)
            TC_LOG_INFO("playerbot.v2", "[swim] {} {} swimming at ({:.1f},{:.1f},{:.1f}){}", p->GetName(), deep ? "starts" : "stops", x, y, z,
                        moving ? Trinity::StringFormat(" moving, generator {}", uint32(p->GetMotionMaster()->GetCurrentMovementGeneratorType())) : "");
    }
    if (!deep)
        return;

    // Standing still in deep water: float at the swim z. A bot that walked down to the lake bed (a goal's ground z) comes up before it
    // drowns, and one left on top of the water by a path along the navmesh's water polygons sinks in to swim. Never while a move,
    // a cast or a root is running: the next spline starts from where the bot is. A follower standing by its leader settles too (the
    // follow generator waits while the leader stands, and paths again from the swim z when he moves).
    MovementGeneratorType const gen = p->GetMotionMaster()->GetCurrentMovementGeneratorType();
    if (p->isMoving() || p->IsFalling() || (gen != IDLE_MOTION_TYPE && gen != FOLLOW_MOTION_TYPE) ||
        p->HasUnitState(UNIT_STATE_NOT_MOVE) || p->IsNonMeleeSpellCast(false) || !Swim::NeedsSettle(z, swimZ))
        return;
    // A follower settles only where it stays in its follow range. The follow generator measures that range in 3D and, once the follower
    // is out of it, paths again to a navmesh point by the leader, which in water is the surface: a settle that took the follower out
    // of range was undone at the leader's next step and the two took turns (lake_swim 2026-11-09: a follower 2 y behind a leader on
    // the surface, settled down and lifted back up 14 times in 25 s). Left where it is, it still swims (the flag above).
    // Under the swim z by its fight or by its group's leader, both down there too: it stays down (Swim::HoldsDepth).
    if (z < swimZ)
    {
        auto holds = [&](Unit const* anchor)
        {
            return anchor && anchor->IsInMap(p) && anchor->IsAlive() &&
                Swim::HoldsDepth(z, swimZ, p->GetExactDist(anchor), anchor->GetPositionZ());
        };
        Player const* leader = nullptr;
        if (Group const* grp = p->GetGroup(); grp && grp->GetLeaderGUID() != p->GetGUID())
            leader = ObjectAccessor::GetPlayer(*p, grp->GetLeaderGUID());
        if (holds(p->GetVictim()) || holds(leader))
            return;
    }
    if (gen == FOLLOW_MOTION_TYPE)
    {
        auto const* follow = static_cast<FollowMovementGenerator const*>(p->GetMotionMaster()->GetCurrentMovementGenerator());
        Unit const* leader = follow ? follow->GetTarget() : nullptr;
        if (!leader || leader->GetMapId() != p->GetMapId() ||
            !Swim::SettleKeepsFollowRange(x - leader->GetPositionX(), y - leader->GetPositionY(), swimZ - leader->GetPositionZ(),
                                          p->GetCombatReach() + leader->GetCombatReach() + follow->GetRange()))
            return;
    }
    Movement::MoveSplineInit init(p);
    init.MoveTo(x, y, swimZ, /*generatePath*/ false);
    init.Launch();
    static uint32 s_settleLogged = 0;
    if (s_settleLogged++ < 500)
        TC_LOG_INFO("playerbot.v2", "[swim_settle] {} at ({:.1f},{:.1f}) z {:.1f} -> {:.1f} ({})", p->GetName(), x, y, z, swimZ,
                    z < swimZ ? "up from the floor" : "down from the surface");
}

// ---- LaunchRoute / travel jumps ---------------------------------------------

namespace {

// The route a headless bot runs as one spline, and a travel jump in the air. World thread only.
//
// MotionMaster::LaunchMoveSpline does not start the spline at once: it adds a GenericMovementGenerator that launches it at the unit's
// next motion master update. Right after the call, movespline is still the old spline (the route before, or the finished one of a bot
// that stood). So the id of a new spline is learnt at the first look after it started (SplineIsOurs), never read at the launch: read
// there, it was the old id, the next UpdateTravelJump saw "another spline" and forgot the route, and no bot ever jumped (dev 11 Dec:
// 0 [travel_jump] lines in a whole Playerbot.log at TravelJumpsPerMinute 3).
struct RouteRun
{
    uint32 splineId = 0;             // 0 until the route spline is seen running
    uint32 priorId = 0;              // the spline that ran when the route was asked for
    uint32 launchMs = 0;
    std::vector<G3D::Vector3> pts;
    bool run = true;
    uint32 lastCheckMs = 0;
    uint32 lastJumpMs = 0;
    bool inAir = false;
    uint32 jumpSplineId = 0;         // 0 until the jump spline is seen running
    uint32 jumpPriorId = 0;
    G3D::Vector3 jumpLand;
    float jumpLen = 0.0f;
    std::vector<G3D::Vector3> after;
    bool afterRun = true;
};

// A spline that started after `priorId` and ends where we sent the bot (2D, within 1 y).
bool SplineIsOurs(Player const* p, uint32 priorId, G3D::Vector3 const& dest)
{
    if (p->movespline->Finalized() || p->movespline->GetId() == priorId || !p->movespline->Initialized())
        return false;
    G3D::Vector3 const& end = p->movespline->FinalDestination();
    return (end.x - dest.x) * (end.x - dest.x) + (end.y - dest.y) * (end.y - dest.y) <= 1.0f;
}

// How long a spline asked for may take to start: the generator launches it at the bot's next update (a world tick or two).
constexpr uint32 kSplineStartMs = 1500;

std::unordered_map<uint64, RouteRun>& RouteRuns()
{
    static std::unordered_map<uint64, RouteRun> s_runs;
    return s_runs;
}

float TravelJumpsPerMinute()
{
    static float const s_rate = std::clamp(float(sConfigMgr->GetFloatDefault("Playerbot.World.TravelJumpsPerMinute", 0.0f, true)), 0.0f, 30.0f);
    return s_rate;
}

// A player's jump: up at 7.96 y/s under the client's gravity, so 0.825 s in the air and 1.64 y high at the top.
constexpr float kJumpAirSec = 0.825f;
constexpr uint32 kJumpGapMs = 4000;       // no second jump within 4 s
constexpr float kJumpMaxTurn = 0.35f;     // the jumped stretch turns by at most 20 degrees
constexpr float kJumpMaxRise = 1.0f;      // and rises or falls by at most 1 y
constexpr float kJumpRunAfter = 5.0f;     // and leaves at least 5 y of the route to run after it

void LaunchRouteSpline(Player* p, std::vector<G3D::Vector3> const& pts, bool run)
{
    p->GetMotionMaster()->LaunchMoveSpline([pts, run](Movement::MoveSplineInit& init)
    {
        init.MovebyPath(pts);
        init.SetWalk(!run);
    }, 0, MOTION_PRIORITY_NORMAL, WAYPOINT_MOTION_TYPE);
}

// Where along the route the bot stands: the segment whose line is nearest (2D) and the point on it.
bool RouteProgress(std::vector<G3D::Vector3> const& pts, float x, float y, size_t& seg, G3D::Vector3& at)
{
    float best = std::numeric_limits<float>::max();
    for (size_t i = 0; i + 1 < pts.size(); ++i)
    {
        G3D::Vector3 const& a = pts[i];
        G3D::Vector3 const& b = pts[i + 1];
        float const dx = b.x - a.x, dy = b.y - a.y;
        float const len2 = dx * dx + dy * dy;
        float t = len2 > 0.0001f ? ((x - a.x) * dx + (y - a.y) * dy) / len2 : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        G3D::Vector3 const q(a.x + dx * t, a.y + dy * t, a.z + (b.z - a.z) * t);
        float const d2 = (q.x - x) * (q.x - x) + (q.y - y) * (q.y - y);
        if (d2 < best)
        {
            best = d2;
            seg = i;
            at = q;
        }
    }
    return best <= 3.0f * 3.0f;   // more than 3 y off its own route: the spline is not this route any more
}

} // namespace

void LaunchRoute(Player* p, std::vector<G3D::Vector3>&& pts, bool run)
{
    if (!p)
        return;
    if (TravelJumpsPerMinute() <= 0.0f)
    {
        LaunchRouteSpline(p, pts, run);
        return;
    }
    auto& runs = RouteRuns();
    if (runs.size() > 4096)
        runs.clear();
    RouteRun& r = runs[p->GetGUID().GetCounter()];
    if (r.inAir && !p->movespline->Finalized() && p->movespline->GetId() == r.jumpSplineId)
    {
        // in the air: this is the route from where it lands (the first point is its place now, the spline puts the real one there)
        r.after = std::move(pts);
        r.afterRun = run;
        return;
    }
    r.inAir = false;
    r.after.clear();
    r.priorId = p->movespline->GetId();
    r.splineId = 0;
    r.launchMs = GameTime::GetGameTimeMS();
    LaunchRouteSpline(p, pts, run);
    r.pts = std::move(pts);
    r.run = run;
}

void UpdateTravelJump(Player* p)
{
    float const rate = TravelJumpsPerMinute();
    if (rate <= 0.0f || !p || !p->IsInWorld())
        return;
    auto& runs = RouteRuns();
    auto it = runs.find(p->GetGUID().GetCounter());
    if (it == runs.end() || it->second.inAir)
        return;
    RouteRun& r = it->second;
    uint32 const now = GameTime::GetGameTimeMS();
    if (!r.splineId)
    {
        if (r.pts.size() >= 2 && SplineIsOurs(p, r.priorId, r.pts.back()))
            r.splineId = p->movespline->GetId();   // the route has started
        else
        {
            // not started yet: wait for it, unless another spline took over or it never came
            if ((!p->movespline->Finalized() && p->movespline->GetId() != r.priorId) || now - r.launchMs > kSplineStartMs)
                runs.erase(it);
            return;
        }
    }
    if (p->movespline->Finalized() || p->movespline->GetId() != r.splineId)
    {
        runs.erase(it);   // the route is over or something else moves the bot now
        return;
    }
    uint32 const dt = r.lastCheckMs ? std::min<uint32>(now - r.lastCheckMs, 1000u) : 0u;
    r.lastCheckMs = now;
    if (dt == 0 || (r.lastJumpMs && now - r.lastJumpMs < kJumpGapMs) || !r.run)
        return;
    if (!p->IsAlive() || p->IsInCombat() || p->IsInWater() || p->IsFlying() || p->IsFalling() || p->IsInFlight() || p->GetTransport() ||
        p->GetVehicle() || p->HasUnitState(UNIT_STATE_NOT_MOVE) || p->IsNonMeleeSpellCast(false) || p->HasUnitMovementFlag(MOVEMENTFLAG_WALKING))
        return;
    // Poisson at the configured rate per minute of running
    if (rand_norm() >= 1.0 - std::exp(-double(rate) / 60.0 * double(dt) / 1000.0))
        return;

    size_t seg = 0;
    G3D::Vector3 at;
    if (!RouteProgress(r.pts, p->GetPositionX(), p->GetPositionY(), seg, at))
        return;
    float const jumpLen = p->GetSpeed(MOVE_RUN) * kJumpAirSec;
    // Walk the route on from here for jumpLen yards: the landing spot, and the stretch must stay straight.
    float left = jumpLen;
    G3D::Vector3 from = at;
    float const heading = std::atan2(r.pts[seg + 1].y - at.y, r.pts[seg + 1].x - at.x);
    size_t landSeg = seg;
    G3D::Vector3 land;
    bool found = false;
    for (size_t i = seg; i + 1 < r.pts.size(); ++i)
    {
        G3D::Vector3 const& b = r.pts[i + 1];
        float const len = std::hypot(b.x - from.x, b.y - from.y);
        if (len > 0.05f && std::fabs(Position::NormalizeOrientation(std::atan2(b.y - from.y, b.x - from.x) - heading + float(M_PI)) - float(M_PI)) > kJumpMaxTurn)
            return;
        if (len >= left)
        {
            float const t = left / len;
            land = G3D::Vector3(from.x + (b.x - from.x) * t, from.y + (b.y - from.y) * t, from.z + (b.z - from.z) * t);
            landSeg = i;
            found = true;
            break;
        }
        left -= len;
        from = b;
    }
    if (!found)
        return;
    float runAfter = std::hypot(r.pts[landSeg + 1].x - land.x, r.pts[landSeg + 1].y - land.y);
    for (size_t i = landSeg + 1; i + 1 < r.pts.size() && runAfter < kJumpRunAfter; ++i)
        runAfter += std::hypot(r.pts[i + 1].x - r.pts[i].x, r.pts[i + 1].y - r.pts[i].y);
    if (runAfter < kJumpRunAfter || std::fabs(land.z - p->GetPositionZ()) > kJumpMaxRise)
        return;

    Map* m = p->GetMap();
    if (!m)
        return;
    float groundLand = INVALID_HEIGHT, groundMid = INVALID_HEIGHT;
    float const mx = (p->GetPositionX() + land.x) * 0.5f, my = (p->GetPositionY() + land.y) * 0.5f, mz = (p->GetPositionZ() + land.z) * 0.5f;
    try
    {
        groundLand = m->GetHeight(p->GetPhaseShift(), land.x, land.y, land.z + 2.0f, true, 5.0f);
        groundMid = m->GetHeight(p->GetPhaseShift(), mx, my, mz + 2.0f, true, 5.0f);
    }
    catch (...)
    {
        return;   // BIH churn race (see SnapToGround)
    }
    // Solid ground under the landing and under the middle of the arc (no gap or drop to clear), no water there, and a clear arc.
    if (groundLand <= INVALID_HEIGHT || std::fabs(groundLand - land.z) > 0.6f || groundMid <= INVALID_HEIGHT || std::fabs(groundMid - mz) > 1.5f)
        return;
    land.z = groundLand;
    ZLiquidStatus const wet = m->GetLiquidStatus(p->GetPhaseShift(), land.x, land.y, land.z, map_liquidHeaderTypeFlags::AllLiquids, nullptr,
                                                 p->GetCollisionHeight());
    if (wet != LIQUID_MAP_NO_WATER && wet != LIQUID_MAP_ABOVE_WATER)
        return;
    if (!p->IsWithinLOS(land.x, land.y, land.z + 2.0f) || !p->IsWithinLOS(mx, my, mz + 3.2f))
        return;

    std::vector<G3D::Vector3> after;
    after.reserve(r.pts.size() - landSeg + 1);
    after.push_back(land);
    for (size_t i = landSeg + 1; i < r.pts.size(); ++i)
        after.push_back(r.pts[i]);

    float const height = Movement::gravity * kJumpAirSec * kJumpAirSec / 8.0f;
    float const speedXY = std::hypot(land.x - p->GetPositionX(), land.y - p->GetPositionY()) / kJumpAirSec;
    p->GetMotionMaster()->LaunchMoveSpline([land, height, speedXY](Movement::MoveSplineInit& init)
    {
        init.MoveTo(land.x, land.y, land.z, /*generatePath*/ false);
        init.SetParabolic(height, 0);
        init.SetVelocity(speedXY);
    }, 0, MOTION_PRIORITY_NORMAL, WAYPOINT_MOTION_TYPE);
    // The jump starts at the bot's next update (see RouteRun); FinishTravelJump sees it start, logs it, and runs the rest on landing.
    r.inAir = true;
    r.jumpPriorId = r.splineId;
    r.jumpSplineId = 0;
    r.jumpLand = land;
    r.jumpLen = jumpLen;
    r.launchMs = now;
    r.after = std::move(after);
    r.afterRun = r.run;
    r.lastJumpMs = now ? now : 1u;
}

void FinishTravelJump(Player* p)
{
    if (!p || TravelJumpsPerMinute() <= 0.0f)
        return;
    auto& runs = RouteRuns();
    auto it = runs.find(p->GetGUID().GetCounter());
    if (it == runs.end() || !it->second.inAir)
        return;
    RouteRun& r = it->second;
    if (!r.jumpSplineId)
    {
        if (SplineIsOurs(p, r.jumpPriorId, r.jumpLand))
        {
            r.jumpSplineId = p->movespline->GetId();   // in the air now
            // One line per jump; the rate is bounded by the config (at most 30 per bot-minute of running, one per 4 s).
            TC_LOG_INFO("playerbot.v2", "[travel_jump] {} jumps {:.1f} y along its route at ({:.1f},{:.1f},{:.1f}) -> ({:.1f},{:.1f},{:.1f})",
                p->GetName(), r.jumpLen, p->GetPositionX(), p->GetPositionY(), p->GetPositionZ(), r.jumpLand.x, r.jumpLand.y,
                r.jumpLand.z);
            return;
        }
        // not in the air yet: wait for the jump, unless another spline took over or it never came (the route runs on as it was)
        uint32 const now = GameTime::GetGameTimeMS();
        if ((p->movespline->GetId() != r.jumpPriorId) || now - r.launchMs > kSplineStartMs)
            runs.erase(it);
        return;
    }
    if (p->movespline->GetId() != r.jumpSplineId)
    {
        runs.erase(it);   // a fight, a stop or a teleport took over in the air: its own movement goes on
        return;
    }
    if (!p->movespline->Finalized())
        return;
    // landed: the rest of the route at once, so the run goes on without a stand
    r.inAir = false;
    std::vector<G3D::Vector3> after = std::move(r.after);
    bool const run = r.afterRun;
    r.after.clear();
    if (after.size() < 2 || !p->IsAlive())
    {
        runs.erase(it);
        return;
    }
    after.front() = G3D::Vector3(p->GetPositionX(), p->GetPositionY(), p->GetPositionZ());
    LaunchRoute(p, std::move(after), run);
}

// ---- PostTeleportSnap -------------------------------------------------------

void PostTeleportSnap(Player* p)
{
    if (!p || !p->IsInWorld())
        return;
    // A teleport is still pending (delayed or waiting for its ack): the position here is the one being left, so the probe would judge
    // and snap the wrong place (WSG 2026-10-24: a bot's refused BG port logged an "off-mesh landing" on its Redridge spawn spot).
    if (p->IsBeingTeleported())
        return;
    Map* m = p->GetMap();
    if (!m)
        return;

    float const x = p->GetPositionX();
    float const y = p->GetPositionY();
    float const z = p->GetPositionZ();

    // Cheap probe: if Detour can reach the bot's current position, the
    // landing was fine and we exit silently.
    PathGenerator probe(p);
    if (!SehSafeCalculatePath(probe, x, y, z))
        return;
    PathType pt = probe.GetPathType();
    if (!(pt & (PATHFIND_FARFROMPOLY_START | PATHFIND_FARFROMPOLY_END | PATHFIND_NOPATH)))
        return;

    // Off-mesh landing. Try to recover via Detour's nearest poly first;
    // fall back to a top-down vmap probe if Detour gives nothing useful.
    G3D::Vector3 const& nearest = probe.GetActualEndPosition();
    float nx = nearest.x;
    float ny = nearest.y;
    float nz = nearest.z;

    if (!SnapToGround(p, nx, ny, nz))
    {
        // Last resort: probe directly under the current XY. If even that
        // fails the map has no ground here and we leave the bot alone —
        // the stuck-recovery escalation will take over.
        float top = m->GetHeight(p->GetPhaseShift(), x, y, MAX_HEIGHT, /*vmap*/ true);
        if (top <= INVALID_HEIGHT)
            return;
        nx = x;
        ny = y;
        nz = top + kGroundLiftY;
    }

    TC_LOG_INFO("playerbot.v2",
        "[BotMovement::PostTeleportSnap] {} off-mesh landing ({:.1f},{:.1f},{:.1f}) -> ({:.1f},{:.1f},{:.1f})",
        p->GetName(), x, y, z, nx, ny, nz);
    p->NearTeleportTo(nx, ny, nz, p->GetOrientation());
}

// ---- LiquidHurts --------------------------------------------------------------

namespace
{
bool LiquidSpellHurts(LiquidData const& ld)
{
    LiquidTypeEntry const* type = sLiquidTypeStore.LookupEntry(ld.entry);
    if (!type || !type->SpellID)
        return false;
    SpellInfo const* spell = sSpellMgr->GetSpellInfo(type->SpellID, DIFFICULTY_NONE);
    return spell && !spell->IsPositive();
}
}

bool LiquidCanHurt(LiquidData const& ld)
{
    return ld.type_flags.HasFlag(map_liquidHeaderTypeFlags::Magma) || LiquidSpellHurts(ld);
}

bool LiquidHurts(LiquidData const& ld, ZLiquidStatus st)
{
    if (st == LIQUID_MAP_NO_WATER)
        return false;
    if (ld.type_flags.HasFlag(map_liquidHeaderTypeFlags::Magma))
        return true;
    return (st & (LIQUID_MAP_IN_WATER | LIQUID_MAP_UNDER_WATER)) != 0 && LiquidSpellHurts(ld);
}

// ---- ClassifyDestinationLiquid ----------------------------------------------

LiquidVerdict ClassifyDestinationLiquid(Player* p, float x, float y, float z,
                                        LiquidData* outData /*= nullptr*/)
{
    if (!p)
        return LiquidVerdict::Dry;

    Map* m = p->GetMap();
    if (!m)
        return LiquidVerdict::Dry;

    // Decide the wade<->swim boundary against the bot's REAL collision height
    // (matches the client's per-model depth check), but floor it at
    // DEFAULT_COLLISION_HEIGHT. A smaller height would classify shallower water
    // as UNDER_WATER and start refusing the shoreline wading starter-zone hubs
    // depend on — flooring keeps the gate at-least-as-permissive as the
    // historical default while letting taller / mounted bots wade deeper.
    float const collisionHeight =
        std::max(p->GetCollisionHeight(), DEFAULT_COLLISION_HEIGHT);

    LiquidData liq{};
    ZLiquidStatus const zs = m->GetLiquidStatus(p->GetPhaseShift(), x, y, z,
                                                map_liquidHeaderTypeFlags::AllLiquids,
                                                &liq, collisionHeight);
    if (outData)
        *outData = liq;

    if (zs == LIQUID_MAP_NO_WATER || !LiquidMattersFor(p->IsAlive()))
        return LiquidVerdict::Dry;

    // A liquid that hurts is refused whatever its depth.
    if (LiquidHurts(liq, zs))
        return LiquidVerdict::Hazard;

    // Fully submerged for this bot's collision height => must swim: a
    // non-aquatic bot drowns, and the navmesh ends at the surface so there is
    // no walkable path below it anyway.
    //
    // Bitmask test, NOT exact-equality: GridMap/TerrainMgr OR in
    // LIQUID_MAP_OCEAN_FLOOR (0x10) whenever the probe sits within
    // GROUND_HEIGHT_TOLERANCE of the floor, so a bot on the BOTTOM of deep
    // water returns UNDER_WATER|OCEAN_FLOOR (0x18). Because routing probes the
    // ground-level Z, that floor case is the COMMON one — an `== UNDER_WATER`
    // test would miss it and wrongly allow walking into deep water. `& UNDER_
    // WATER` catches both 0x08 and 0x18; shallow IN_WATER|OCEAN_FLOOR (0x14)
    // and WATER_WALK|OCEAN_FLOOR (0x12) correctly stay Wadeable.
    if ((zs & LIQUID_MAP_UNDER_WATER) != 0)
        return LiquidVerdict::Swim;

    // ABOVE_WATER / WATER_WALK / IN_WATER / OCEAN_FLOOR: the bot's head stays
    // above the surface — wading depth, allowed (PathGenerator wades through).
    return LiquidVerdict::Wadeable;
}

// ---- NoPath storm ------------------------------------------------------------

namespace {
std::unordered_map<uint64, ::Playerbot::V2::Fleet::NoPathRun> g_noPathRun;
}

void NoteNoPath(Player const* p)
{
    if (p)
        ::Playerbot::V2::Fleet::NoteNoPath(g_noPathRun[p->GetGUID().GetCounter()], GameTime::GetGameTimeMS());
}

bool NoPathStorm(Player const* p)
{
    if (!p)
        return false;
    auto it = g_noPathRun.find(p->GetGUID().GetCounter());
    return it != g_noPathRun.end() && ::Playerbot::V2::Fleet::NoPathStorm(it->second, GameTime::GetGameTimeMS());
}

void ClearNoPath(Player const* p)
{
    if (p)
        g_noPathRun.erase(p->GetGUID().GetCounter());
}

} // namespace Playerbot::BotMovement
