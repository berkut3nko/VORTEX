module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

module vortex.voxel:landbuilder;

import vortex.core;
import :fort;
import :fortrecords;
import :land;
import :landstructures;
import :material;

// The wayside structures' builder (engine/docs/design/land.md "Wayside structures"; cleanup.md R7). An internal
// partition: nothing outside vortex.voxel sees it. The Builder makes one structure's records in its own frame; its
// kinds are in LandStructuresWayside.cpp, LandStructuresVillage.cpp and LandStructuresDungeon.cpp, the planner that
// places them in LandStructures.cpp.

namespace vortex::voxel {
    /// The log and the blades of the maze under the goblin mine (LandTrapsOf's part for a MineMaze).
    LandTraps MineMazeTrapsOf(const LandStructureSite& site);
}

namespace vortex::voxel::landbuild {

    inline constexpr float kSpacing = 38.0f;       // the least distance between the middles of two clusters' sites
    inline constexpr float kSameKind = 300.0f;     // the least distance between two sites of one kind in different clusters
    inline constexpr float kEdge = 24.0f;          // metres kept from the fine grid's border
    inline constexpr float kShrineApart = 150.0f;  // the least distance between two tally shrines (structures.md "Placement")
    inline constexpr float kPathSlope = 1.0f;      // a footpath's steepest rise per metre (45 degrees; the character walks 50)
    inline constexpr int kShrines = 8;             // the most tally shrines on one region
    inline constexpr float kFoundation = 1.5f;
    inline constexpr float kLampRadius = 7.0f, kLampPower = 4.0f;   // a mine's lamp (goblin-mines.md "The visual style")
    // The foundation rule (land.md "Foundations"): the deepest cut under a footprint's highest ground, the highest fill
    // that stays an earth bank, the banks' slope (metres up per metre out: 45 degrees, a voxel column 0.125 m over the
    // next) and the farthest a bank reaches out of its pad.
    inline constexpr float kCutMax = 0.75f;
    inline constexpr float kFillMax = 0.75f;
    inline constexpr float kBank = 1.0f;
    inline constexpr float kBankReach = 1.0f;   // lots of one cluster keep 2 m apart: no bank reaches the next lot
    inline constexpr float kPiece = 1.0f;          // a ruined wall's top changes every metre

    inline uint8_t Or(uint8_t id, uint8_t fallback) { return id != 0 ? id : fallback; }

    /// The world offset of a local (u, v) after `turn` quarter turns (u to +x at turn 0, turning towards +z).
    inline glm::vec2 Turned(int turn, glm::vec2 l) {
        switch (turn & 3) {
        case 0: return l;
        case 1: return {-l.y, l.x};
        case 2: return {-l.x, -l.y};
        default: return {l.y, -l.x};
        }
    }

    enum class Facing : uint8_t { Road, Downhill, Hashed };

    /// Where a type may stand (land.md "Wayside structures"): its footprint's half sizes along u and v (metres, with
    /// what lies around it), the ground's relief over its body, and its distance to the nearest road or trail.
    struct Rule {
        float halfU, halfV;
        float bodyU, bodyV;          ///< the part whose relief counts
        float reliefMin, reliefMax;
        float roadMin, roadMax;
        Facing facing;
    };

    inline constexpr std::array<Rule, kLandStructureKinds> kRules = {{
        {5.0f, 6.0f, 4.0f, 5.0f, 0.0f, 2.0f, 10.0f, 45.0f, Facing::Road},       // Farmstead
        {4.5f, 8.5f, 3.5f, 7.5f, 0.0f, 2.5f, 8.0f, 30.0f, Facing::Road},        // BurnedRow
        {11.5f, 11.5f, 3.0f, 3.0f, 0.0f, 1.5f, 12.0f, 1.0e9f, Facing::Hashed},  // TowerStump (its fallen stage lies up to 11 m out)
        {2.5f, 2.5f, 2.0f, 2.0f, 0.0f, 2.0f, 5.5f, 12.0f, Facing::Road},        // ChimeTower
        {1.5f, 1.5f, 1.25f, 1.25f, 0.0f, 1.5f, 4.0f, 6.5f, Facing::Road},       // Waystone
        {4.0f, 8.5f, 3.25f, 8.25f, 1.5f, 5.0f, 12.0f, 1.0e9f, Facing::Downhill},// HillTower
        {3.5f, 9.0f, 1.0f, 8.0f, 0.0f, 3.0f, 10.0f, 1.0e9f, Facing::Downhill},  // WallRun (across the slope)
        {1.75f, 1.75f, 1.25f, 1.25f, 0.0f, 1.2f, 4.5f, 10.0f, Facing::Road},    // Well
        {6.0f, 5.0f, 5.0f, 3.5f, 0.0f, 2.5f, 10.0f, 60.0f, Facing::Road},       // RuinedHall (its graves beside it)
        {3.5f, 4.0f, 3.0f, 3.5f, 0.0f, 1.5f, 7.0f, 40.0f, Facing::Road},        // WoodcutterCamp
        {3.5f, 7.75f, 3.0f, 7.25f, 0.0f, 2.0f, 15.0f, 1.0e9f, Facing::Hashed},  // ShepherdHut (the hut and its pen side by side)
        {5.5f, 5.5f, 5.0f, 5.0f, 0.0f, 1.2f, 20.0f, 1.0e9f, Facing::Hashed},    // StoneRing
        // The lived-in kinds: halfU is the depth from the middle to the door path's end, halfV the half width with the
        // pad; their clusters decide the road distance and the facing.
        {5.0f, 6.0f, 3.5f, 5.0f, 0.0f, 1.5f, 0.0f, 1.0e9f, Facing::Road},       // House (the large size)
        {3.0f, 4.0f, 3.0f, 4.0f, 0.0f, 1.5f, 0.0f, 1.0e9f, Facing::Road},       // Garden
        {6.0f, 8.0f, 6.0f, 8.0f, 0.0f, 1.5f, 0.0f, 1.0e9f, Facing::Road},       // Field
        {3.5f, 4.0f, 3.0f, 4.0f, 0.0f, 1.5f, 0.0f, 1.0e9f, Facing::Road},       // Pen (and the path from its gate)
        // The village's kinds (settlements.md "The town planner"); the market is the plaza and skips the lot rules.
        {5.0f, 9.0f, 3.5f, 8.0f, 0.0f, 1.2f, 0.0f, 1.0e9f, Facing::Road},       // Longhouse
        {4.5f, 4.5f, 3.0f, 3.5f, 0.0f, 1.2f, 0.0f, 1.0e9f, Facing::Road},       // Smithy
        {8.0f, 8.0f, 8.0f, 8.0f, 0.0f, 2.0f, 0.0f, 1.0e9f, Facing::Road},       // Market
        {0.5f, 9.5f, 0.25f, 9.0f, 0.0f, 3.0f, 0.0f, 1.0e9f, Facing::Road},      // VillageGate (u along the road)
        {5.0f, 6.0f, 3.5f, 5.0f, 0.0f, 1.2f, 0.0f, 1.0e9f, Facing::Road},       // Barn
        {4.5f, 7.0f, 3.0f, 6.0f, 0.0f, 1.2f, 0.0f, 1.0e9f, Facing::Road},       // Chapel (its tower at one front corner)
        {82.0f, 33.0f, 4.5f, 4.5f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed}, // GoblinDungeon (planned in the cave only)
        {24.0f, 24.0f, 1.0f, 1.0f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed}, // VillageWall (an arc of the ring, planned with the village)
        {14.0f, 12.0f, 12.0f, 12.0f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed}, // SummitTower (planned at the landmark only; its step out front)
        // TallyShrine (structures.md "The tally shrine"): the largest layout, the vault behind it and the pad's front; the
        // planner's own pass decides the road distance.
        {13.5f, 8.5f, 12.0f, 8.0f, 0.0f, 5.0f, 40.0f, 150.0f, Facing::Road},
        {6.0f, 1.0f, 6.0f, 1.0f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed},   // Footpath (planned with its shrine)
        {5.0f, 5.0f, 5.0f, 5.0f, 0.0f, 1.5f, 0.0f, 1.0e9f, Facing::Hashed},     // SmugglersCamp (planned with its trail)
        {100.0f, 100.0f, 1.0f, 1.0f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed}, // FloodedCave (planned between the castle and the mine)
        {15.0f, 6.5f, 15.0f, 6.0f, 0.0f, 12.0f, 0.0f, 1.0e9f, Facing::Hashed},   // RuinCellar (planned beside a ruin; its stair's length is the limit)
        {23.0f, 17.0f, 1.0f, 1.0f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed},  // MineMaze (planned under the goblin mine only)
    }};

