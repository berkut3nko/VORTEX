module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

module vortex.sim:castplan;

import vortex.math;
import vortex.voxel;
import :simulation;
import :worldop;
import :blast;
import :zones;
import :player;
import :rules;
import :cellset;
import :spell;
import :gesture;
import :propagate;
import :knit;
import :cast;

// The cast pipeline's planners and their shared helpers (cleanup.md R5): CastSpell (Cast.cpp) runs one CastPlanner
// through its steps; each spell family plans in its own file (CastFlow, CastPlume, CastBore, CastBurst, CastDrawn),
// the ops land in CastApply.cpp, the follow-ups run in CastScheduled.cpp, the geometry is in CastHelpers.cpp. An
// internal partition: nothing outside vortex.sim sees it.

namespace vortex::sim::castplan {

    inline constexpr uint64_t kPropagateVisitWork = 1;
    inline constexpr uint32_t kCastFxBytes = 33;
    inline constexpr uint32_t kZoneCancelBytes = 7;

    /// The six face steps (+x, -x, +y, -y, +z, -z): the order every skin and contact test reads them in.
    inline constexpr std::array<glm::ivec3, 6> kFaceSteps = {glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0), glm::ivec3(0, 1, 0),
                                                             glm::ivec3(0, -1, 0), glm::ivec3(0, 0, 1), glm::ivec3(0, 0, -1)};

    inline int64_t Dot(const glm::i64vec3& a, const glm::i64vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    inline int64_t Length(const glm::i64vec3& d) { return static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(Dot(d, d)))); }

    inline double QPerMetre(const voxel::World& world) { return 16.0 / static_cast<double>(world.VoxelSize()); }

    inline glm::ivec3 ToQ(const glm::dvec3& metres, double q) {
        return {static_cast<int32_t>(std::llround(metres.x * q)), static_cast<int32_t>(std::llround(metres.y * q)),
                static_cast<int32_t>(std::llround(metres.z * q))};
    }

    inline bool InsideWalls(const OperatorWalls& walls, const glm::ivec3& v) {
        return glm::all(glm::greaterThanEqual(v, walls.min)) && glm::all(glm::lessThan(v, walls.max));
    }

    inline bool BoxesMeet(const glm::ivec3& aMin, const glm::ivec3& aMax, const glm::ivec3& bMin, const glm::ivec3& bMax) {
        return glm::all(glm::lessThan(aMin, bMax)) && glm::all(glm::lessThan(bMin, aMax));
    }

    inline uint8_t TeamBit(TeamId team) { return team < 8 ? static_cast<uint8_t>(1u << team) : uint8_t{0}; }

    inline glm::ivec3 AxisNormal(const glm::vec3& n) {
        const glm::vec3 a = glm::abs(n);
        if (a.x >= a.y && a.x >= a.z) return {n.x < 0.0f ? -1 : 1, 0, 0};
        if (a.y >= a.z) return {0, n.y < 0.0f ? -1 : 1, 0};
        return {0, 0, n.z < 0.0f ? -1 : 1};
    }

    inline bool IsFilm(const voxel::MaterialLibrary& materials, uint8_t id) {
        return id != 0 && (materials.Get(voxel::kWorldPalette, id).flags & voxel::MaterialFlag_Film) != 0;
    }

    inline uint8_t FaceOf(const glm::ivec3& n) {
        for (int axis = 0; axis < 3; ++axis)
            if (n[axis] != 0) return static_cast<uint8_t>(axis * 2 + (n[axis] < 0 ? 1 : 0));
        return 0;
    }

    inline glm::ivec3 AimOf(const glm::vec3& dir) {
        const glm::dvec3 d = glm::normalize(glm::dvec3(dir));
        return {static_cast<int32_t>(std::lround(d.x * 16384.0)), static_cast<int32_t>(std::lround(d.y * 16384.0)),
                static_cast<int32_t>(std::lround(d.z * 16384.0))};
    }

    inline uint8_t DispelKinds(ZoneKind kind) { return kind == ZoneKind::Lift || kind == ZoneKind::Chill || kind == ZoneKind::Pin ? 1u : 0u; }

    inline bool IsHeld(const PlayerState& state) {
        return state.rootLeft > 0 || state.pinLeft > 0 || (state.status & (PlayerStatus_Rooted | PlayerStatus_Pinned)) != 0;
    }

    /// A voxel the operators stop at and a fill rests on: not open (a wall reads as support).
    inline bool IsSupportId(uint8_t id) { return !IsOpenId(id); }

    /// A cell with support on one of its six faces (read in kFaceSteps order, stopping at the first).
    inline bool IsSkin(VoxelCache& cache, const glm::ivec3& c) {
        for (const glm::ivec3& f : kFaceSteps)
            if (IsSupportId(cache.Get(c + f))) return true;
        return false;
    }

    /// The voxel box [min, max) of `cells` (empty for none).
    inline void CellBox(std::span<const glm::ivec3> cells, glm::ivec3& min, glm::ivec3& max) {
        if (cells.empty()) {
            min = max = glm::ivec3(0);
            return;
        }
        min = glm::ivec3(std::numeric_limits<int32_t>::max());
        max = glm::ivec3(std::numeric_limits<int32_t>::min());
        for (const glm::ivec3& c : cells) {
            min = glm::min(min, c);
            max = glm::max(max, c + glm::ivec3(1));
        }
    }

    /// Ticks to travel `distQ` (q) at `speedMs`: ceil(dist * 60 / speed); 0 for a speed of 0.
    inline uint32_t TravelTicks(const SpellTable& table, uint64_t distQ, uint32_t speedMs) {
        if (speedMs == 0) return 0;
        const uint64_t per = uint64_t{speedMs} * std::max<uint32_t>(table.metreQ, 1);
        return static_cast<uint32_t>(std::min<uint64_t>((distQ * 60 + per - 1) / per, 0xFFFFFFu));
    }

    inline int64_t SegmentQ(const glm::ivec3& a, const glm::ivec3& b) {
        const glm::i64vec3 d = glm::i64vec3(b) - glm::i64vec3(a);
        return static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(Dot(d, d))));
    }

    /// The point `num / den` of the way from a to b (q, rounded toward a).
    inline glm::ivec3 Along(const glm::ivec3& a, const glm::ivec3& b, int64_t num, int64_t den) {
        const glm::i64vec3 d = glm::i64vec3(b) - glm::i64vec3(a);
        return a + glm::ivec3(d * num / std::max<int64_t>(den, 1));
    }

    inline uint32_t ZoneStartBytes(const Zone& zone) {
        if (zone.shape.kind == voxel::kShapeCapsule) return 42;
        if (zone.shape.kind == voxel::kShapeCylinder) return 32;
        return 30;
    }

    inline BlastResult GroupOf(AppliedOp applied) {
        BlastResult group;
        group.islandsSearched = true;
        group.ops.push_back(std::move(applied));
        return group;
    }

    /// A y-cylinder shape (q).
    inline voxel::ShapeQ CylinderShape(const glm::ivec3& centre, uint16_t radiusQ, uint16_t halfHeightQ) {
        voxel::ShapeQ shape;
        shape.kind = voxel::kShapeCylinder;
        shape.a = centre;
        shape.radiusQ = radiusQ;
        shape.halfHeightQ = halfHeightQ;
        return shape;
    }

    /// A capsule shape (q).
    inline voxel::ShapeQ CapsuleShape(const glm::ivec3& a, const glm::ivec3& b, uint16_t radiusQ) {
        voxel::ShapeQ shape;
        shape.kind = voxel::kShapeCapsule;
        shape.a = a;
        shape.b = b;
        shape.radiusQ = radiusQ;
        return shape;
    }

    /// The box of a plume's cells grown by `margin` (voxels) on every side: a CellSet's bit box (cleanup.md P2).
    inline CellSet PlumeCellSet(const PlumeResult& plume, int32_t margin) {
        glm::ivec3 lo = plume.front.empty() ? glm::ivec3(0) : plume.front.front(), hi = lo;
        for (const auto* cells : {&plume.rise, &plume.run, &plume.front})
            for (const glm::ivec3& c : *cells) {
                lo = glm::min(lo, c);
                hi = glm::max(hi, c);
            }
        return CellSet(lo - glm::ivec3(margin), hi + glm::ivec3(margin + 1));
    }

    /// A column set (x, z; y is 0) over the voxels of the points `line` (q) grown by `margin` voxels.
    inline CellSet ColumnSet(std::span<const glm::ivec3> line, int32_t margin) {
        glm::ivec3 lo = line.empty() ? glm::ivec3(0) : line.front() >> 4, hi = lo;
        for (const glm::ivec3& p : line) {
            lo = glm::min(lo, p >> 4);
            hi = glm::max(hi, p >> 4);
        }
        return CellSet(glm::ivec3(lo.x - margin, 0, lo.z - margin), glm::ivec3(hi.x + margin + 1, 1, hi.z + margin + 1));
    }

    // --- geometry and hit tests (CastHelpers.cpp) -----------------------------------------------------

    /// The point minus the nearest point of the segment a-b (q; as ApplyZones computes it).
    glm::i64vec3 FromSegment(const glm::i64vec3& p, const glm::i64vec3& a, const glm::i64vec3& b);
    /// The voxel box [min, max) that holds a zone's shape.
    void ZoneVoxelBox(const Zone& zone, glm::ivec3& min, glm::ivec3& max);
    /// The squared distance (q^2) from `p` to a zone's centre: a sphere's centre, the segment of a capsule, the axis of a
    /// y-cylinder (a tall Updraft column is dispelled from anywhere along it), the box of a box.
    int64_t ZoneCentreDistanceSq(const Zone& zone, const glm::i64vec3& p);
    /// What a zone does to a body at `p` (q), cm/s, with the distance used to order the bodies. False: outside.
    bool ZoneKick(const Zone& zone, const glm::i64vec3& p, int64_t rampQ, glm::i64vec3& kick, int64_t& len);
    /// The ray's first meeting with an upright capsule (feet, radius r, height h); -1 if none within maxT.
    double RayCapsule(const glm::dvec3& o, const glm::dvec3& d, const glm::dvec3& feet, double r, double h, double maxT);
    /// A target a spell treats as an enemy: a player that is not the caster, of a team (a player of kNoTeam, in a
    /// sandbox session or the offline game, never stops a spell), not of the caster's team and not of its party.
    bool Hostile(const SpellCast& cast, const SpellTarget& t);

    /// The first enemy capsule (a hostile target or a stopper) the ray from `o` along the unit `d` meets within `maxT`. A
    /// projectile does `perTick` metres a tick and is at `o` `since` ticks after the cast: it meets a moving stopper on its way (0: a ray).
    struct EnemyHit {
        double t = -1.0;
        uint8_t player = 0;
        uint16_t goblin = 0;
    };
    EnemyHit FirstEnemy(const glm::dvec3& o, const glm::dvec3& d, double maxT, const SpellCast& cast, std::span<const SpellTarget> targets,
                        const PlayerTuning& tuning, double perTick = 0.0, uint32_t since = 0);
    /// The first enemy on Flow's integer arc (the positions TraceArc walks), up to `ticks` segments; the last segment
    /// ends at `lastQ` when the arc met terrain there. On a hit: `point` (metres) and `tick` (1 = the first).
    EnemyHit ArcEnemy(const ArcParams& ap, uint32_t ticks, bool endsAtTerrain, const glm::ivec3& lastQ, double q, const SpellCast& cast,
                      std::span<const SpellTarget> targets, const PlayerTuning& tuning, glm::dvec3& point, uint32_t& tick);

    /// The voxels whose box overlaps `box` grown by `grow` metres.
    bool VoxelInBox(const glm::ivec3& v, double vs, const math::AABB& box, double grow);

    /// What a fill or a band must leave free at this tick: the players' capsules grown by one voxel and the boxes of
    /// the rigid bodies near `cellsMin`..`cellsMax` (voxels, inclusive).
    struct FillGuard {
        std::vector<math::AABB> players;
        std::vector<math::AABB> bodies;
        double vs = 0.125;

        FillGuard(Simulation& simulation, const PlayerTuning& tuning, std::span<const SpellTarget> targets, const glm::ivec3& cellsMin,
                  const glm::ivec3& cellsMax);
        bool Takes(const glm::ivec3& v) const;
    };

    enum class SpawnCell : uint8_t { Free, Own, Enemy };
    SpawnCell SpawnCellOf(std::span<const SpawnArea> spawns, TeamId team, const glm::ivec3& v);
    bool MeetsEnemySpawn(std::span<const SpawnArea> spawns, TeamId team, const glm::ivec3& min, const glm::ivec3& max);

    uint16_t TakeZoneId(CastContext& ctx, const ZoneSet& zones);
    void Schedule(CastContext& ctx, ScheduledAction action);

    /// The ray of a cast that needs a hit face: terrain, or a Dynamic / Rubble body in front of it.
    struct FaceHit {
        bool hit = false;
        glm::dvec3 point{0.0};
        glm::ivec3 normal{0, 1, 0};
        glm::ivec3 seed{0};   ///< s0: the cell in front of the hit face
    };
    /// The server's spell ray (magic.md "Inputs every operator shares"): World::Raycast; at a film voxel (pitch) the ray
    /// steps on voxel by voxel out of the films (a DDA from the voxel it met), and from the first air voxel
    /// World::Raycast traces again; at most 8 films, after that the last film counts as the hit.
    voxel::WorldRayHit SpellRaycast(const voxel::World& world, const voxel::MaterialLibrary& materials, const glm::dvec3& eye,
                                    const glm::vec3& dir, float range);
    /// The support voxels face-adjacent to `cells` that `map` changes (Thermal's Contact for Heat), in (z, y, x) order.
    std::vector<glm::ivec3> ContactChangedBy(VoxelCache& cache, std::span<const glm::ivec3> cells, const voxel::TurningMap& map);
    FaceHit CastFaceRay(Simulation& simulation, const SpellCast& cast, float range);
    /// A projectile stopped at an enemy at `point` (metres): the hit is that point, the seed the open cell over the
    /// ground under it (at most 4 m down), else the point's own cell, with an upward face.
    FaceHit StopFace(const voxel::World& world, const OperatorWalls& walls, const glm::dvec3& point);
    /// The Dash's path from `feet` along `dir` (unit, horizontal): the capsule (lifted by the step height, which the
    /// move climbs) in steps of `stepM`, at most `maxSteps`; the steps kept before the first that meets a collider.
    uint32_t TraceDash(const voxel::World& world, const OperatorWalls& walls, const voxel::MaterialLibrary& materials,
                       const PlayerTuning& tuning, const glm::dvec3& feet, const glm::dvec2& dir, double stepM, uint32_t maxSteps,
                       uint32_t& visits, uint32_t& chunksRead);
    /// The polyline without repeated points, cut at `maxQ` of length and, when shorter than `minQ`, its last segment
    /// extended to reach it. `lengthQ`: the length of what is returned (floored segment lengths).
    std::vector<glm::ivec3> ClampPolyline(std::span<const glm::ivec3> points, uint32_t minQ, uint32_t maxQ, uint32_t& lengthQ);
    /// A voxel that is not air within `radiusQ` of the point `p` (q): the 27 voxels round it first.
    bool NearSupport(VoxelCache& cache, const glm::ivec3& p, uint32_t radiusQ);
    /// The topmost solid voxel under `v`: searched up at most `up` voxels while the one above is solid when `v` is
    /// solid, else down at most `down`. False when there is none in reach, or it is a wall.
    bool GroundUnder(VoxelCache& cache, const glm::ivec3& v, int32_t up, int32_t down, glm::ivec3& ground);
    /// The ticks after a Lift's start at which a rider's feet first reach each of `levelsQ` (Rising Spire's band timing;
    /// a server decision, in double). See CastHelpers.cpp.
    std::vector<uint32_t> LiftReachTicks(double qPerMetre, int64_t baseQ, int64_t topQ, int64_t strengthCmS, int64_t hoverQ,
                                         std::span<const int64_t> levelsQ, uint32_t maxTicks);
    /// The distance (metres) from `centre` to an upright capsule (feet, radius r, height h): 0 inside.
    double CapsuleDistance(const glm::dvec3& centre, const glm::dvec3& feet, double r, double h);
    /// The point `distQ` along the polyline `path` whose point i lies `cum[i]` along it, and the segment it lies on.
    glm::ivec3 PathPoint(std::span<const glm::ivec3> path, std::span<const int64_t> cum, int64_t distQ, size_t& segment);
    /// Firestorm Sweep's slab test on quantised feet (ScheduledKind::Sweep): along the horizontal a-b, within the radius
    /// across it, from `belowQ` under a.y to halfHeightQ over it.
    bool SweepHolds(const voxel::ShapeQ& slab, const glm::ivec3& feetQ, int64_t belowQ);

    /// One column of a drawn shape: its ground voxel and how far along the line it lies (q).
    struct DrawnColumn {
        glm::ivec3 ground{0};   ///< the ground voxel; for a hung column, the line's own voxel
        size_t segment = 0;
        bool hung = false;      ///< no ground in reach under the line: the shape hangs from the line
    };
    /// The columns of a shape drawn along `line` (q): see CastHelpers.cpp.
    std::vector<DrawnColumn> DrawnColumns(VoxelCache& cache, std::span<const glm::ivec3> line, uint32_t halfWidthQ, int32_t upVoxels,
                                          int32_t downVoxels, uint32_t& visits);

    // --- the plan of one cast --------------------------------------------------------------------------

    /// One planned zone, whether a Punch may end it, and its damage at its tick.
    struct PlannedZone {
        Zone zone;
        bool dispellable = false;
        uint16_t damage = 0;
    };

    /// An op applied at T_run, and the registry owner (an index into the planned owners) that records it.
    struct PlannedOp {
        WorldOp op;
        int owner = -1;
    };

    /// A band of conjured matter, run at T_run + max(flight + `along`, `minTicks`) + `extra` (the guard runs again on its
    /// tick), and the registry owner (an index into the planned owners) that records it.
    struct PlannedBand {
        WorldOp op;
        uint32_t along = 0;
        uint32_t minTicks = 0;
        uint32_t extra = 0;
        int owner = -1;
    };

    /// Firestorm Sweep's hit test of one step of the front.
    struct SweepStep {
        voxel::ShapeQ slab;
        uint32_t tick = 0;
    };

    /// A zone that waits at least `minStart` ticks after T_run (a rune arms after a second).
    struct ZoneExtra {
        uint32_t minStart = 0;
        bool rune = false;
        glm::ivec3 runeFloor{0};
        std::vector<glm::ivec3> peaks;   ///< Ice Peaks: the spikes' middle columns (ZoneOwner::peaks)
    };

    /**
     * The state of one CastSpell call (magic.md "The cast pipeline"): the request and its gesture as Prepare reads them,
     * the plan a family planner fills (nothing is applied while planning), then the flight, the spawn guard, the caps,
     * the mana and Apply, in that order. A planner returns SpellRefusal::None when it planned, else the refusal; `out`
     * keeps whatever it counted up to then (as the one function did).
     */
    class CastPlanner {
    public:
        CastPlanner(Simulation& simulation, const SpellTable& table, const SpellCast& request, CastContext& ctx,
                    std::span<const SpellTarget> targets, CastSpellResult& out, uint32_t tRun);

        /// 0. The gesture: its checks, the shape it draws (a Line, a Rise's stairs or bridge, a wall's stairs) and the aim.
        SpellRefusal Prepare();
        /// 1. Plan: the hit, the operator, the zones and the ops of the spell's family; nothing is applied yet.
        SpellRefusal Plan();
        /// 2. The flight: the arrival, the zone tick and every zone's start.
        void Flight();
        /// 3. The spawn guard: no op box and no zone box may meet an enemy spawn area.
        SpellRefusal GuardSpawns() const;
        /// 4. The caps.
        SpellRefusal CheckCaps() const;
        /// 5. Mana, after every other check: a refusal costs nothing. A script (player 0) pays none.
        SpellRefusal ChargeMana();
        /// 6. Apply what lands now, schedule what lands later (CastApply.cpp).
        void Apply();

    private:
        // The families (one file each).
        SpellRefusal PlanDrawn();            // CastDrawn.cpp: a Line's shape along the polyline
        SpellRefusal PlanRiseDrawn();        // CastDrawn.cpp: Rising Spire's stairs or bridge
        SpellRefusal PlanMeteorLeap();       // CastFlow.cpp
        SpellRefusal PlanFlow();             // CastFlow.cpp: Molten Pour, Pitchfall, Rune Trap
        SpellRefusal PlanMoltenPour(const glm::ivec3& s0, const glm::ivec3& normal, VoxelCache& cache);
        SpellRefusal PlanPitchfall(const glm::ivec3& s0, const glm::ivec3& normal, VoxelCache& cache);
        SpellRefusal PlanRuneTrap(const glm::ivec3& s0, VoxelCache& cache);
        SpellRefusal PlanRisingSpire();      // CastPlume.cpp
        SpellRefusal PlanUpdraft();          // CastPlume.cpp
        SpellRefusal PlanWildfire();         // CastPlume.cpp
        SpellRefusal PlanIcePeaks();         // CastPlume.cpp: spikes round the aim's floor and their Chill zone
        SpellRefusal PlanRebarLance();       // CastBore.cpp
        SpellRefusal PlanShatterSpike();     // CastBore.cpp
        SpellRefusal PlanFireball();         // CastBore.cpp: spell 9
        SpellRefusal PlanDash();             // CastBore.cpp
        SpellRefusal PlanBarricadeWave();    // CastBurst.cpp: the tap's strip
        SpellRefusal PlanPunch();            // CastBurst.cpp
        SpellRefusal PlanFlashFreeze();      // CastBurst.cpp
        SpellRefusal PlanFirestormSweep();   // CastBurst.cpp

        // Shared prologues and steps (Cast.cpp).
        /// The face ray of a projectile that enemies stop (stopsAtEnemies).
        FaceHit SpellFaceRay();
        /// The face ray, the hit and its face; Missed with no hit, Outside out of the walls, Missed when `openSeed` and
        /// the seed cell is not open.
        SpellRefusal AimFace(FaceHit& hit, bool openSeed);
        /// A bore's ray: the terrain, or with none in range the nearest enemy on the line; the hit and the walls.
        SpellRefusal PierceAt(const glm::dvec3& d, voxel::WorldRayHit& terrain);
        /// The Pierce parameters of a bore at `hitQ` along `aim`.
        PierceParams BoreParams(const glm::ivec3& hitQ, const glm::ivec3& aim) const;
        /// The full Plume from `seed` on the face `normal` (riseMax its rise); Missed when it has no front.
        SpellRefusal RunPlume(const glm::ivec3& seed, const glm::ivec3& normal, uint16_t riseMax, PlumeResult& plume);
        /// The Flow from `seed` on the face `normal`, with its counters.
        FlowResult RunFlow(const glm::ivec3& seed, const glm::ivec3& normal);
        /// A bore's hit on every enemy capsule on its line within `reach` metres of the eye; the nearest one's distance.
        double PierceThrough(const glm::dvec3& d, double reach);
        /// Metres from `fromQ` to a bore capsule's end.
        double BoreReach(const voxel::ShapeQ& capsule, const glm::ivec3& fromQ) const;
        Zone ZoneFrom(const ZoneDef& zd, const voxel::ShapeQ& shape) const;
        /// A zone of the spell's own ZoneDef with another kind.
        Zone ZoneOf(ZoneKind kind, const voxel::ShapeQ& shape) const;
        /// A registry owner of the plan; `delay`: the matter lands that long after T_run, and its lifetime counts from then.
        int NewOwner(uint8_t layer, uint8_t expiryMap, uint32_t lifetime, const voxel::ShapeQ* shape, uint32_t delay = 0);
        /// The cells of a fill a player or a body may keep and none in a spawn area: false when one lies in an enemy's (the
        /// cast is refused). `atRun` false: the cells players hold now stay in (bands timed against a rider, guarded again
        /// on their tick).
        bool GuardCells(std::span<const glm::ivec3> cells, std::vector<glm::ivec3>& kept, bool atRun = true) const;
        /// Heat over the matter the cells touch (Cool after heatLifetimeTicks), on the arrival.
        void HeatContact(VoxelCache& cache, std::span<const glm::ivec3> cells);
        /// Pitch over `kept` cells (Unknit after lifetimeTicks): a fill guarded again on its tick.
        void PitchFill(std::vector<glm::ivec3> kept);
        /// The candidate cells of a pool, lowest key first, at most fillCap: their cells, guarded; Missed when none stay.
        SpellRefusal GuardPool(std::vector<std::pair<FlowKey, glm::ivec3>>& candidates, std::vector<glm::ivec3>& cells,
                               std::vector<glm::ivec3>& kept) const;

        // The request.
        Simulation& simulation;
        const SpellTable& table;
        CastContext& ctx;
        std::span<const SpellTarget> targets;
        CastSpellResult& out;
        SpellCast cast;
        const SpellGesture& gesture;
        voxel::World& world;
        const voxel::MaterialLibrary& materials;
        /// The charge scales the spell's damage, areas and footprints (magic.md "Charged casts").
        const SpellDef def;
        const double vs;
        const double q;
        const float range;
        const glm::dvec3 eyeToFeet;
        const uint32_t tRun;
        /// The zone tick waits for the flight too: set once the target is known (every zone takes it then).
        uint32_t tZ;
        glm::ivec3 eyeQ{0};
        const voxel::TurningMap& heatMap;
        /// Pitch burns out by the fire rule where the simulation runs fire (offline): its owner then has no expiry op and
        /// lives as long as the slowest burnout; elsewhere it goes with Unknit at its lifetime.
        const bool pitchBurnsOut;
        const uint32_t pitchLife;

        // The gesture (Prepare).
        bool hasPoints = false;
        bool line = false;
        bool drawn = false;
        bool lob = false;
        bool riseDrawn = false;
        bool sweepLine = false;
        bool stopsAtEnemies = false;
        RiseShape riseShape;
        SpellGesture wallStairs;
        const SpellGesture* riseGesture = nullptr;
        std::vector<glm::ivec3> drawnLine;
        std::vector<uint32_t> segmentDelay;

        // The plan.
        std::vector<SpellDamage> direct;
        /// A bore's damage to the goblins on its line: dealt at once, through the caller's goblin path.
        std::vector<SpellDamage> goblinDirect;
        std::vector<PlannedZone> zones;
        std::vector<ZoneExtra> zoneExtras;   ///< by index into `zones`, filled up to its size when used
        std::vector<PlannedBand> bands;
        bool blow = false;
        bool blowOnArrival = false;           // the Fireball's blast lands with the ball, not at T_z
        WorldOp blowOp;
        bool blowHasVoxel = false;
        glm::ivec3 blowVoxel{0};
        glm::dvec2 dashDir{0.0};
        std::vector<std::pair<uint16_t, uint32_t>> cancels;
        std::vector<KnitOwnerInfo> owners;
        /// [spread-S2] Per owner: its lifetime, and whether it lives that long after its last landing even when it lands
        /// before its due tick (a pitch fill: its expiry is the backstop of the fire rule).
        std::vector<uint32_t> ownerLife;
        std::vector<bool> ownerFromLanding;
        std::vector<PlannedOp> nowOps;
        std::vector<BlastSite> bores;
        uint64_t boreSliceWork = 0;
        /// Ops planned now that land later than the arrival: (op, ticks after the arrival). Never recorded.
        std::vector<std::pair<WorldOp, uint32_t>> laterOps;
        /// Ops that land at a tick of their own (Firestorm Sweep's Heat per step), recorded under their owner.
        std::vector<std::pair<PlannedOp, uint32_t>> timedOps;
        std::vector<SweepStep> sweepSteps;
        bool splash = false;
        bool slag = false;
        uint32_t slagFor = 0;           ///< Molten Pour: ticks after the arrival by which all its slag has set (the hazard window)
        int32_t arcFlight = -1;          ///< a Flow spell: its arc's ticks (the flight), else -1
        uint32_t shapeLengthQ = 0;       ///< a Rise's stairs or bridge: the mana counts its length
        bool shatter = false;
        voxel::SphereQ shatterSphere;
        uint32_t shatterAfter = 0;       ///< the Shatter flood waits this long after T_run at least (a leap's landing)
        bool leap = false;
        /// Thermal: ops that land before the bores on the arrival (the Fireball's Heat), a scorch, and how long pitch or
        /// hot metal may lie (the hazard scan's window).
        std::vector<PlannedOp> preOps;
        bool hasScorch = false, scorchAtZone = false;
        voxel::ShapeQ scorchShape;
        uint32_t hotFor = 0;
        bool turns = false;
        uint32_t arrival = 0;            ///< T_run + the flight (Flight)
    };
}
