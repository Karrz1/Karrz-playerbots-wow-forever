// PlayerbotMovement.h
//
// Unified bot-movement helpers used by PlayerbotAPI and by the V2 module's
// setup pipeline. Centralises the "treat the bot like a smart creature"
// invariants we want everywhere a bot is repositioned:
//
//   * Z is always snapped to a real walkable surface (no falling through
//     the world, no spawning inside geometry).
//   * Cross-map and same-map teleports probe the destination ground before
//     committing, so a stale POI / hand-curated coord doesn't drop the bot
//     onto a navmesh hole.
//   * Jumps and other ballistic moves refuse to launch into walls / closed
//     doors / cliff faces.
//   * Off-mesh recovery (FARFROMPOLY_START) re-snaps the bot to the nearest
//     valid navmesh poly before the bot logic re-emits movement.
//
// Inspiration: mod-playerbots' SearchForBestPath / CheckCollisionAndGetValidCoords
// (AzerothCore module), mapped onto TrinityCore's PathGenerator + vmap/mmap
// APIs. The helpers operate purely on TrinityCore primitives (no module
// includes) so they live next to PlayerbotAPI in the core-side surface.
//
// All entry points run on the world thread.

#pragma once

#include "Define.h"
#include "Position.h"
#include "PathLiquid.h"

#include <cstddef>
#include <vector>
#include <G3D/Vector3.h>

class Map;
class Player;
class Unit;
class PathGenerator;
struct LiquidData;   // declared in MapDefines.h (included transitively in the .cpp)
enum ZLiquidStatus : uint32;   // MapDefines.h
// WorldLocation is declared in Position.h (included above) as `class WorldLocation : public Position`.

