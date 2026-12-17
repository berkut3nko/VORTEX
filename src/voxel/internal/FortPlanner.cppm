module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

module vortex.voxel:fortplanner;

import :chunk;
import :fort;
import :land;
import :material;
import :fortrecords;
import vortex.math;

// Hollowkeep's planner and stamper (engine/docs/design/fortress.md, [fort-1]; cleanup.md R7). An internal partition:
// nothing outside vortex.voxel sees it. PlanFort and StampFort (Fort.cpp) each make one object and run its steps.
// The plan uses only +, -, *, /, sqrt, floor and ceil on floats, so every machine makes the same records; the records'
// order is the stamp order (Fort.GoldenHash pins both).

namespace vortex::voxel::fortplan {

    inline constexpr float kFoundation = 1.5f;      // every part reaches this far under its own column's ground
    inline constexpr float kWallBatter = 2.5f;      // a wall's batter ends this high over its column's ground
    inline constexpr float kBlockBatter = 3.0f;     // a tower's or the keep's
    inline constexpr float kBatterRun = 3.0f;       // 1 m out per 3 m up: 18.4 degrees
    inline constexpr float kBatterMax = 1.0f;       // below that the flare is buried
    inline constexpr float kParapet = 1.2f, kMerlon = 0.75f;
    inline constexpr float kClearOverGround = 14.0f;   // the ditch clears this high over the ground (trees, rocks)