    /// The village ring (settlements.md "The village ring"): a polygon of kRingChords chords on an ellipse round `centre`,
    /// its vertices turned by multiplication only (no libm: the plan is the same on every machine). An arc site builds
    /// chords [k0, k1); `openings` are the routes that cross it (a gate), `clear` the route points no wall or ditch
    /// may come within 3.5 m of.
    inline constexpr int kRingChords = 64;
    struct RingOpening {
        glm::vec2 at{0.0f};   ///< world metres where the route crosses the ring
        float half = 2.5f;    ///< half the opening's width
        bool road = true;     ///< a road gets posts and a lintel, a trail posts only
    };
    struct RingSpec {
        glm::vec2 centre{0.0f};
        glm::vec2 radii{30.0f};   ///< the ellipse's half axes along x and z
        int k0 = 0, k1 = 0;
        std::vector<RingOpening> openings;
        std::vector<glm::vec2> clear;
        bool preset = false;  ///< the bench's arc: chord k0 always has its breach
    };
    /// The ring's unit vertex directions, kRingChords + 1 of them (the last equals the first).
    inline const std::array<glm::vec2, kRingChords + 1>& RingDirections() {
        static const std::array<glm::vec2, kRingChords + 1> dirs = [] {
            std::array<glm::vec2, kRingChords + 1> d{};
            constexpr float c = 0.99518472667219693f, s = 0.098017140329560604f;   // the turn of 2 pi / 64
            d[0] = {1.0f, 0.0f};
            for (int k = 1; k <= kRingChords; ++k) d[size_t(k)] = {c * d[size_t(k - 1)].x - s * d[size_t(k - 1)].y, s * d[size_t(k - 1)].x + c * d[size_t(k - 1)].y};
            d[size_t(kRingChords)] = d[0];
            return d;
        }();
        return dirs;
    }

    /// The crew's tools (Builder::Gear).
    enum class MineTool : uint8_t { Pick, Shovel, Sledge, Rope, Bucket };

    /// Builds one structure's records in its own frame.
    class Builder {
    public:
        Builder(const LandMap& map, const LandGeneratorSettings& land, LandStructureSite& site)
            : m_Map(map), m_Land(land), m_Site(site), m(land.materials), vs(land.voxelSize) {}

        /// The village ring an arc of it is built from (VillageWall; none: the bench's arc).
        void SetRing(const RingSpec* ring) { m_Ring = ring; }
        /// The line a Footpath follows (world x, z and the bed's height); none: the bench's straight 12 m along +u.
        void SetPath(const std::vector<glm::vec3>* line) { m_Path = line; }
        glm::vec2 W(float u, float v) const { return m_Site.at + Turned(m_Site.turn, {u, v}); }
        /// The ground at local (u, v): the land's, after the pad of Foundation when there is one (inside its bounds, as the
        /// stamper writes it), so what stands round a building stands on the ground its pad left.
        float G(float u, float v) const {
            const glm::vec2 p = W(u, v);
            const float natural = LandHeight(m_Map, m_Land, p.x, p.y);
            if (m_Pad.records.empty()) return natural;
            const FortRecord& r = m_Pad.records.front();
            const glm::vec2 v0 = glm::vec2(float(r.min.x), float(r.min.z)) * vs, v1 = glm::vec2(float(r.max.x), float(r.max.z)) * vs;
            if (p.x < v0.x || p.y < v0.y || p.x >= v1.x || p.y >= v1.y) return natural;
            return FortGroundAt(m_Pad, p.x, p.y, natural);
        }
        /// The lowest and highest ground over a local rectangle, every half metre.
        void Range(float u0, float v0, float u1, float v1, float& lo, float& hi) const {
            lo = 1.0e30f;
            hi = -1.0e30f;
            for (float v = v0; v <= v1 + 0.25f; v += 0.5f)
                for (float u = u0; u <= u1 + 0.25f; u += 0.5f) {
                    const float g = G(std::min(u, u1), std::min(v, v1));
                    lo = std::min(lo, g);
                    hi = std::max(hi, g);
                }
        }
        /// The lowest and highest ground over a local rectangle at most every quarter metre, both edges included (Range can
        /// stop up to a quarter metre short of the far edge).
        void Span(float u0, float v0, float u1, float v1, float& lo, float& hi) const {
            lo = 1.0e30f;
            hi = -1.0e30f;
            const int nu = std::max(1, int(std::ceil((u1 - u0) * 4.0f))), nv = std::max(1, int(std::ceil((v1 - v0) * 4.0f)));
            for (int j = 0; j <= nv; ++j)
                for (int i = 0; i <= nu; ++i) {
                    const float g = G(u0 + (u1 - u0) * float(i) / float(nu), v0 + (v1 - v0) * float(j) / float(nv));
                    lo = std::min(lo, g);
                    hi = std::max(hi, g);
                }
        }
        int V(float metres) const { return FortVoxelOf(metres, vs); }
        /// A run of `length` metres in pieces of about `piece`: their count and their length, a whole number of voxels,
        /// so the pieces of a run (and two doors of one run) are the same size in voxels; the last piece takes the rest.
        int Pieces(float length, float piece) const { return std::max(1, int(std::floor(length / piece + 0.5f))); }
        float PieceStep(float length, float piece) const {
            return std::max(vs, std::floor(length / float(Pieces(length, piece)) / vs + 0.5f) * vs);
        }
        /// The extent [p0, p1] of piece k of a run from a0 to a1 (PieceStep's pieces).
        void PieceAt(float a0, float a1, float piece, int k, float& p0, float& p1) const {
            const float step = PieceStep(a1 - a0, piece);
            p0 = a0 + step * float(k);
            p1 = k + 1 == Pieces(a1 - a0, piece) ? a1 : p0 + step;
        }
        float R(uint32_t salt) const { return HashToFloat(Hash32(m_Hash + salt * 0x9e3779b9u)); }

