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

    /// The plan's levels (castle-siege.md "Heights and sections") at plan point (x, z), for the frame's choice: the
    /// keep's crag, the Horn crag, the core, the barbican and the outer ward; -1e30 outside the castle.
    inline float DesignLevel(float x, float z) {
        if (x >= 89.0f && x <= 115.0f && z >= 27.5f && z <= 52.5f) return 12.0f;
        if ((x - 21.0f) * (x - 21.0f) + (z - 39.5f) * (z - 39.5f) <= 64.0f) return 10.0f;
        if (x >= 29.0f && x <= 90.0f && z >= 27.0f && z <= 49.0f) return 4.0f;
        if (x >= 1.0f && x <= 13.0f && z >= 1.0f && z <= 19.0f) return -1.0f;
        if (x >= -2.5f && x <= 114.5f && z >= -2.5f && z <= 23.0f) return 0.0f;
        if (x >= 9.0f && x <= 116.0f && z >= 23.0f && z <= 53.0f) return 0.0f;
        return -1.0e30f;
    }

    /// The castle's terraces, downhill to uphill.
    inline constexpr int kTerraces = 7;
    /// Wall records' `caps`: a plain face (no buttresses) whose merlons step with a rising walk; a terrace's retaining wall
    /// has a plain parapet besides.
    inline constexpr uint8_t kWallPlainFace = 1, kWallTerrace = 3;

    /// The curtain's corners (plan metres) from the front's north end round the north flank, the shield wall uphill and the
    /// south flank to the front's south end: the walls bend with the spur.
    inline constexpr float kOutline[][2] = {{46.0f, -29.0f}, {30.0f, -35.0f}, {12.0f, -37.0f}, {-8.0f, -40.0f}, {-28.0f, -41.0f}, {-44.0f, -38.0f}, {-48.0f, -10.0f},
                                            {-44.0f, 18.0f},  {-30.0f, 34.0f}, {-12.0f, 38.0f}, {6.0f, 33.0f},   {20.0f, 24.0f},   {34.0f, 11.0f},   {47.0f, -4.0f}};
    inline constexpr int kNodes = int(std::size(kOutline));
    inline glm::vec2 Node(int i) {
        const int k = (i % kNodes + kNodes) % kNodes;
        return glm::vec2(kOutline[k][0], kOutline[k][1]);
    }

    /// The wards (castle-siege.md "The castle on its hill"): each is one level terrace.
    inline constexpr int kFortWardBarbican = 0, kFortWardOuter = 1, kFortWardCore = 2, kFortWardHorn = 3, kFortWardKeep = 4, kFortWards = 5;
    /// The design level of each ward (the heights of the plan's records are over it).
    inline constexpr float kFortWardDesign[kFortWards] = {-1.0f, 0.0f, 4.0f, 10.0f, 12.0f};

    /// The ward a plan point lies in (DesignLevel's regions), or -1 outside.
    inline int FortWardAt(float x, float z) {
        if (x >= 89.0f && x <= 115.0f && z >= 27.5f && z <= 52.5f) return kFortWardKeep;
        if ((x - 21.0f) * (x - 21.0f) + (z - 39.5f) * (z - 39.5f) <= 64.0f) return kFortWardHorn;
        if (x >= 29.0f && x <= 90.0f && z >= 27.0f && z <= 49.0f) return kFortWardCore;
        if (x >= 1.0f && x <= 13.0f && z >= 1.0f && z <= 19.0f) return kFortWardBarbican;
        if (x >= -2.5f && x <= 114.5f && z >= -2.5f && z <= 23.0f) return kFortWardOuter;
        if (x >= 9.0f && x <= 116.0f && z >= 23.0f && z <= 53.0f) return kFortWardOuter;
        return -1;
    }

    /// The terraces' levels (world metres) from each ward's land: the middle of its lowest and highest quarter (half cut,
    /// half fill), then in order up the hill: the barbican at least 1 m under the outer ward, the core at least 4 m over
    /// it, the Horn 6 m and the keep 8 m over the core (the design's least steps; a joint never runs downhill), each on a
    /// quarter metre.
    inline std::array<float, kFortWards> FortTerraces(std::array<std::vector<float>, kFortWards> land, float* forced = nullptr) {
        std::array<float, kFortWards> level{};
        for (int w = 0; w < kFortWards; ++w) {
            std::vector<float>& g = land[size_t(w)];
            if (g.empty()) continue;
            std::sort(g.begin(), g.end());
            level[size_t(w)] = 0.5f * (g[g.size() / 4] + g[(g.size() * 3) / 4]);
        }
        const std::array<float, kFortWards> natural = level;
        level[kFortWardCore] = std::max(level[kFortWardCore], level[kFortWardOuter] + 4.0f);
        level[kFortWardHorn] = std::max(level[kFortWardHorn], level[kFortWardCore] + 6.0f);
        level[kFortWardKeep] = std::max(level[kFortWardKeep], level[kFortWardCore] + 8.0f);
        level[kFortWardBarbican] = std::min(level[kFortWardBarbican], level[kFortWardOuter] - 1.0f);
        // How far the order moved the wards off their land (the metres a terrace stands built up or dug down).
        if (forced) {
            *forced = 0.0f;
            for (int w = 0; w < kFortWards; ++w) *forced += std::abs(level[size_t(w)] - natural[size_t(w)]);
        }
        for (float& l : level) l = std::round(l * 4.0f) * 0.25f;
        return level;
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
        static constexpr float kKeepX = -33.0f, kKeepZ = -2.0f;   // the keep's middle in plan metres
        static constexpr float kWalk = 8.8f, kCoreWalk = 12.8f;   // the curtain's walk and the core's walk
        static constexpr int kWardEdgeA = 2, kWardEdgeB = 4;      // the terrace edges that carry a ward wall
        static constexpr float kWardWalk = 5.5f;                  // a ward wall's walk over the terrace behind it
        static constexpr float kTowerFlat = 3.5f;                 // the curtain's walk is level this far from a corner
        static constexpr float kGateShare = 0.5f;                 // where the outer gate stands on the curtain's front run
        static constexpr float curtainX[] = {23.5f, 32.0f, 54.0f, 78.0f, 100.0f, 112.0f};   // the north curtain's towers

        /// The tunnel's turns, for its torches (section 12's lights): plan x, z, the floor there, and the face's normal.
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
        void Gatehouse();
        void Gates();
        void Keep();
        void KeepStairs();
        void Walkway();
        void Hall();
        void LeanTos();
        void Market();
        void WeakSpots();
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
        glm::vec2 P(float x, float z) const { return plan.frameOrigin + E * x + S * z; }
        glm::vec2 Dir(float x, float z) const { return E * x + S * z; }
        /// The lift at a plan point (castle-siege.md "The castle on its hill" 3): the pinned lift, else FortLift there.
        float liftAt(float x, float z) const { return pinned ? pinLift : FortLift(plan, x, z); }
        /// A design height over the frame's floor, lifted by the pinned lift (0 when none is pinned): the helpers below
        /// add the lift at their own place instead.
        float Y(float h) const { return H0 + (pinned ? pinLift : 0.0f) + h; }
        /// A design height at a plan point, lifted onto the hill there.
        float Yat(float h, float x, float z) const { return H0 + h + liftAt(x, z); }
        glm::vec3 P3(float x, float h, float z) const {
            const glm::vec2 p = P(x, z);
            return glm::vec3(p.x, Yat(h, x, z), p.y);
        }
        /// Pins the lift of the part at plan (x, z) for the records that follow (a part that spans pads keeps one lift).
        void pin(float x, float z) {
            pinned = false;
            pinLift = FortLift(plan, x, z);
            pinned = true;
        }
        /// Pins the lift `l` (0: the design heights are the frame's, the caller lifted them).
        void pinLiftOf(float l) {
            pinned = true;
            pinLift = l;
        }
        void unpin() { pinned = false; }
        float ground(glm::vec2 p) const { return FortGroundAt(plan, p.x, p.y, natural(p)); }
        /// A number in [0, 1) from the site and k: the crags' outlines differ per map.
        float jitter(int k) const { return Ragged(V(summit.x) * 31 + k, V(summit.y)); }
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
        /// A stair up the terrace edge `k` at its run `j`: its landing `at` metres along the run, climbing along it
        /// (`climb` 1) or against it (-1), its middle `off` metres out of the edge.
        void stair(int k, size_t j, float at, float climb, float off, float half, float landing);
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
        glm::vec2 keepAt_{0.0f};                   // Frame: the keep's middle (world metres), near the site's summit
        bool pinned = false;                       // pin: the lift every helper takes, in place of the lift at its place
        float pinLift = 0.0f;
        size_t marked = 0;                         // the records that mark has named
        float campLevel = 0.0f, campX = 124.0f;    // Terrain: the camp's pad
        std::array<std::vector<glm::vec2>, kTerraces - 1> edges;    // Frame: the terraces' edges, north to south (plan metres)
        std::array<std::vector<size_t>, kTerraces - 1> edgeWalls;   // Walls: each edge's wall records, one a run
        std::vector<float> nodeWalk;               // Walls: the curtain's walk at each corner, over the base
        glm::vec2 gateAt{0.0f};                    // Terrain: the outer gate's middle (plan metres)
        float gateLevel = 0.0f;                    // Terrain: its floor, over the base
        size_t gateWall = 0;                       // Walls: the curtain's front run
        std::array<size_t, 5> northRuns{};         // Walls: the north curtain's runs
        size_t eastRun = 0;                        // Walls: the east curtain's run with the repair patch
        size_t horn = 0;                           // Blocks: the Horn tower
        std::vector<TunnelTorch> tunnelTorches;    // WeakSpots: the torches LightsAndProps hangs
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

        void Terrain(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Box(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Carve(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Trench(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
        void Wall(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi);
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