    inline float Cross(glm::vec2 x, glm::vec2 y) { return x.x * y.y - x.y * y.x; }
    inline float Dot(glm::vec2 x, glm::vec2 y) { return x.x * y.x + x.y * y.y; }
    inline float Length(glm::vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

    /// v turned by `turn` quarters, x towards z.
    inline glm::vec2 QuarterTurn(glm::vec2 v, int turn) {
        for (int k = turn & 3; k > 0; --k) v = glm::vec2(-v.y, v.x);
        return v;
    }

    /// Merlons 2 m wide with embrasures of 0.75 m, by the distance along the parapet.
    inline bool Merlon(float along) { return along - 2.75f * std::floor(along / 2.75f) < 2.0f; }

    /// How far a battered face stands out at height y under the batter's top.
    inline float Batter(float y, float top) { return y < top ? std::min(kBatterMax, (top - y) / kBatterRun) : 0.0f; }

    /// Quoins: alternate courses of 0.75 x 0.375 m and 0.375 x 0.75 m blocks at a square corner; du and dv are the
    /// distances in from the corner's two faces.
    inline bool Quoin(float du, float dv, float course) {
        const bool even = int(std::floor(course / 0.375f)) % 2 == 0;
        return even ? (du < 0.75f && dv < 0.375f) : (du < 0.375f && dv < 0.75f);
    }

    /// The 12 directions of a spiral stair's steps, 30 degrees apart, as literals (no libm function decides a voxel).
    inline constexpr float kTurn[12][2] = {{1.0f, 0.0f},   {0.8660254f, 0.5f},   {0.5f, 0.8660254f},   {0.0f, 1.0f},
                                    {-0.5f, 0.8660254f}, {-0.8660254f, 0.5f}, {-1.0f, 0.0f},  {-0.8660254f, -0.5f},
                                    {-0.5f, -0.8660254f}, {0.0f, -1.0f},  {0.5f, -0.8660254f}, {0.8660254f, -0.5f}};

    /// The sector (0..11) of q around a spiral stair's middle.
    inline int Sector(glm::vec2 q) {
        for (int k = 0; k < 12; ++k) {
            const glm::vec2 a(kTurn[k][0], kTurn[k][1]), b(kTurn[(k + 1) % 12][0], kTurn[(k + 1) % 12][1]);
            if (Cross(a, q) >= 0.0f && Cross(q, b) > 0.0f) return k;
        }
        return 0;
    }

    /// A spiral stair (fortress.md "Towers"): in a sector whose lowest step tops `base` (0.25 m per sector, 3 m a turn),
    /// a voxel at `rel` over the stair's foot is step when it lies within 0.5 m under the next step's top, so the
    /// steps overlap and carry each other.
    inline bool Step(float rel, float base) {
        const float top = std::floor((rel - base) / 3.0f + 1.0f) * 3.0f + base;
        return rel >= top - 0.5f;
    }

    /// A splayed arrow slit through a shell, by the depth into the shell (0 at the outer face): 0.14 m wide outside,
    /// 1 m wide at the inner face.
    inline bool Slit(float lateral, float depthIn, float shell) { return lateral < 0.07f + 0.43f * std::clamp(depthIn / shell, 0.0f, 1.0f); }

    /// The ground-plane direction away from the game's sun (0.45, 0.7, 0.35): faces turned this way take damp.
    inline constexpr float kShadeX = -0.78935f, kShadeZ = -0.61394f;

    /// A number in [0, 1) from 2 integers (ragged edges: repair patches, unfinished tops).
    inline float Ragged(int a, int b) {
        uint32_t h = uint32_t(a) * 0x9e3779b1u ^ (uint32_t(b) + 0x7f4a7c15u) * 0x85ebca77u;
        h ^= h >> 15;
        h *= 0x2c1b3c6du;
        h ^= h >> 12;
        return float(h >> 8) * (1.0f / 16777216.0f);
    }

    /// Damp on a battered base: the outer 0.25 m of a face turned from the sun, up to 1-1.5 m over the ground.
    inline bool Damp(float outward, float depthIn, float aboveGround, int along) {
        return outward > 0.25f && depthIn < 0.25f && aboveGround < 1.5f - 0.5f * Ragged(along, 7);
    }

    /// Coursed masonry: blocks 0.75 x 0.375 m, each course offset by half a block; about 1 in 5 darker, 1 in 7 warmer.
    inline uint8_t Tone(const WorldMaterials& m, float along, float ym) {
        const int course = int(std::floor(ym / 0.375f));
        const int block = int(std::floor((along + 50.0f + ((course & 1) != 0 ? 0.375f : 0.0f)) / 0.75f));
        const float h = Ragged(block * 131 + course, course * 7 + 3);
        return h < 0.2f ? m.ashlarDark : h < 0.34f ? m.ashlarWarm : m.ashlar;
    }

    inline bool IsTerrain(const FortRecord& r) { return r.shape == FortShape::Crag || r.shape == FortShape::Road; }

    /// The horizontal distance from p to a Crag's outline: negative inside.
    inline float OutlineDistance(const FortRecord& r, glm::vec2 p) {
        float best = 1.0e30f;
        bool inside = false;
        for (int i = 0, j = int(r.corners) - 1; i < int(r.corners); j = i++) {
            const glm::vec2 a(r.points[size_t(j)].x, r.points[size_t(j)].y), b(r.points[size_t(i)].x, r.points[size_t(i)].y);
            if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y)) inside = !inside;
            const glm::vec2 d = b - a;
            const float t = std::clamp(Dot(p - a, d) / std::max(Dot(d, d), 1.0e-6f), 0.0f, 1.0f);
            best = std::min(best, Length(p - (a + d * t)));
        }
        return inside ? -best : best;
    }

    /// How far a rock's flank has fallen under its top at p, `d` out of its outline where the flank runs `run` metres out
    /// per metre down: ledges of kRockLedge metres (a gentle tread, then a steep riser) on lines the noise moves in and out
    /// by up to `relief`, so no 2 stretches of the edge look alike. 0 at the outline.
    inline constexpr float kRockLedge = 2.5f;
    inline float RockFall(glm::vec2 p, float d, float run, float relief) {
        const float n = 1.3f * math::ValueNoise2(0x726f636bu, 11, p.x / 6.0f, p.y / 6.0f) + 0.7f * math::ValueNoise2(0x726f636bu, 12, p.x / 2.25f, p.y / 2.25f) - 1.0f;
        const float out = d + n * relief * std::min(1.0f, d / (2.0f * relief + 0.01f));
        const float ledge = out / std::max(run, 1.0f / kFortRockFace) / kRockLedge, k = std::floor(ledge), u = ledge - k;
        return kRockLedge * (k + (u < 0.5f ? 0.4f * u : 0.2f + 1.6f * (u - 0.5f)));
    }

    /// How high a cut bank of `slope` stands at p, `dist` out of its edge: never under the even bank, and up to
    /// 2 - slope m over it where the noise lets more of the hill stand: no bank under 2 in 1 is one flat plane, and the
    /// noise makes none steeper than 2 in 1.
    inline float BankRise(glm::vec2 p, float dist, float slope) {
        const float rise = slope * dist;
        if (slope >= 2.0f) return rise;
        return rise + (2.0f - slope) * std::min(1.0f, rise / 4.0f) * math::ValueNoise2(0x62616e6bu, 13, p.x / 6.0f, p.y / 6.0f);
    }

    /// A terrain record's surface at p (metres) over the ground g; `d` gets the distance out of its outline or bed
    /// (negative or 0 on it) and `top` its own level there.
    ///
    /// Past its outline a terrain record cuts the ground down to a bank and fills it up to one. A Crag whose corners carry
    /// a slope in their third value (castle-siege.md "The castle on its hill" 8; the edge from corner k to corner k + 1
    /// takes corner k's) cuts to the lowest of `top` + slope x the distance to each such edge whose outer side p is on: a
    /// bank that follows the banked edges and turns round their corners with no step, and no cut off an edge of slope 0
    /// (another ward's face) but where a banked neighbour's bank turns round. Any
    /// other Crag cuts to a bank of `height` (land.md "Foundations"), a Road to one of `height`; both fill to one of
    /// `length`. A slope of 0 is a sheer face (kFortRockFace). A Crag with `runs` fills to its flank instead (RockFall).
    inline float TerrainSurface(const FortRecord& r, glm::vec2 p, float g, float& d, float& top) {
        float edgeRise = 1.0e30f;   // the lowest rise of the banked edges' banks at p
        float fillTop = 1.0e30f;    // a flank's height at p
        if (r.shape == FortShape::Crag) {
            float best = 1.0e30f, area = 0.0f, run = 0.0f;
            bool inside = false;
            for (int i = 0, j = int(r.corners) - 1; i < int(r.corners); j = i++)
                area += r.points[size_t(j)].x * r.points[size_t(i)].y - r.points[size_t(i)].x * r.points[size_t(j)].y;
            for (int i = 0, j = int(r.corners) - 1; i < int(r.corners); j = i++) {
                const glm::vec2 a(r.points[size_t(j)].x, r.points[size_t(j)].y), b(r.points[size_t(i)].x, r.points[size_t(i)].y);
                if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y)) inside = !inside;
                const glm::vec2 e = b - a;
                const float t = std::clamp(Dot(p - a, e) / std::max(Dot(e, e), 1.0e-6f), 0.0f, 1.0f);
                const float dist = Length(p - (a + e * t));
                if (dist < best && !r.runs.empty()) run = r.runs[size_t(j)] + (r.runs[size_t(i)] - r.runs[size_t(j)]) * t;
                best = std::min(best, dist);
                // Only on its outer side: no bank cuts back into the outline past a concave corner.
                const float side = e.x * (p.y - a.y) - e.y * (p.x - a.x);
                if (r.points[size_t(j)].z > 0.0f && side * area < 0.0f) edgeRise = std::min(edgeRise, BankRise(p, dist, r.points[size_t(j)].z));
            }
            d = inside ? -best : best;
            top = r.hi;
            if (d > 0.0f && !r.runs.empty()) fillTop = top - RockFall(p, d, run, r.half);
        } else {
            float best = 1.0e30f;
            top = r.points[0].z;
            for (int i = 0; i + 1 < int(r.corners); ++i) {
                const glm::vec3 a = r.points[size_t(i)], b = r.points[size_t(i + 1)];
                // A segment whose box lies farther than the nearest so far cannot be nearer.
                const float gx = std::max({std::min(a.x, b.x) - p.x, p.x - std::max(a.x, b.x), 0.0f});
                const float gz = std::max({std::min(a.y, b.y) - p.y, p.y - std::max(a.y, b.y), 0.0f});
                if (std::max(gx, gz) >= best) continue;
                const glm::vec2 a2(a.x, a.y), ab = glm::vec2(b.x, b.y) - a2;
                const float t = std::clamp(Dot(p - a2, ab) / std::max(Dot(ab, ab), 1.0e-6f), 0.0f, 1.0f);
                const float dist = Length(p - (a2 + ab * t));
                if (dist < best) {
                    best = dist;
                    top = a.z + (b.z - a.z) * t;
                }
            }
            d = best - r.half;
        }
        if (d <= 0.0f) return top;
        if (fillTop > 1.0e29f) fillTop = top - (r.length > 0.0f ? r.length : kFortRockFace) * d;
        const float cutTop = edgeRise < 1.0e29f ? top + edgeRise : top + (r.height > 0.0f ? r.height : kFortRockFace) * d;
        return std::clamp(g, fillTop, std::max(cutTop, fillTop));
    }

    /// The castle's terraces, downhill to uphill.
    inline constexpr int kTerraces = 7;
    /// Wall records' `caps`: a plain face (no buttresses) whose merlons step with a rising walk; a terrace's retaining wall
    /// has a plain parapet besides.
    inline constexpr uint8_t kWallPlainFace = 1, kWallTerrace = 3;

    /// The curtain's corners in plan metres: the site's outline (Land.cppm).
    inline constexpr const auto& kOutline = kLandCastleOutline;
    inline constexpr int kNodes = int(std::size(kOutline));
    inline glm::vec2 Node(int i) {
        const int k = (i % kNodes + kNodes) % kNodes;
        return glm::vec2(kOutline[k][0], kOutline[k][1]);
    }

    /**
     * The plan of Hollowkeep (PlanFort): one step function per section of the plan, run by Plan in the order of the
     * sections (Fort*.cpp). The helpers keep the short names of the lambdas they were: P and P3 are plan metres to world
     * metres, Y a height over the outer ward's floor, Dir a plan direction, fbox a box in plan metres.
     */
    class FortPlanner {
    public:
        FortPlanner(const LandMap& map, const LandGeneratorSettings& land);
        /// The plan (none when the bake placed no site). Call it once: it moves the plan out.
        FortPlan Plan();

    private:
        static constexpr float kKeepX = -30.0f, kKeepZ = -4.0f;   // the keep's middle in plan metres
        static constexpr float kKeepDesignX = 102.0f, kKeepDesignZ = 40.0f, kKeepDesignFloor = 12.0f;   // and in its rooms' design
        static constexpr float kTowerBridge = 12.8f;              // the mage tower's upper door in its design
        static constexpr int kWardEdgeA = 2, kWardEdgeB = 4;      // the terrace edges that carry a ward wall
        static constexpr float kWardWalk = 5.5f;                  // a ward wall's walk over the terrace behind it
        static constexpr float kTowerFlat = 4.75f;                // the curtain's walk is level this far from a tower's middle
        static constexpr float kGateShare = 0.45f;                // where the outer gate stands on the curtain's front run

        /// The secret tunnel's torches: plan x, z, the floor there, and the face's normal.
        struct TunnelTorch {
            float x, z, floor;
            glm::vec2 n;
        };

        // The steps, in the plan's order.
        void Frame();
        void Terrain();
        void Walls();
        void Stairs();
        void Blocks();
        void KeepTower();
        void Pads();
        void Gatehouses();
        void Walkway();
        void Hall();
        void LeanTos();
        void Market();
        void WeakSpots();
        void Undercroft();
        void SecretStair();
        void Cistern();
        void Kitchen();
        void Jail();
        void Armory();
        void LivingRooms();
        void MageTower();
        void LightsAndProps();
        void Spawns();
        void SiegeChecks();
        void Rooms();

        int V(float metres) const { return FortVoxelOf(metres, vs); }
        int C(float metres) const { return FortEdgeOf(metres, vs); }
        float natural(glm::vec2 p) const { return LandHeight(map, land, p.x, p.y); }
        /// A point and a direction to the world: of the pad in use (a room's design metres), else of the plan.
        glm::vec2 P(float x, float z) const {
            const glm::vec2 p = onPad ? FortPadPoint(pad, {x, z}) : glm::vec2(x, z);
            return plan.frameOrigin + E * p.x + S * p.y;
        }
        glm::vec2 Dir(float x, float z) const {
            const glm::vec2 d = QuarterTurn({x, z}, onPad ? pad.turn : 0);
            return E * d.x + S * d.y;
        }
        /// A height over the lowest terrace, or over the pad's design zero.
        float Y(float h) const { return H0 + (onPad ? pad.lift : 0.0f) + h; }
        glm::vec3 P3(float x, float h, float z) const {
            const glm::vec2 p = P(x, z);
            return glm::vec3(p.x, Y(h), p.y);
        }
        /// Sets the design rectangle [lo, hi] down (FortPad) and puts it in use.
        size_t place(glm::vec2 lo, glm::vec2 hi, glm::vec2 from, glm::vec2 to, int turn, float lift) {
            plan.pads.push_back({lo, hi, from, to, turn, lift});
            use(plan.pads.size() - 1);
            return plan.pads.size() - 1;
        }
        /// The records that follow are in the design metres of pad `i`.
        void use(size_t i) {
            pad = plan.pads[i];
            onPad = true;
        }
        /// The records that follow are in the design metres of a place that no room keeps (a stall, a way through a wall).
        void use(const FortPad& at) {
            pad = at;
            onPad = true;
        }
        /// A door leaf of the template (FortLeaf).
        void leaf(const char* name, glm::vec3 hinge, glm::vec3 end, float height, glm::vec3 inside) {
            plan.leaves.push_back({P3(hinge.x, hinge.y, hinge.z), P3(end.x, end.y, end.z), height, P3(inside.x, inside.y, inside.z), false, {}, name});
        }
        /// The bar of the last leaf.
        void bar(glm::vec3 at) {
            plan.leaves.back().barred = true;
            plan.leaves.back().bar = P3(at.x, at.y, at.z);
        }
        /// Where a person stands beside a block's stair at the world height `level`, on the step that comes up to it.
        glm::vec3 besideStair(const FortRecord& r, float level) const;
        /// The records that follow are in plan metres.
        void plain() { onPad = false; }
        /// The axis-aligned world box of 2 points (plan or design metres).
        FortBox box3(glm::vec3 a, glm::vec3 b) const {
            const glm::vec3 p = P3(a.x, a.y, a.z), q = P3(b.x, b.y, b.z);
            return {glm::min(p, q), glm::max(p, q)};
        }
        /// The plan z of the curtain's run from corner `i` at plan x.
        static float runZ(int i, float x) {
            const glm::vec2 a = Node(i), b = Node(i + 1);
            return std::round((a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x)) * 8.0f) * 0.125f;
        }
        float ground(glm::vec2 p) const { return FortGroundAt(plan, p.x, p.y, natural(p)); }
        void box(glm::vec3 lo, glm::vec3 hi, uint8_t id);
        void fbox(float x0, float z0, float x1, float z1, float y0, float y1, uint8_t id);
        void beam(glm::vec2 a, glm::vec2 b, float half, float y0, float y1, uint8_t id, float rise);
        void groundRange(glm::vec2 lo, glm::vec2 hi, float& gLo, float& gHi) const;
        /// Names the part of the records made since the last mark.
        void mark(FortPart part);
        size_t block(FortBlock kind, glm::vec2 c, glm::vec2 out, float half, float floor, float top);
        void walkDoor(size_t bi, glm::vec2 on, glm::vec2 dir, float walk);
        size_t tunnel(glm::vec2 a, glm::vec2 b, float lo, float hi, float half, float height);
        void spiral(glm::vec2 c, float lo, float hi, float height, glm::vec2 out);
        /// The land's height (world metres) at a plan point, the mean of the 10 m round it.
        float smooth(float x, float z) const;
        size_t wall(glm::vec2 a, glm::vec2 b, float half, float walkA, float walkB, glm::vec2 out, float flat, uint8_t caps);
        /// The side of the curtain's run from a to b that faces away from the castle (plan metres).
        static glm::vec2 OutOf(glm::vec2 a, glm::vec2 b);
        /// How far the curtain's walk is level from corner `i`.
        static float FlatAt(int i);
        /// A stair up the terrace edge `k` at its run `j`: its landing `at` metres along the run, climbing along it
        /// (`climb` 1) or against it (-1), its middle `off` metres out of the edge.
        void stair(int k, size_t j, float at, float climb, float off, float half, float landing, float going);
        /// An arched way through a wall at `at` along `n`.
        void arch(glm::vec2 at, glm::vec2 n, float from, float to, float half, float floor);
        void towerRoof(size_t bi, FortBlock footprint, float half);

        const LandMap& map;
        const LandGeneratorSettings& land;
        const LandSite& site;
        const WorldMaterials& m;
        const float vs;
        const glm::vec2 summit;
        const glm::vec2 north{0.0f, -1.0f}, southOut{0.0f, 1.0f}, west{-1.0f, 0.0f}, eastOut{1.0f, 0.0f};
        FortPlan plan;
        glm::vec2 E{1.0f, 0.0f}, S{0.0f, 1.0f};   // the frame's east and south (Frame sets them)
        float H0 = 0.0f;                           // the frame's floor (Frame sets it)
        bool onPad = false;                        // use: the helpers take the pad's design metres
        FortPad pad;
        size_t keepPad = 0, hallPad = 0, chapelPad = 0, magePad = 0, armoryPad = 0, marketPad = 0;        // Pads: the rooms' places
        FortPad oldGatePad, minePad, posternPad;                                                           // WeakSpots
        size_t marked = 0;                         // the records that mark has named
        std::array<std::vector<glm::vec2>, kTerraces - 1> edges;    // Frame: the terraces' edges, north to south (plan metres)
        std::array<std::vector<size_t>, kTerraces - 1> edgeWalls;   // Walls: each edge's wall records, one a run
        std::array<float, size_t(kNodes)> walkFrom{}, walkTo{};    // Walls: each run's walk at its first and last corner, over the base
        glm::vec2 gateAt{0.0f};                    // Terrain: the outer gate's middle (plan metres)
        float gateLevel = 0.0f;                    // Terrain: its floor, over the base
        std::array<size_t, size_t(kNodes)> runs{};                  // Walls: the curtain's runs, one a corner
        std::array<size_t, size_t(kNodes)> towers{};                // Blocks: the flank tower on each corner that has one
        std::array<glm::vec2, 2> wardGate{};       // Stairs: the middles of the 2 ward gates (plan metres)
        std::vector<glm::vec3> tunnelWay;          // SecretStair: points of the way in (world metres)
        std::vector<TunnelTorch> tunnelTorches;    // SecretStair: the torches LightsAndProps hangs
    };

    /**
     * The stamper of one chunk (StampFort): the plan's records in order, one step function per shape, each writing the
     * record's voxels in [lo, hi) of the chunk. A record stands on the ground the terrain records before it left.
     */
    class FortStamper {
    public:
        FortStamper(const FortPlan& plan, const WorldMaterials& m, float vs, const glm::ivec3& coord, const float* natural, Chunk& chunk);
        void Stamp();

    private:
        inline void set(int x, int y, int z, uint8_t id) { chunk.ids[Chunk::VoxelIndex(x - c0.x, y - c0.y, z - c0.z)] = id; }
        inline uint8_t get(int x, int y, int z) const { return chunk.ids[Chunk::VoxelIndex(x - c0.x, y - c0.y, z - c0.z)]; }

        void Terrain(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Box(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Carve(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Trench(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Wall(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Cavern(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Vein(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Vault(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Tunnel(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Spiral(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Roof(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Beam(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void LeanTo(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Scaffold(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Block(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void MageTower(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);

        const FortPlan& plan;
        const WorldMaterials& m;
        const float vs;
        const glm::ivec3 c0, c1;
        Chunk& chunk;
        float ground[kChunkSize * kChunkSize];   // the columns' ground in voxels, x fastest
    };
}