        /// A box over the local rectangle from y0 to y1 (none when y1 <= y0). It holds the voxels whose centres lie in it,
        /// the rule of the beams, the roofs and Hollowkeep's boxes, so the parts of a structure meet on one voxel plane
        /// at any voxel size (the site's middle lies on a voxel plane).
        void Box(float u0, float v0, float u1, float v1, float y0, float y1, uint8_t id) {
            if (y1 <= y0) return;
            const glm::vec2 a = W(u0, v0), b = W(u1, v1);
            Add(FortBoxRecord(glm::min(a, b), glm::max(a, b), y0, y1, id, vs));
        }
        /// A box of rock left standing, whose top ends in the rock over it.
        void Pillar(float u0, float v0, float u1, float v1, float y0, float y1, uint8_t id) {
            Box(u0, v0, u1, v1, y0, y1, id);
            m_Site.plan.records.back().trim |= FortTrim_Rooted;
        }
        /// An oriented beam from (u0, v0) to (u1, v1), `half` either side, from y0 to y1, rising `rise` towards the end.
        void Beam(float u0, float v0, float u1, float v1, float half, float y0, float y1, uint8_t id, float rise = 0.0f) {
            Add(FortBeamRecord(W(u0, v0), W(u1, v1), half, y0, y1, id, rise, vs));
        }
        /// A square pyramid roof over (u, v), its eaves `half` out at `eave`, rising `pitch` per metre in.
        void Pyramid(float u, float v, float half, float eave, float pitch, uint8_t cover) {
            const float reach = half * 2.0f + 0.5f + vs;
            Add(FortConeRecord(W(u, v), Turned(m_Site.turn, {1.0f, 0.0f}), FortBlock::Keep, half, eave, pitch, cover, reach, vs));
        }
        /// A gable roof over (u, v) whose ridge runs along v, `length` either side; the slopes fall `pitch` per metre
        /// to the eaves `half` out along u.
        void Gable(float u, float v, float half, float length, float eave, float pitch, uint8_t cover) {
            const float reach = std::max(half, length + 0.25f) + 0.5f + vs;
            Add(FortGableRecord(W(u, v), Turned(m_Site.turn, {0.0f, 1.0f}), half, length, eave, pitch, cover, reach, vs));
        }

        /// A ruined wall from (u0, v0) to (u1, v1) (one of them a thin axis), cut into pieces of a metre along its long
        /// side, each from `bottom` to `top(piece's middle along the run, its length)`: the plinth to `plinth` in dark
        /// stone, the top `band` in soot when the piece stands higher than `bandFrom`.
        template <class Top>
        void Ruin(float u0, float v0, float u1, float v1, float bottom, float plinth, uint8_t body, float band, float bandFrom, Top&& top) {
            const bool alongV = (v1 - v0) >= (u1 - u0);
            const float a0 = alongV ? v0 : u0, a1 = alongV ? v1 : u1;
            const int pieces = Pieces(a1 - a0, kPiece);
            for (int k = 0; k < pieces; ++k) {
                float p0 = 0.0f, p1 = 0.0f;
                PieceAt(a0, a1, kPiece, k, p0, p1);
                const float t = top(0.5f * (p0 + p1), k);
                const float pu0 = alongV ? u0 : p0, pu1 = alongV ? u1 : p1, pv0 = alongV ? p0 : v0, pv1 = alongV ? p1 : v1;
                const float plinthTop = std::min(plinth, t);
                Box(pu0, pv0, pu1, pv1, bottom, plinthTop, m.stoneDark);
                if (band > 0.0f && t > bandFrom) {
                    Box(pu0, pv0, pu1, pv1, plinthTop, t - band, body);
                    Box(pu0, pv0, pu1, pv1, std::max(plinthTop, t - band), t, m.soot);
                } else {
                    Box(pu0, pv0, pu1, pv1, plinthTop, t, body);
                }
            }
        }