namespace Playerbot::BotMovement {

// Detour `dtNavMeshQuery` can ACCESS_VIOLATION when a navmesh tile gets
// unloaded mid-query (e.g. grid stream-out racing the path build). MSVC
// /EHsc can't translate SEH to a C++ exception, so the only safe option
// is __try/__except in a helper whose stack frame has no objects with
// destructors. Returns false on SEH fault (treat as path-failed).
bool SehSafeCalculatePath(PathGenerator& path, float x, float y, float z) noexcept;
// The same, for a path from (sx, sy, sz) instead of the owner's position
// (raid stand-point validation: is the point on the tank's floor).
bool SehSafeCalculatePathFrom(PathGenerator& path, float sx, float sy, float sz, float x, float y, float z) noexcept;

// SEH-guarded raw dtNavMeshQuery::findNearestPoly probe for diagnostics
// ([path_fail_ep] endpoint introspection). Same tile-race AV hazard as
// CalculatePath — the diag probe shipped WITHOUT this guard and crashed
// the world thread twice within minutes of boot (2026-06-12, full WER
// dumps: dtVlerp <- closestPointOnDetailEdges <- findNearestPoly <-
// API::move_to log_path_fail; boot-time mass logins maximize path
// failures so the probe hammered half-loaded tiles). Returns 1 when a
// poly resolves, 0 when none, -1 on SEH fault (assertion failures
// continue-search per the SehSafeMapUpdate policy). The dtQueryFilter
// and float arrays live in the CALLER's frame — this helper's frame
// must stay destructor-free for __try.
// nearestOut (optional, float[3] in Detour order) receives the snapped
// point when a poly resolves — NearestNavPoint consumes it.
int SehSafeNearestPolyProbe(void const* query, float const* detourPt,
                            float const* extents, void const* filter,
                            float* nearestOut = nullptr) noexcept;

// Snap (x, y, z) to a safe walkable Z. Layered fallbacks:
//   1. Player::UpdateAllowedPositionZ — vmap/mmap composite (wrapped in
//      try/catch for the BIH "invalid node overlap" race).
//   2. Map::GetWaterOrGroundLevel — swim-aware ground for the player's
//      collision height.
//   3. Map::GetHeight(MAX_HEIGHT) — top-down vmap probe.
// Mutates `z` in place. Returns true if a real surface was found; false
// means caller should refuse the move (no ground at this XY).
bool SnapToGround(Player* p, float x, float y, float& z);

// Ground height at (x, y) for a computed stand point. The search starts a
// few yards ABOVE the hint (Player::UpdateAllowedPositionZ starts 0.5y above
// it): a slot computed with the owner's / anchor's Z that lies beside a rock or
// ledge higher than that would otherwise resolve to the terrain UNDER the
// collision mesh and plant the bot inside it. Returns the highest walkable
// surface at or below hint+kGroundProbeUp; `ok` is false (result == hint)
// when no surface is found. Logs "[ground] <bot> <where> z hint=.. ground=.."
// (playerbot.v2, 1 per 10 s per bot, only when |delta| > 1.0).
// Playerbot.Behavior.GroundSnap = 0 restores the plain hint passthrough.
float GroundZ(Player* p, float x, float y, float zHint, char const* where, bool* ok = nullptr);

// GroundZ without the [ground] log and without touching `out` on a miss: the highest surface at or 3 y above zHint, searched 40 y down.
// For callers that sample many points (the follow-drop ray walk); false when there is none.
bool ProbeGround(Player* p, float x, float y, float zHint, float& out);

// The bot stands on a dungeon's terrain grid with a model's floor 1.5-8 y over its head: under the floor of a room (Shadowfang Keep,
// bug 652: under Rethilgore's room at z 77.2, the floor at 81.18). `floorZ` = that floor. For the scenario check (Diagnostics/
// ScenarioMonitor.h under_floor); a cave or a bridge over the grid can read the same, so it is no movement rule.
bool UnderModelFloor(Player* p, float& floorZ);

// Snap target (tx,ty,tz) to the nearest WALKABLE navmesh polygon point as
// seen from `p` (its map / instance / phase), searching a box of half-extents
// `hxy` horizontal and `hz` vertical around the target. Unlike SnapToGround
// (which only adjusts Z straight DOWN at the same X/Y) this finds a laterally
// OFFSET walkable point — e.g. the rim ledge ~10y beside an elevator platform-
// centre that hovers over the open shaft at the top of its travel. Writes the
// snapped world point to `out` and returns true; false when no walkable poly
// is within the box, or the map has no navmesh loaded for the tile.
//
// The horizontal extent must be wide enough to clear the moving-platform
// footprint (which is carved OUT of the static navmesh) and reach the
// surrounding floor: ~14-16y for city lifts. Detour caps a findNearestPoly
// box at ~128 overlapped polys, so keep `hz` modest (≤8y) to avoid grabbing a
// poly from a different elevator floor. Runs on the world thread (queries the
// live navmesh); never call from an bot worker.
bool NearestNavPoint(Player* p, float tx, float ty, float tz,
                     float hxy, float hz, Position& out);

// A bot standing on a scrap of navmesh that no path leaves: a few polygons of a rocky slope that Recast kept apart from the floor
// around them (fewer than kMeshIslandPolys polygons reached by links of any kind). A player walks on and off such a scrap, the
// bot got there on foot in a fight, but every path from it ends on its own edge. blackmaw_full af61 (22 Nov): the tank stood
// 120 s on 6 polygons of the slope at (3589.1,3348.0,274.2); the floor the group stood on was 5.9 y away and 4.5 y up, with four
// more scraps of 2 to 19 polygons in between. Finds the nearest point of a region of at least kMeshIslandPolys polygons, at most
// maxYd away on the level and 6 y up or down, with a clear line and ground under every yard of the step. Writes it to `out` and returns true; false when the bot is
// not on such a scrap or no walkable step off it exists. World thread (or a bot logic thread with its own navmesh queries).
constexpr int kMeshIslandPolys = 64;
bool MeshIslandExit(Player* p, float maxYd, Position& out, int* islandPolys = nullptr);

// Snapshot builds that run beside other builds of the SAME map must not load grids: a grid load adds creatures and navmesh
// tiles while the other threads are reading them. While a ScopedDeferGridLoads is alive on a thread, EnsureGridForQuery
// hands a grid that is not loaded yet to the world thread (LoadDeferredGrids, after the build barrier) and returns false, so
// the caller has no answer for this build and gets the real one on the next build. Without the scope it loads the grid at
// once and returns true, exactly as before.
class ScopedDeferGridLoads
{
public:
    ScopedDeferGridLoads();
    ~ScopedDeferGridLoads();
    ScopedDeferGridLoads(ScopedDeferGridLoads const&) = delete;
    ScopedDeferGridLoads& operator=(ScopedDeferGridLoads const&) = delete;
private:
    bool previous_;
};
// Bot logic threads (the rule worker pool, AiWorkerPool) run their rules while the map threads update. For the life of a
// ScopedBotLogicThread, EnsureGridForQuery never touches the map: it hands the grid to the world thread and returns true, so
// the search runs on the tiles that are loaded now. The worker pool sets it once per thread, next to a
// MMAP::ScopedThreadNavMeshQuery (own navmesh queries, searches under the navmesh read lock).
// True on a bot logic thread (inside a ScopedBotLogicThread): the map threads may be changing the maps right now.
bool InBotLogicThread();
class ScopedBotLogicThread
{
public:
    ScopedBotLogicThread();
    ~ScopedBotLogicThread();
    ScopedBotLogicThread(ScopedBotLogicThread const&) = delete;
    ScopedBotLogicThread& operator=(ScopedBotLogicThread const&) = delete;
private:
    bool previous_;
};
bool EnsureGridForQuery(Map* m, float x, float y);
// World thread only, after the build barrier: loads the grids the builds asked for. Returns how many requests it handled.
size_t LoadDeferredGrids();

// Strict line-of-sight check used by ballistic moves (jump, charge).
// Returns true if the straight line from src to dst is clear of static
// vmap collision (walls, closed doors, terrain). Cheap (single vmap
// raycast).
bool LineIsClear(Player* p, float sx, float sy, float sz,
                            float dx, float dy, float dz);

// Wrap Player::NearTeleportTo with full safety: SnapToGround + a
// PathGenerator FARFROMPOLY_START rescue (if the snapped position still
// sits off the navmesh, jump to the nearest poly Detour can find).
// Refuses in combat / mid-cast like the underlying TC primitive.
// Returns true on success.
// navmesh_point: the caller took (x,y,z) from the navmesh (NearestNavPoint), so a walkable poly is
// known to be there. A failed vmap/height probe (no height data at a dungeon entrance) then keeps z
// instead of refusing; every other safety check still applies.
bool SafeNearTeleport(Player* p, float x, float y, float z, float o, bool navmesh_point = false);

// Wrap Player::TeleportTo (cross-map) with destination ground probe via
// Map::GetHeight when the target map is already loaded. If the requested
// Z is significantly above the queried ground (>50y — the same threshold
// BotSetupPipeline used before this helper existed), snap to ground+2
// and WARN-log so the upstream data table can be fixed.
//
// Caller passes the same TELE_TO_* flag set they'd give to
// Player::TeleportTo (typically TELE_TO_GM_MODE for bots).
// Returns true if Player::TeleportTo returned true.
bool SafeTeleport(Player* p, uint32 map_id, float x, float y, float z, float o,
                  uint32 options);

// WorldLocation overload — convenience wrapper for callers that already
// have a packed location (BG entry point, GlobalStuckRescue homebind /
// capital fallback, owner-issued .playerbot teleport).
bool SafeTeleport(Player* p, WorldLocation const& loc, uint32 options);

// Unstick hop with obstacle-aware bearing selection. An unstick jump fired
// at the bot's current facing almost always launches INTO whatever wedged
// it (the bot jammed while walking toward its goal, so it's still pointing
// at the wall). Tries a fan of bearings — current facing, ±90°, then 180°
// (reverse out of a dead-end pocket) — and takes the first whose landing
// has real ground (SnapToGround) and a clear arc chord (LineIsClear). Faces
// the chosen bearing, then MoveJump `forward` yards. Returns true if a hop
// was launched; false if every bearing was blocked / groundless (caller
// should escalate recovery rather than launch into geometry).
bool TryUnstickJump(Player* p, float forward);

// Validate the bot's CURRENT position after a server-side teleport (BG
// port, accept_summon, hearth post-cast). If the bot is significantly
// off-mesh / sitting in geometry / floating in mid-air, SafeNearTeleport
// it onto the nearest valid surface. Cheap when the landing is fine
// (single PathGenerator probe).
void PostTeleportSnap(Player* p);

// A bot standing `minGap`..`maxGap` yards above the ground under it (a teleport destination a few yards over the floor: the
// AB / WSG start points) drops to the floor with a falling spline. A real player falls client-side; a headless bot never does.
// False (nothing done) when it is moving, flying, swimming, on a vehicle / transport / taxi, or the ground is not in range.
bool SettleToGround(Player* p, float minGap = 2.0f, float maxGap = 30.0f);

// The test SettleToGround makes, without moving anything: true when the bot stands still `minGap`..`maxGap` yards above the ground
// under it, with `ground` set to that ground. Same exclusions (moving, flying, swimming or deep water, vehicle / transport / taxi).
// In a dungeon the terrain grid under a gap in a floor model is no ground to fall to (the floor beside the gap is, or nothing).
bool HoverGap(Player* p, float minGap, float maxGap, float& ground);

// Deep water at (x, y) for this bot (see Api/BotSwim.h): water (not magma or slime) over a floor more than the bot's height under the
// surface, asked from in it and not from a bridge or a deck above it. True with `swimZ` = where the bot floats, its head out.
// `keepMargin`: water this much shallower than the bot's height still counts (a bot already swimming keeps swimming until the floor
// comes clearly closer, Swim::kSwimExitMargin).
bool SwimLevel(Player* p, float x, float y, float zHint, float& swimZ, float keepMargin = 0.0f);

// A headless bot in deep water swims as a player's client would make it: the swimming flag on (swim animation and swim speed for
// every viewer), off again on land, and a bot standing still in deep water floats at its swim z, not on the floor and not on top of
// the water. World thread, once per bot per world tick (throttled inside). Leaves a client-driven player alone.
void UpdateSwimState(Player* p);

// Travel jumps (Playerbot.World.TravelJumpsPerMinute, 0 = off). Real players on live jump about three times per minute of running
// (14 captures, 1714 players, LIVE-BEHAVIOUR-1211); a bot ran its whole road flat. A headless bot running a route spline
// (LaunchRoute) now and then jumps the next stretch of its own path: a straight, level, dry piece of the route it was already on,
// so it lands where it would have run anyway, and the rest of the route goes on from there the moment it lands.
// LaunchRoute: the bot runs `pts` (its own place first) as one spline, motion type WAYPOINT; a route asked for while a jump is in
// the air is kept and run on landing instead. UpdateTravelJump: maybe jump (tier cadence). FinishTravelJump: every frame: the kept
// route starts on landing. World thread only.
void LaunchRoute(Player* p, std::vector<G3D::Vector3>&& pts, bool run);
void UpdateTravelJump(Player* p);
void FinishTravelJump(Player* p);

// Per-point liquid classification for the routing layer. Mirrors the WoW
// client's per-cell + depth liquid model:
// the destination POINT is probed (never the whole tile/chunk — a chunk is
// routinely half-water / half-dry), and the wade<->swim boundary is decided
// against the bot's REAL collision height (Unit::GetCollisionHeight()), so a
// tall / mounted bot correctly wades deeper than a gnome.
//
// The collision height is floored at DEFAULT_COLLISION_HEIGHT (2.03128) so the
// gate is never MORE restrictive than the historically-tuned default: a smaller
// collision height would flip shallow points to "submerged" and start refusing
// the shoreline wading that starter-zone quest hubs (Ratchet, Booty Bay, Echo
// Isles) depend on. Flooring keeps it at-least-as-permissive while letting
// taller bots wade deeper (more accurate, never stricter).
enum class LiquidVerdict : uint8
{
    Dry,       // no liquid at the point — plain walkable ground
    Wadeable,  // liquid present but the bot's head stays above it (wade / water-walk)
    Swim,      // bot would be fully submerged for its collision height (drowns)
    Hazard,    // a liquid that hurts there (LiquidHurts)
};

// The liquid in `ld` can hurt a player, the way the core applies liquids: magma burns (the lava damage of Player::HandleDrowning, or the
// liquid's own spell), any other liquid only through a harmful spell on its LiquidType row (Unit::UpdateLiquidStatusOnPositionChange).
// Slime has no damage of its own: the core's slime damage is switched off (Player.cpp, UNDERWATER_INSLIME).
bool LiquidCanHurt(LiquidData const& ld);

// The liquid in `ld` hurts a player whose liquid status is `st` (from the same Map::GetLiquidStatus probe). Magma: whenever it is there
// at all, as before (the callers that care test contact themselves). A liquid's spell: only once the player is in it, IN_WATER or
// UNDER_WATER, which is when Unit::UpdateLiquidStatusOnPositionChange casts it (IsInWater); on the surface it does nothing.
// naxx_thaddius 1114g / 1115a: Thaddius' room has a sheet of Naxxramas - Slime (liquid type 21, spell 28801) lying on its floor at
// z 292.8, so a bot on the floor stands on its surface (WATER_WALK). 1262 moves to the floor were refused as "Magma", the tanks
// could not reach Stalagg and Feugen, and in 1500 s nobody standing on that floor took any damage from it.
bool LiquidHurts(LiquidData const& ld, ZLiquidStatus st);

// Classify the liquid at destination point (x,y,z) for `p`. See LiquidVerdict.
// Optionally returns the raw LiquidData (level / depth_level / type_flags /
// entry) via `outData` for diagnostics. Returns Dry for a null player/map.
// This is the single source of truth for the routing layer's water policy;
// PlayerbotAPI::move_to and TryTerrainWalkFallback both go through it.
LiquidVerdict ClassifyDestinationLiquid(Player* p, float x, float y, float z,
                                        LiquidData* outData = nullptr);

// True when a verdict means the routing layer must NOT issue a ground
// MovePoint to the point (Swim or Hazard). Dry / Wadeable are passable.
constexpr bool IsLiquidImpassableForWalk(LiquidVerdict v)
{
    return v == LiquidVerdict::Swim || v == LiquidVerdict::Hazard;
}

// Optional policy hook set by the module: how ground moves of `p` treat liquid (see PathLiquid.h). In a city the navmesh routes
// through canals: an ungrouped bot must have a dry route or does not move, a follower takes a dry route when one exists.
// Null = LiquidPolicy::None.
extern LiquidPolicy (*g_LiquidPathPolicy)(Player* p);

// How often the path calls from a bot's spot have failed with no route (NoPath, or a destination off the mesh), per window of three
// minutes (Fleet/CityLayer.h). The stranded watch reads it: a bot in a pocket with void all round it fails once a second and never
// moves far enough for the idle watch to see it stand still. World thread.
void NoteNoPath(Player const* p);
bool NoPathStorm(Player const* p);
void ClearNoPath(Player const* p);

} // namespace Playerbot::BotMovement