        /// The 4 walls of a rectangular building [-A, A] x [cv - B, cv + B], `t` thick, from y0 to y1: the front (u = +A)
        /// and back walls run the whole width, the side walls fit between them.
        void Walls(float A, float B, float cv, float t, float y0, float y1, uint8_t id) {
            Box(A - t, cv - B, A, cv + B, y0, y1, id);
            Box(-A, cv - B, -A + t, cv + B, y0, y1, id);
            Box(-A + t, cv - B, A - t, cv - B + t, y0, y1, id);
            Box(-A + t, cv + B - t, A - t, cv + B, y0, y1, id);
        }
        /// A table: a top of 2 hu x 2 hv metres at `top` on 4 legs at its corners.
        void Table(float u, float v, float hu, float hv, float floor, float top) {
            Box(u - hu, v - hv, u + hu, v + hv, top - 0.125f, top, m.planks);
            for (const float a : {u - hu, u + hu - 0.125f})
                for (const float b : {v - hv, v + hv - 0.125f}) Box(a, b, a + 0.125f, b + 0.125f, floor, top - 0.125f, m.wood);
        }
        /// A hearth against the back wall at (u0, v): a stone block, embers on it, a brick chimney over it through the
        /// roof to `stack`, its back face at `back` (the inner face of the thinnest wall it passes).
        void Hearth(float u0, float v, float floor, float stack, float back) {
            Box(u0, v - 0.75f, u0 + 0.75f, v + 0.75f, floor, floor + 0.5f, m.stone);
            Box(u0, v - 0.5f, u0 + 0.625f, v + 0.5f, floor + 0.5f, floor + 0.625f, Or(m.torch, m.charredWood));
            Box(back, v - 0.375f, u0 + 0.75f, v + 0.375f, floor + 1.75f, stack, Or(m.brick, m.stone));
            Light(u0 + 0.75f, v, floor + 0.875f, glm::vec3(1.0f, 0.55f, 0.25f), 4.0f, 6.0f);   // the embers' glow
        }
        /// A fence of 1 m pieces from (u0, v0) to (u1, v1), each `height` over the highest ground of its piece, its
        /// pieces whose middles `gap` names left out.
        template <class Gap>
        void Fence(float u0, float v0, float u1, float v1, float height, uint8_t id, Gap&& gap) {
            const float bottom = m_Site.ground - kFoundation;
            const bool alongV = (v1 - v0) >= (u1 - u0);
            Ruin(u0, v0, u1, v1, bottom, bottom, id, 0.0f, 0.0f, [&](float a, int) {
                if (gap(a)) return bottom;
                float lo = 0.0f, hi = 0.0f;
                if (alongV) Range(u0, a - 0.5f, u1, a + 0.5f, lo, hi);
                else Range(a - 0.5f, v0, a + 0.5f, v1, lo, hi);
                return hi + height;
            });
        }
        /// A dry-stone wall of 1 m pieces from (u0, v0) to (u1, v1), each `height` over the highest ground of its piece;
        /// the pieces whose middles `gap` names are left out, and the pieces beside a gap stand 0.375 m higher as piers.
        template <class Gap>
        void StoneWall(float u0, float v0, float u1, float v1, float height, Gap&& gap) {
            const float bottom = m_Site.ground - kFoundation;
            const bool alongV = (v1 - v0) >= (u1 - u0);
            Ruin(u0, v0, u1, v1, bottom, bottom, m.stone, 0.0f, 0.0f, [&](float a, int) {
                if (gap(a)) return bottom;
                float lo = 0.0f, hi = 0.0f;
                if (alongV) Range(u0, a - 0.5f, u1, a + 0.5f, lo, hi);
                else Range(a - 0.5f, v0, a + 0.5f, v1, lo, hi);
                return hi + height + (gap(a - 1.0f) || gap(a + 1.0f) ? 0.375f : 0.0f);
            });
        }
        /// Bits of RailRun's `posts`.
        enum RailPosts : int { PostStart = 1, PostEnd = 2, GateStart = 4, GateEnd = 8 };
        /// A post-and-rail fence from (u0, v0) to (u1, v1) (one of them a thin axis): bays of about 2 m, a post at each
        /// bay's start and at the run's end (`posts` names whether the first and the last stand: a run that ends on another
        /// run's post has none there), `height` over the highest ground of the bays beside it; 2 rails per bay at its own
        /// ground, or all at `level` on a cut pad when it is given. A gate post stands 0.25 m higher.
        void RailRun(float u0, float v0, float u1, float v1, float height, int posts, std::optional<float> level = std::nullopt) {
            const float bottom = m_Site.ground - kFoundation, post = 0.25f;
            const bool alongV = (v1 - v0) >= (u1 - u0);
            const float a0 = alongV ? v0 : u0, a1 = alongV ? v1 : u1;
            const float c0 = alongV ? u0 : v0, c1 = alongV ? u1 : v1;
            const auto box = [&](float p0, float p1, float y0, float y1) {
                if (alongV) Box(c0, p0, c1, p1, y0, y1, m.wood);
                else Box(p0, c0, p1, c1, y0, y1, m.wood);
            };
            const int bays = Pieces(a1 - a0, 2.0f);
            std::vector<float> top(size_t(bays), 0.0f), start(size_t(bays) + 1, a1 - post);
            for (int k = 0; k < bays; ++k) {
                float p0 = 0.0f, p1 = 0.0f, lo = 0.0f, hi = 0.0f;
                PieceAt(a0, a1, 2.0f, k, p0, p1);
                if (alongV) Range(c0, p0, c1, p1, lo, hi);
                else Range(p0, c0, p1, c1, lo, hi);
                top[size_t(k)] = level ? *level : hi;
                start[size_t(k)] = p0;
            }
            for (int k = 0; k <= bays; ++k) {
                if ((k == 0 && !(posts & PostStart)) || (k == bays && !(posts & PostEnd))) continue;
                const float g = std::max(top[size_t(std::max(k - 1, 0))], top[size_t(std::min(k, bays - 1))]);
                const bool gate = (k == 0 && (posts & GateStart)) || (k == bays && (posts & GateEnd));
                box(start[size_t(k)], start[size_t(k)] + post, bottom, g + height + (gate ? 0.25f : 0.0f));
            }
            for (int k = 0; k < bays; ++k) {
                const float r0 = k == 0 && !(posts & PostStart) ? a0 : start[size_t(k)] + post;
                const float r1 = k + 1 < bays ? start[size_t(k) + 1] : ((posts & PostEnd) ? a1 - post : a1);
                const float g = top[size_t(k)];
                box(r0, r1, g + 0.375f, g + 0.5f);
                box(r0, r1, g + height - 0.25f, g + height - 0.125f);
            }
        }
        /// Hay (thatch, the straw of the material table).
        uint8_t Hay() const { return Or(m.thatch, m.planks); }
        /// A haystack round (u, v): 3 tiers of hay, each 0.375 m narrower, from 0.25 m under the lowest ground of its
        /// footprint, and a pole out of its top.
        void Haystack(float u, float v, float half, float height) {
            float lo = 0.0f, hi = 0.0f;
            Range(u - half, v - half, u + half, v + half, lo, hi);
            const float y1 = hi + 0.5f * height, y2 = hi + 0.8f * height, y3 = hi + height;
            Box(u - half, v - half, u + half, v + half, lo - 0.25f, y1, Hay());
            Box(u - half + 0.375f, v - half + 0.375f, u + half - 0.375f, v + half - 0.375f, y1, y2, Hay());
            Box(u - half + 0.75f, v - half + 0.75f, u + half - 0.75f, v + half - 0.75f, y2, y3, Hay());
            Box(u, v, u + 0.125f, v + 0.125f, y3, y3 + 0.5f, m.wood);
        }
        /// A bale of hay, 1 m along u (or v) and 0.5 m across and high, from (u0, v0) on `floor`.
        void Bale(float u0, float v0, float floor, bool alongU) {
            Box(u0, v0, u0 + (alongU ? 1.0f : 0.5f), v0 + (alongU ? 0.5f : 1.0f), floor, floor + 0.5f, Hay());
        }
        /// What carries a floor on steeper ground (land.md "Foundations"): a dry-stone platform, a log crib, or banks of
        /// earth only (the plaza, where the roads come in on every side).
        enum class Support : uint8_t { Stone, Timber, Earth };
        /// The floor the foundation rule set and the bottom of the walls (1.5 m under the footprint's lowest ground).
        struct Footing {
            float floor = 0.0f, bottom = 0.0f;
            bool platform = false;   ///< the pad stands on a retaining wall: steps lead down from its doors
        };
        /**
         * The foundation rule (land.md "Foundations", `[land-8]`) for a building whose outer faces span [u0, u1] x [v0, v1]:
         * the floor is the middle of the footprint's ground, or 0.75 m under its highest point when that is higher, on a
         * voxel plane; a terrain record cuts and fills the footprint, `margin` round it and `front` before it (+u) to the
         * floor, its banks at 45 degrees. A fill of more than 0.75 m makes a platform with a sheer retaining wall instead
         * of a fill bank (Support::Earth keeps the banks). Records the footing (FortPlan::footings) and sets the site's
         * ground to the floor.
         */
        Footing Foundation(float u0, float v0, float u1, float v1, float margin, float front, Support support) {
            float lo = 0.0f, hi = 0.0f, plo = 0.0f, phi = 0.0f;
            Span(u0, v0, u1, v1, lo, hi);
            const float pu0 = u0 - margin, pv0 = v0 - margin, pu1 = u1 + front, pv1 = v1 + margin;
            Span(pu0, pv0, pu1, pv1, plo, phi);
            const float level = std::max(lo + 0.5f * (hi - lo), hi - kCutMax);
            Footing out;
            out.floor = std::floor(level / vs + 0.5f) * vs;
            out.bottom = std::min(lo, plo) - kFoundation;
            out.platform = support != Support::Earth && out.floor - plo > kFillMax;
            // The ground round the pad as far as a bank can reach: the record's bounds.
            float glo = 0.0f, ghi = 0.0f;
            Span(pu0 - kBankReach, pv0 - kBankReach, pu1 + kBankReach, pv1 + kBankReach, glo, ghi);
            const float reach = kBankReach;
            uint8_t face = Or(m.grass, m.dirt);
            if (out.platform) face = support == Support::Timber ? m.wood : (R(0x666f6f74u) < 0.5f ? m.stone : Or(m.stoneDark, m.stone));
            const glm::vec2 a = W(pu0, pv0), b = W(pu1, pv1), pl = glm::min(a, b), ph = glm::max(a, b);
            FortRecord r;
            r.shape = FortShape::Crag;
            r.id = face;
            r.fill = Or(m.dirt, m.stone);
            r.cover = out.platform ? Or(m.dirt, m.stone) : Or(m.grass, m.dirt);
            r.hi = out.floor;
            r.height = kBank;
            r.length = out.platform ? 0.0f : kBank;
            for (const glm::vec2 c : {pl, glm::vec2(ph.x, pl.y), ph, glm::vec2(pl.x, ph.y)}) {
                r.points.emplace_back(c.x, c.y, 0.0f);
                ++r.corners;
            }
            SetFortBounds(r, vs, pl - reach, ph + reach, std::min(glo, out.floor) - kFoundation, std::max(ghi, out.floor) + 1.0f);
            Add(r);
            m_Pad.records.assign(1, r);
            m_Site.ground = out.floor;
            Note(u0, v0, u1, v1, out.floor, lo, hi);
            return out;
        }
        /// Steps from a platform's edge at u = edge down along +u across [v - half, v + half] (land.md "Foundations"):
        /// 0.25 m rises on 0.375 m treads, each from under its own ground, until the ground meets them. Returns the u
        /// where they end (the edge when there are none).
        float Steps(const Footing& f, float edge, float v, float half, uint8_t id) {
            if (!f.platform) return edge;
            for (int k = 1; k <= 24; ++k) {
                const float top = f.floor - 0.25f * float(k), a = edge + 0.375f * float(k - 1);
                // The ground under the tread's voxel columns, a half voxel in from its edges (at the pad's edge itself G
                // still gives the floor).
                float lo = 1.0e30f, hi = -1.0e30f;
                for (const float u : {a + 0.5f * vs, a + 0.375f - 0.5f * vs})
                    for (float b = v - half; b <= v + half + 0.25f; b += 0.5f) {
                        const float g = G(u, std::min(b, v + half));
                        lo = std::min(lo, g);
                        hi = std::max(hi, g);
                    }
                if (hi >= top) return a;
                Box(a, v - half, a + 0.375f, v + half, lo - 0.5f, top, id);
            }
            return edge + 0.375f * 24.0f;
        }

        /// Records the floor of a building whose outer faces span [u0, u1] x [v0, v1] over ground from lo to hi
        /// (FortPlan::footings).
        void Note(float u0, float v0, float u1, float v1, float floor, float lo, float hi) {
            const glm::vec2 a = W(u0, v0), b = W(u1, v1);
            FortFooting f;
            f.min = glm::min(a, b);
            f.max = glm::max(a, b);
            f.floor = floor;
            f.lo = lo;
            f.hi = hi;
            m_Site.plan.footings.push_back(f);
        }

        /// The reach check's walk (structure bench "unreachable"): from (u, v) outside the door to each target floor
        /// inside, all on `floor`.
        void Walk(float u, float v, float floor, std::initializer_list<glm::vec2> targets) {
            const glm::vec2 a = W(u, v);
            m_Site.plan.walkFrom = glm::vec3(a.x, floor, a.y);
            for (const glm::vec2& t : targets) {
                const glm::vec2 b = W(t.x, t.y);
                m_Site.plan.walkTargets.emplace_back(b.x, floor, b.y);
            }
        }

        // The furniture library (settlements.md "Furniture"): small pieces of Box records in the structure's frame. Each
        // stands on `floor` or hangs on a wall face it touches.
        /// A bed along u from u0 to u0 + 2 m, its side on the wall at v = wall (sign: the room lies towards -sign).
        void Bed(float u0, float wall, float sign, float floor) {
            const float v0 = sign > 0.0f ? wall - 0.875f : wall, v1 = sign > 0.0f ? wall : wall + 0.875f;
            Box(u0, v0, u0 + 2.0f, v1, floor, floor + 0.375f, m.wood);
            Box(u0 + 0.25f, v0, u0 + 2.0f, v1, floor + 0.375f, floor + 0.5f, Or(m.thatch, m.planks));
            Box(u0, v0, u0 + 0.25f, v1, floor + 0.375f, floor + 0.875f, m.wood);   // the headboard against the back
        }
        /// A chest of iron-bound oak, 0.75 x 0.5 m and 0.5 m high.
        void Chest(float u0, float v0, float floor) { Box(u0, v0, u0 + 0.75f, v0 + 0.5f, floor, floor + 0.5f, Or(m.oakIron, m.wood)); }
        /// A barrel (0.625 m square, 0.875 m high) and a crate (0.75 m cube).
        void Barrel(float u0, float v0, float floor) { Box(u0, v0, u0 + 0.625f, v0 + 0.625f, floor, floor + 0.875f, Or(m.oakIron, m.wood)); }
        void Crate(float u0, float v0, float floor) { Box(u0, v0, u0 + 0.75f, v0 + 0.75f, floor, floor + 0.75f, m.planks); }
        /// A shelf board on a wall whose face lies at u = face (the room towards +u), along v from v0 to v1, at `y`.
        void Shelf(float face, float v0, float v1, float y) { Box(face, v0, face + 0.375f, v1, y, y + 0.125f, m.planks); }
        /// A wall lantern on the face at v = face (the room towards -sign): an iron bracket and a glowing lamp under it,
        /// 2.125 m over the floor or higher, so a walk under it keeps its head room. Adds the room's light.
        void Lantern(float u, float face, float sign, float floor, float y = 2.125f) {
            const float in = -sign;
            const float b0 = std::min(face, face + in * 0.375f), b1 = std::max(face, face + in * 0.375f);
            Box(u - 0.0625f, b0, u + 0.0625f, b1, floor + y + 0.25f, floor + y + 0.375f, m.iron);
            const float l0 = std::min(face, face + in * 0.25f), l1 = std::max(face, face + in * 0.25f);
            Box(u - 0.125f, l0, u + 0.125f, l1, floor + y, floor + y + 0.25f, Or(m.torch, m.iron));
            Light(u, 0.5f * (l0 + l1), floor + y + 0.125f, glm::vec3(1.0f, 0.72f, 0.42f), 3.0f, 6.0f);
        }
        /// A point light at (u, v) and height y (FortPlan::lights; the game makes a scene light of it).
        void Light(float u, float v, float y, glm::vec3 colour, float intensity, float radius) {
            const glm::vec2 p = W(u, v);
            FortLight l;
            l.at = glm::vec3(p.x, y, p.y);
            l.color = colour;
            l.intensity = intensity;
            l.radius = radius;
            m_Site.plan.lights.push_back(l);
        }

        // Relief (settlements.md "Relief"): pieces that stand a voxel proud of a building's outer faces, so no wall is one
        // plane. A building's faces: 0 the front (u = cu + A), 1 the back (u = cu - A), 2 the side v = cv + B, 3 the side
        // v = cv - B; `a0`, `a1` run along the face (v on faces 0 and 1, u on 2 and 3).
        struct Faces {
            float A, B, cv;
            float cu = 0.0f;
        };
        /// A box `depth` proud of face `face` from a0 to a1 along it, from y0 to y1.
        void Proud(const Faces& f, int face, float a0, float a1, float y0, float y1, uint8_t id, float depth = -1.0f) {
            const float d = depth > 0.0f ? depth : vs;
            switch (face) {
            case 0: Box(f.cu + f.A, a0, f.cu + f.A + d, a1, y0, y1, id); break;
            case 1: Box(f.cu - f.A - d, a0, f.cu - f.A, a1, y0, y1, id); break;
            case 2: Box(a0, f.cv + f.B, a1, f.cv + f.B + d, y0, y1, id); break;
            default: Box(a0, f.cv - f.B - d, a1, f.cv - f.B, y0, y1, id); break;
            }
        }
        /// A ring a voxel proud round all 4 faces from y0 to y1 (a plinth course, a sill beam, a string course).
        void Course(const Faces& f, float y0, float y1, uint8_t id) {
            const float p = vs;
            Proud(f, 0, f.cv - f.B - p, f.cv + f.B + p, y0, y1, id);
            Proud(f, 1, f.cv - f.B - p, f.cv + f.B + p, y0, y1, id);
            Proud(f, 2, f.cu - f.A, f.cu + f.A, y0, y1, id);
            Proud(f, 3, f.cu - f.A, f.cu + f.A, y0, y1, id);
        }
        /// Quoins at the 4 corners from y0 to y1: courses of 0.5 m, long (0.75 m) and short (0.375 m) along the faces in
        /// turn, a voxel proud of both faces.
        void Quoins(const Faces& f, float y0, float y1, uint8_t id) {
            const float p = vs;
            int k = 0;
            for (float y = y0; y < y1 - 0.01f; y += 0.5f, ++k) {
                const float top = std::min(y + 0.5f, y1);
                for (const float su : {-1.0f, 1.0f})
                    for (const float sv : {-1.0f, 1.0f}) {
                        const bool longU = ((k + (su > 0.0f ? 1 : 0) + (sv > 0.0f ? 1 : 0)) & 1) == 0;
                        const float alongV = longU ? 0.75f : 0.375f, alongU = longU ? 0.375f : 0.75f;
                        const float vEdge = f.cv + sv * f.B;
                        // On the front or back face: from the corner in along v, with the corner's own proud column.
                        Proud(f, su > 0.0f ? 0 : 1, std::min(vEdge - sv * alongV, vEdge + sv * p), std::max(vEdge - sv * alongV, vEdge + sv * p), y, top, id);
                        // On the side face: from the corner in along u.
                        const float uEdge = f.cu + su * f.A;
                        Proud(f, sv > 0.0f ? 2 : 3, std::min(uEdge, uEdge - su * alongU), std::max(uEdge, uEdge - su * alongU), y, top, id);
                    }
            }
        }
        /// A window's frame on face `face` round an opening from a0 to a1 along it and from sill to head: 2 jambs and a
        /// lintel of oak, a stone sill a voxel wider either side.
        void WindowFrame(const Faces& f, int face, float a0, float a1, float sill, float head) {
            Proud(f, face, a0 - 0.125f, a0, sill, head, m.wood);
            Proud(f, face, a1, a1 + 0.125f, sill, head, m.wood);
            Proud(f, face, a0 - 0.125f, a1 + 0.125f, head, head + 0.125f, m.wood);
            Proud(f, face, a0 - 0.25f, a1 + 0.25f, sill - 0.125f, sill, Or(m.stoneDark, m.stone));
        }
        /// A door's frame on the front round a door from v0 to v1, up to `head`: 2 posts and a lintel of oak.
        void DoorFrame(const Faces& f, float v0, float v1, float floor, float head) {
            Proud(f, 0, v0 - 0.25f, v0, floor, head, m.wood);
            Proud(f, 0, v1, v1 + 0.25f, floor, head, m.wood);
            Proud(f, 0, v0 - 0.25f, v1 + 0.25f, head, head + 0.25f, m.wood);
        }
        /// Beam ends under the eaves of the front and the back, 0.375 m out, at the v of `at`.
        void BeamEnds(const Faces& f, std::initializer_list<float> at, float eave) {
            for (const float v : at)
                for (const int face : {0, 1}) Proud(f, face, v - 0.125f, v + 0.125f, eave - 0.25f, eave, m.wood, 0.375f);
        }
        /// A brace on face `face`: a timber a voxel proud, 0.25 m deep, from (a0, y0) to (a1, y1) along the face.
        void Brace(const Faces& f, int face, float a0, float y0, float a1, float y1) {
            const float h = 0.5f * vs;
            const float rise = y1 - y0;
            switch (face) {
            case 0: Beam(f.cu + f.A + h, a0, f.cu + f.A + h, a1, h, y0, y0 + 0.25f, m.wood, rise); break;
            case 1: Beam(f.cu - f.A - h, a0, f.cu - f.A - h, a1, h, y0, y0 + 0.25f, m.wood, rise); break;
            case 2: Beam(a0, f.cv + f.B + h, a1, f.cv + f.B + h, h, y0, y0 + 0.25f, m.wood, rise); break;
            default: Beam(a0, f.cv - f.B - h, a1, f.cv - f.B - h, h, y0, y0 + 0.25f, m.wood, rise); break;
            }
        }
        /// Ivy on face `face` from a0 to a1 along it: strips of 0.25 m from y0 up to a hashed height, whole quarter metres,
        /// `top` at most, so the growth climbs unevenly.
        void Ivy(const Faces& f, int face, float a0, float a1, float y0, float top, uint32_t salt) {
            const uint8_t leaf = Or(m.leaves, m.moss);
            int k = 0;
            for (float a = a0; a < a1 - 0.01f; a += 0.25f, ++k) {
                const float edge = std::min(a - a0, a1 - a - 0.25f);
                const float h = (top - y0) * (0.35f + 0.65f * R(salt + uint32_t(k))) * std::min(1.0f, 0.4f + edge);
                // Whole quarter metres, so a strip's top never stops a voxel short of what stands over it.
                const float grown = std::max(0.5f, std::floor(h * 4.0f) * 0.25f);
                Proud(f, face, a, std::min(a + 0.25f, a1), y0, std::min(y0 + grown, top), leaf);
            }
        }

        void Build(uint32_t hash);
        /// A door the plan means to leave open (the structure bench checks it): its middle at (u, v), its width along v
        /// (the front's walls run along v), `depth` through the wall along u.
        void Door(float u, float v, float half, float depth, float sill, float head) {
            // Its air through the wall and 1.5 m out in front, so a door on the uphill side opens onto a cut path.
            Box(u - depth, v - half, u + depth + 1.5f, v + half, sill, head, 0);
            FortOpening o;
            o.at = W(u, v);
            o.across = Turned(m_Site.turn, {0.0f, 1.0f});
            o.half = half;
            o.depth = depth;
            o.sill = sill;
            o.head = head;
            o.record = int(m_Site.plan.records.size()) - 1;
            m_Site.plan.openings.push_back(o);
        }

    private:
        void Add(const FortRecord& r) {
            m_Site.plan.records.push_back(r);
            if (m_Site.plan.records.size() == 1) {
                m_Site.min = r.min;
                m_Site.max = r.max;
            } else {
                m_Site.min = glm::min(m_Site.min, r.min);
                m_Site.max = glm::max(m_Site.max, r.max);
            }
        }

        void Farmstead(int plots);
        void TowerStump();
        void ChimeTower();
        void Waystone();
        void HillTower();
        void WallRun();
        void Well();
        void RuinedHall();
        void WoodcutterCamp();
        void ShepherdHut();
        void StoneRing();
        void House();
        void Garden();
        void Field();
        void Pen();
        void Longhouse();
        void Smithy();
        void WellAt(float cu, float cv, float floor);
        void Market();
        void VillageGate();
        void Barn();
        void Chapel();
        void GoblinDungeon();
        void MineYardAndAdit(float F, bool inCave);
        void MineTimber(float F);
        void MineGear(float F);
        void MineStory(float F);
        void MineYardGear(float u, float v);
        // The mines' kit (LandStructuresTimber.cpp).
        void RockOver(float u0, float v0, float u1, float v1, float y0, float y1);
        void Hall(float u0, float v0, float u1, float v1, float floor, float height, float rough, float vault);
        void TimberSet(glm::vec2 at, glm::vec2 dir, float half, float floor, float height);
        void TrackRun(glm::vec2 a, glm::vec2 b, float ya, float yb);
        void TrackBuffer(float u, float v, bool alongU, float floor);
        void Scaffold(float u0, float wall, float side, int bays, float floor, const std::vector<float>& decks);
        void Headframe(float u, float v, float half);
        void LampPost(float u, float v, float floor, float radius = kLampRadius, float power = kLampPower);
        void FireBasket(float u, float v, float y, float roof, float radius, float power);
        // Their gear (LandStructuresMineKit.cpp).
        void Letters(std::string_view text, float u, float v, glm::vec2 dir, float y, uint8_t id, float dot);
        void OreVein(float u0, float v0, float u1, float v1, float half, float y0, float rise, float thick, uint8_t id);
        void Note(const char* id, float u, float v, float y);
        void NoteBoard(const char* id, float u, float v, bool alongU, float side, float half, float floor);
        void OreCart(float u, float v, float floor, bool alongU, uint8_t load);
        void TippedCart(float u, float v, float side, uint8_t load);
        void Crane(float u, float v, float side, float floor, float height, float reach, float bucket, uint8_t load);
        void Bell(float u, float v, float beam);
        void Gear(MineTool tool, float u, float v, float floor, bool alongU);
        void Furnace(float u0, float v0, float floor, bool glows);
        void VillageWall();
        void SummitTower();
        void TallyShrine();
        void Footpath();
        void SmugglersCamp();
        void FloodedCave();
        void RuinCellar();
        void MineMaze();
        void MineMazeShaft(float M, float dig, bool underMine);
        void MineMazeWayOut(float M, float L);
        void MineMazeDress(float M, const MineMazePlan& plan);
        /// A carved cell of the dungeon over [u0, u1] x [v0, v1]: a stone floor block to `floor` (1.5 m deep, or to 1.5 m
        /// under the lowest ground of its footprint where that lies lower) and air `height` over it.
        void Cell(float u0, float v0, float u1, float v1, float floor, float height) {
            float lo = 0.0f, hi = 0.0f;
            Range(u0, v0, u1, v1, lo, hi);
            Box(u0, v0, u1, v1, std::min(floor, lo) - kFoundation, floor, m.stone);
            Box(u0, v0, u1, v1, floor, floor + height, 0);
        }
        /// A standing torch: a post 1.75 m high with a burning head. Adds its light.
        void StandingTorch(float u, float v, float floor) {
            Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, floor, floor + 1.75f, m.wood);
            Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, floor + 1.75f, floor + 2.0f, Or(m.torch, m.iron));
            Light(u, v, floor + 2.125f, glm::vec3(1.0f, 0.6f, 0.3f), 3.5f, 8.0f);
        }
        /// A cookfire: embers in a ring of 4 stones, 1.25 m across. Adds its light.
        void Cookfire(float u, float v, float floor) {
            Box(u - 0.625f, v - 0.625f, u + 0.625f, v - 0.375f, floor, floor + 0.25f, m.stone);
            Box(u - 0.625f, v + 0.375f, u + 0.625f, v + 0.625f, floor, floor + 0.25f, m.stone);
            Box(u - 0.625f, v - 0.375f, u - 0.375f, v + 0.375f, floor, floor + 0.25f, m.stone);
            Box(u + 0.375f, v - 0.375f, u + 0.625f, v + 0.375f, floor, floor + 0.25f, m.stone);
            Box(u - 0.375f, v - 0.375f, u + 0.375f, v + 0.375f, floor, floor + 0.125f, Or(m.torch, m.charredWood));
            Light(u, v, floor + 0.75f, glm::vec3(1.0f, 0.5f, 0.2f), 4.5f, 8.0f);
        }
        /// A goblin totem: a log from `bottom` to 3 m over `ground`, bone-white skulls on 3 sides, a torch on top. Adds its
        /// light.
        void Totem(float u, float v, float ground, float bottom) {
            const uint8_t bone = Or(m.barkPale, m.stone);
            Box(u - 0.25f, v - 0.25f, u + 0.25f, v + 0.25f, bottom, ground + 3.0f, m.wood);
            Box(u + 0.25f, v - 0.1875f, u + 0.5f, v + 0.1875f, ground + 2.0f, ground + 2.375f, bone);
            Box(u - 0.1875f, v + 0.25f, u + 0.1875f, v + 0.5f, ground + 1.5f, ground + 1.875f, bone);
            Box(u - 0.1875f, v - 0.5f, u + 0.1875f, v - 0.25f, ground + 1.5f, ground + 1.875f, bone);
            Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, ground + 3.0f, ground + 3.25f, Or(m.torch, m.iron));
            Light(u, v, ground + 3.375f, glm::vec3(1.0f, 0.6f, 0.3f), 3.5f, 8.0f);
        }
        /// The palisade of sharpened logs across the way in at u = up (0.375 m deep), centred on v = cv: 2 wings from 1.25 m
        /// to 3.875 m either side, each log on its own ground; a totem either side of the gate, 0.75 m outside.
        void Entrance(float up, float cv) {
            for (const float s : {-1.0f, 1.0f})
                for (int k = 0; k < 7; ++k) {
                    const float v0 = s < 0.0f ? cv - 3.875f + 0.375f * float(k) : cv + 1.25f + 0.375f * float(k);
                    float lo = 0.0f, hi = 0.0f;
                    Range(up, v0, up + 0.375f, v0 + 0.375f, lo, hi);
                    const float top = hi + 2.0f + 0.25f * float(k & 1);
                    Box(up, v0, up + 0.375f, v0 + 0.375f, lo - kFoundation, top, m.wood);
                    Box(up + 0.125f, v0, up + 0.25f, v0 + 0.375f, top, top + 0.375f, m.wood);   // the sharpened tip
                }
            for (const float s : {-1.0f, 1.0f}) {
                const float v = cv + s * 1.75f, u = up - 0.75f;
                float lo = 0.0f, hi = 0.0f;
                Range(u - 0.5f, v - 0.5f, u + 0.5f, v + 0.5f, lo, hi);
                Totem(u, v, hi, lo - kFoundation);
            }
        }
        /// A rubble mound around (u, v): columns of about half a metre, each on its own ground and lower towards the
        /// edge, so the mound follows a slope; a block of `top` crowns the middle.
        void Mound(float u, float v, float halfU, float halfV, float height, uint8_t id, uint8_t top) {
            const int nu = Pieces(2.0f * halfU, 0.5f), nv = Pieces(2.0f * halfV, 0.5f);
            // The crown block covers the middle columns edge to edge and reaches down to the lowest of their tops.
            float crown = -1.0e30f, crownLo = 1.0e30f, cu0 = 1.0e30f, cu1 = -1.0e30f, cv0 = 1.0e30f, cv1 = -1.0e30f;
            for (int b = 0; b < nv; ++b)
                for (int a = 0; a < nu; ++a) {
                    float u0 = 0.0f, u1 = 0.0f, v0 = 0.0f, v1 = 0.0f;
                    PieceAt(u - halfU, u + halfU, 0.5f, a, u0, u1);
                    PieceAt(v - halfV, v + halfV, 0.5f, b, v0, v1);
                    const float du = std::abs(0.5f * (u0 + u1) - u) / halfU, dv = std::abs(0.5f * (v0 + v1) - v) / halfV;
                    const float rise = height * (1.0f - 0.6f * std::max(du, dv)) * (0.75f + 0.25f * R(500u + uint32_t(a + 7 * b)));
                    float lo = 0.0f, hi = 0.0f;
                    Range(u0, v0, u1, v1, lo, hi);
                    Box(u0, v0, u1, v1, lo - 0.5f, hi + rise, id);
                    if (du < 0.5f && dv < 0.5f) {
                        crown = std::max(crown, hi + rise);
                        crownLo = std::min(crownLo, hi + rise);
                        cu0 = std::min(cu0, u0);
                        cu1 = std::max(cu1, u1);
                        cv0 = std::min(cv0, v0);
                        cv1 = std::max(cv1, v1);
                    }
                }
            if (crown > -1.0e29f) Box(cu0, cv0, cu1, cv1, std::min(crown - 0.25f, crownLo - vs), crown + 0.25f, top);
        }

        const LandMap& m_Map;
        const LandGeneratorSettings& m_Land;
        LandStructureSite& m_Site;
        const WorldMaterials& m;
        float vs;
        uint32_t m_Hash = 0;
        const RingSpec* m_Ring = nullptr;
        const std::vector<glm::vec3>* m_Path = nullptr;
        FortPlan m_Pad;   ///< the pad Foundation laid (its one terrain record), for G
    };

    /// The fine grid's surface at map metres (Natural outside it).
    inline LandSurface FineSurface(const LandMap& map, float mx, float mz) {
        const LandFine& f = map.fine;
        const int i = int(std::floor(mx)) - f.x0, j = int(std::floor(mz)) - f.z0;
        if (i < 0 || j < 0 || i >= f.width || j >= f.height) return LandSurface::Natural;
        return f.surface[f.Index(i, j)];
    }
}
